#include "hl2/audio/iq_wav.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hl2::audio {

namespace {
void PutU16(std::ostream& f, std::uint16_t v) {
    const char b[2] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF)};
    f.write(b, 2);
}
void PutU32(std::ostream& f, std::uint32_t v) {
    const char b[4] = {static_cast<char>(v & 0xFF), static_cast<char>((v >> 8) & 0xFF), static_cast<char>((v >> 16) & 0xFF),
                       static_cast<char>((v >> 24) & 0xFF)};
    f.write(b, 4);
}
std::uint16_t GetU16(const unsigned char* p) { return static_cast<std::uint16_t>(p[0] | (p[1] << 8)); }
std::uint32_t GetU32(const unsigned char* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) | (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}
} // namespace

// ---------------------------------------------------------------- IqRecorder

IqRecorder::~IqRecorder() { Stop(); }

void IqRecorder::WriteHeader(std::uint32_t dataBytes) {
    _file.seekp(0);
    _file.write("RIFF", 4);
    PutU32(_file, 36 + dataBytes);
    _file.write("WAVEfmt ", 8);
    PutU32(_file, 16);
    PutU16(_file, 1);   // PCM
    PutU16(_file, 2);   // stereo: I, Q
    PutU32(_file, static_cast<std::uint32_t>(_rate));
    PutU32(_file, static_cast<std::uint32_t>(_rate) * 4);
    PutU16(_file, 4);
    PutU16(_file, 16);
    _file.write("data", 4);
    PutU32(_file, dataBytes);
}

bool IqRecorder::Start(const std::filesystem::path& path, int sampleRateHz, double maxSeconds) {
    Stop();
    _file.open(path, std::ios::binary | std::ios::trunc);
    if (!_file) return false;
    _rate = sampleRateHz;
    _writtenFrames = 0;
    {
        std::lock_guard lock(_mutex);
        _pending.clear();
        _acceptedFrames = 0;
        _pending.reserve(static_cast<std::size_t>(sampleRateHz) * 2 * 4); // four seconds of room: the queue is emptied twice a second
        _maxFrames = static_cast<std::size_t>(std::max(1.0, maxSeconds) * sampleRateHz);
    }
    WriteHeader(0);
    if (!_file) return false;
    _recording.store(true, std::memory_order_release);
    return true;
}

void IqRecorder::Push(const float* interleavedIq, std::size_t frames) {
    if (!_recording.load(std::memory_order_relaxed) || !interleavedIq) return;
    std::lock_guard lock(_mutex);
    const std::size_t room = _maxFrames > _acceptedFrames ? _maxFrames - _acceptedFrames : 0;
    const std::size_t take = std::min(room, frames);
    for (std::size_t i = 0; i < take * 2; ++i)
        _pending.push_back(static_cast<std::int16_t>(std::lrintf(std::clamp(interleavedIq[i], -1.0f, 1.0f) * 32767.0f)));
    _acceptedFrames += take;
    if (_acceptedFrames >= _maxFrames) _recording.store(false, std::memory_order_release); // length limit reached; Stop() finishes the file
}

void IqRecorder::Flush() {
    std::vector<std::int16_t> chunk;
    {
        std::lock_guard lock(_mutex);
        chunk.assign(_pending.begin(), _pending.end());
        _pending.clear();
    }
    if (chunk.empty() || !_file.is_open()) return;
    _file.seekp(0, std::ios::end);
    std::vector<char> bytes(chunk.size() * 2);
    for (std::size_t i = 0; i < chunk.size(); ++i) {
        const auto v = static_cast<std::uint16_t>(chunk[i]);
        bytes[i * 2] = static_cast<char>(v & 0xFF);
        bytes[i * 2 + 1] = static_cast<char>((v >> 8) & 0xFF);
    }
    _file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    _writtenFrames += chunk.size() / 2;
    _file.flush();
}

void IqRecorder::Stop() {
    _recording.store(false, std::memory_order_release);
    if (!_file.is_open()) return;
    Flush();
    WriteHeader(static_cast<std::uint32_t>(_writtenFrames * 4));
    _file.close();
}

double IqRecorder::Seconds() const {
    std::lock_guard lock(const_cast<std::mutex&>(_mutex));
    return _rate > 0 ? static_cast<double>(_acceptedFrames) / _rate : 0.0;
}

// ------------------------------------------------------------------ IqPlayer

std::string IqPlayer::Open(const std::filesystem::path& path) {
    Close();
    std::lock_guard lock(_mutex);
    _file.open(path, std::ios::binary);
    if (!_file) return "The file cannot be opened.";

    unsigned char head[12];
    _file.read(reinterpret_cast<char*>(head), 12);
    if (_file.gcount() != 12 || std::memcmp(head, "RIFF", 4) != 0 || std::memcmp(head + 8, "WAVE", 4) != 0) {
        _file.close();
        return "This is not a WAV file.";
    }
    int format = 0, channels = 0, bits = 0, rate = 0;
    bool haveFmt = false;
    std::uint64_t dataBytes = 0;
    std::streamoff dataStart = 0;
    while (true) {
        unsigned char chunk[8];
        _file.read(reinterpret_cast<char*>(chunk), 8);
        if (_file.gcount() != 8) break;
        std::uint64_t size = GetU32(chunk + 4);
        if (std::memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
            if (size > 4096) break; // a real format chunk is 16 to 40 bytes: a damaged header must not make us allocate gigabytes
            std::vector<unsigned char> fmt(size);
            _file.read(reinterpret_cast<char*>(fmt.data()), static_cast<std::streamsize>(size));
            if (static_cast<std::uint64_t>(_file.gcount()) != size) break;
            format = GetU16(fmt.data());
            channels = GetU16(fmt.data() + 2);
            rate = static_cast<int>(GetU32(fmt.data() + 4));
            bits = GetU16(fmt.data() + 14);
            if (format == 0xFFFE && size >= 26) format = GetU16(fmt.data() + 24); // WAVE_FORMAT_EXTENSIBLE: the sub format tag
            haveFmt = true;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            dataStart = _file.tellg();
            dataBytes = size;
            break;
        } else {
            _file.seekg(static_cast<std::streamoff>(size + (size & 1)), std::ios::cur);
        }
        if (size & 1 && std::memcmp(chunk, "fmt ", 4) == 0) _file.seekg(1, std::ios::cur);
    }
    if (!haveFmt || dataStart == 0) {
        _file.close();
        return "The WAV file has no readable header.";
    }
    if (channels != 2) {
        _file.close();
        return "An I/Q recording must be stereo (I on the left, Q on the right).";
    }
    const bool isFloat = format == 3 && bits == 32;
    if (!(format == 1 && (bits == 16 || bits == 24)) && !isFloat) {
        _file.close();
        return "Only 16-bit, 24-bit and 32-bit float WAV files can be played.";
    }
    _file.clear();
    _file.seekg(0, std::ios::end);
    const std::uint64_t fileBytes = static_cast<std::uint64_t>(_file.tellg()) - static_cast<std::uint64_t>(dataStart);
    if (dataBytes == 0 || dataBytes > fileBytes) dataBytes = fileBytes; // a recording that was cut short, or a streamed header
    _bytesPerSample = bits / 8;
    _isFloat = isFloat;
    _rate = rate;
    _dataStart = dataStart;
    _totalFrames = static_cast<std::size_t>(dataBytes / (static_cast<std::uint64_t>(_bytesPerSample) * 2));
    if (_totalFrames < 256) {
        _file.close();
        return "The recording is empty.";
    }
    _file.seekg(_dataStart);
    _positionFrames.store(0, std::memory_order_relaxed);
    _open.store(true, std::memory_order_release);
    return {};
}

void IqPlayer::Close() {
    std::lock_guard lock(_mutex);
    _open.store(false, std::memory_order_release);
    if (_file.is_open()) _file.close();
}

bool IqPlayer::Read(float* out, std::size_t frames) {
    std::lock_guard lock(_mutex);
    if (!_open.load(std::memory_order_acquire) || !out) return false;
    std::size_t done = 0;
    std::size_t position = _positionFrames.load(std::memory_order_relaxed);
    const std::size_t frameBytes = static_cast<std::size_t>(_bytesPerSample) * 2;
    while (done < frames) {
        if (position >= _totalFrames) { // wrap round to the start
            _file.clear();
            _file.seekg(_dataStart);
            position = 0;
        }
        const std::size_t take = std::min(frames - done, _totalFrames - position);
        _raw.resize(take * frameBytes);
        _file.read(reinterpret_cast<char*>(_raw.data()), static_cast<std::streamsize>(_raw.size()));
        const std::size_t gotFrames = static_cast<std::size_t>(_file.gcount()) / frameBytes;
        if (gotFrames == 0) { // the file got shorter than its header said: treat what was read as the whole
            _totalFrames = position;
            if (_totalFrames == 0) return false;
            continue;
        }
        const unsigned char* p = _raw.data();
        for (std::size_t i = 0; i < gotFrames * 2; ++i, p += _bytesPerSample) {
            float v;
            if (_isFloat) {
                std::memcpy(&v, p, 4);
            } else if (_bytesPerSample == 2) {
                v = static_cast<std::int16_t>(GetU16(p)) / 32768.0f;
            } else {
                std::int32_t s = static_cast<std::int32_t>((p[0] << 8) | (p[1] << 16) | (static_cast<std::uint32_t>(p[2]) << 24)) >> 8;
                v = static_cast<float>(s) / 8388608.0f;
            }
            out[done * 2 + i] = v;
        }
        done += gotFrames;
        position += gotFrames;
    }
    _positionFrames.store(position, std::memory_order_relaxed);
    return true;
}

} // namespace hl2::audio
