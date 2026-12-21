#include "hl2/audio/replay_buffer.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string_view>

namespace hl2::audio {

ReplayBuffer::ReplayBuffer(int sampleRateHz, int capacitySeconds)
    : _rate(std::max(1, sampleRateHz)), _capacitySeconds(std::max(1, capacitySeconds)) {}

void ReplayBuffer::SetEnabled(bool enabled) {
    std::lock_guard lock(_mutex);
    _enabled.store(enabled, std::memory_order_relaxed);
    if (!enabled) {
        std::vector<std::int16_t>().swap(_ring); // give the memory back
        _writePos = 0;
        _stored = 0;
    }
}

void ReplayBuffer::Push(std::span<const float> samples) {
    if (!_enabled.load(std::memory_order_relaxed) || samples.empty()) return;
    std::lock_guard lock(_mutex);
    if (!_enabled.load(std::memory_order_relaxed)) return;
    const std::size_t capacity = static_cast<std::size_t>(_rate) * static_cast<std::size_t>(_capacitySeconds);
    if (_ring.size() != capacity) {
        _ring.assign(capacity, 0);
        _writePos = 0;
        _stored = 0;
    }
    for (float s : samples) {
        const float clamped = std::clamp(s, -1.0f, 1.0f);
        _ring[_writePos] = static_cast<std::int16_t>(std::lrintf(clamped * 32767.0f));
        if (++_writePos == capacity) _writePos = 0;
    }
    _stored = std::min(capacity, _stored + samples.size());
}

std::vector<float> ReplayBuffer::Snapshot(double seconds) const {
    std::lock_guard lock(_mutex);
    const std::size_t wanted = static_cast<std::size_t>(std::max(0.0, seconds) * _rate);
    const std::size_t count = std::min(wanted, _stored);
    std::vector<float> out(count);
    const std::size_t capacity = _ring.size();
    if (count == 0 || capacity == 0) return {};
    std::size_t index = (_writePos + capacity - count) % capacity;
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = static_cast<float>(_ring[index]) / 32768.0f;
        if (++index == capacity) index = 0;
    }
    return out;
}

double ReplayBuffer::BufferedSeconds() const {
    std::lock_guard lock(_mutex);
    return static_cast<double>(_stored) / _rate;
}

void ReplayBuffer::Clear() {
    std::lock_guard lock(_mutex);
    _writePos = 0;
    _stored = 0;
}

namespace {
void PutU16(std::ofstream& f, std::uint16_t v) {
    const char b[2] = {static_cast<char>(v & 0xFF), static_cast<char>(v >> 8)};
    f.write(b, 2);
}
void PutU32(std::ofstream& f, std::uint32_t v) {
    const char b[4] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF), static_cast<char>((v >> 16) & 0xFF),
                       static_cast<char>((v >> 24) & 0xFF)};
    f.write(b, 4);
}
} // namespace

bool WriteWav16(const std::filesystem::path& path, std::span<const float> samples, int sampleRateHz) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(samples.size() * 2);
    file.write("RIFF", 4);
    PutU32(file, 36 + dataBytes);
    file.write("WAVEfmt ", 8);
    PutU32(file, 16);                                            // fmt chunk size
    PutU16(file, 1);                                             // PCM
    PutU16(file, 1);                                             // mono
    PutU32(file, static_cast<std::uint32_t>(sampleRateHz));
    PutU32(file, static_cast<std::uint32_t>(sampleRateHz) * 2);  // byte rate
    PutU16(file, 2);                                             // block align
    PutU16(file, 16);                                            // bits per sample
    file.write("data", 4);
    PutU32(file, dataBytes);
    for (float s : samples) {
        const auto v = static_cast<std::int16_t>(std::lrintf(std::clamp(s, -1.0f, 1.0f) * 32767.0f));
        PutU16(file, static_cast<std::uint16_t>(v));
    }
    return static_cast<bool>(file);
}

namespace {
bool GetU16(std::ifstream& f, std::uint16_t& out) {
    char b[2];
    if (!f.read(b, 2)) return false;
    out = static_cast<std::uint16_t>(static_cast<std::uint8_t>(b[0]) | (static_cast<std::uint8_t>(b[1]) << 8));
    return true;
}
bool GetU32(std::ifstream& f, std::uint32_t& out) {
    char b[4];
    if (!f.read(b, 4)) return false;
    out = static_cast<std::uint32_t>(static_cast<std::uint8_t>(b[0])) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b[1])) << 8) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b[2])) << 16) |
          (static_cast<std::uint32_t>(static_cast<std::uint8_t>(b[3])) << 24);
    return true;
}
} // namespace

std::optional<WavAudio> ReadWav16(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return std::nullopt;

    // How much of the file there is, so a data chunk that claims more (corrupt header, or a streamed WAV whose size field is 0xFFFFFFFF) is cut
    // to what is really there instead of asking for up to 4 GB.
    file.seekg(0, std::ios::end);
    const std::streamoff fileSize = file.tellg();
    file.seekg(0, std::ios::beg);

    char riff[4];
    std::uint32_t riffSize = 0;
    char wave[4];
    if (!file.read(riff, 4) || std::string_view(riff, 4) != "RIFF") return std::nullopt;
    if (!GetU32(file, riffSize)) return std::nullopt;
    if (!file.read(wave, 4) || std::string_view(wave, 4) != "WAVE") return std::nullopt;

    bool haveFmt = false;
    std::uint16_t formatTag = 0, channels = 0, bitsPerSample = 0;
    std::uint32_t sampleRateHz = 0;
    std::vector<std::int16_t> pcm;

    // Chunk scan - tolerates extra/unknown chunks between "fmt " and
    // "data" rather than assuming WriteWav16's own fixed back-to-back
    // layout (see this function's own header remarks).
    while (file) {
        char chunkId[4];
        std::uint32_t chunkSize = 0;
        if (!file.read(chunkId, 4) || !GetU32(file, chunkSize)) break;
        const std::string_view id(chunkId, 4);

        if (id == "fmt ") {
            if (chunkSize < 16) return std::nullopt;
            std::uint32_t byteRate = 0;
            std::uint16_t blockAlign = 0;
            if (!GetU16(file, formatTag) || !GetU16(file, channels) || !GetU32(file, sampleRateHz) ||
                !GetU32(file, byteRate) || !GetU16(file, blockAlign) || !GetU16(file, bitsPerSample)) {
                return std::nullopt;
            }
            haveFmt = true;
            // Skip any extra bytes this fmt chunk has beyond the 16 just read (e.g. a cbSize field).
            if (chunkSize > 16) file.seekg(static_cast<std::streamoff>(chunkSize - 16), std::ios::cur);
        } else if (id == "data") {
            if (!haveFmt || formatTag != 1 || channels != 1 || bitsPerSample != 16) return std::nullopt;
            const std::streamoff here = file.tellg();
            if (here < 0 || fileSize < here) return std::nullopt;
            chunkSize = static_cast<std::uint32_t>(std::min<std::streamoff>(chunkSize, fileSize - here));
            pcm.resize(chunkSize / 2);
            if (!pcm.empty() && !file.read(reinterpret_cast<char*>(pcm.data()), static_cast<std::streamsize>(pcm.size() * 2))) {
                return std::nullopt;
            }
            if (chunkSize % 2 != 0) file.seekg(1, std::ios::cur); // pad byte
            break; // data is always the chunk this function actually needs
        } else {
            file.seekg(static_cast<std::streamoff>(chunkSize + (chunkSize % 2)), std::ios::cur); // skip, with pad byte
        }
    }

    if (!haveFmt || pcm.empty()) return std::nullopt;

    WavAudio result;
    result.sampleRateHz = static_cast<int>(sampleRateHz);
    result.samples.reserve(pcm.size());
    for (std::int16_t s : pcm) result.samples.push_back(static_cast<float>(s) / 32768.0f);
    return result;
}

} // namespace hl2::audio
