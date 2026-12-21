#include "hl2/audio/wav_recorder.hpp"

#include <algorithm>
#include <cmath>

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
} // namespace

WavRecorder::~WavRecorder() { Stop(); }

void WavRecorder::WriteHeader(std::uint32_t dataBytes) {
    _file.seekp(0);
    _file.write("RIFF", 4);
    PutU32(_file, 36 + dataBytes);
    _file.write("WAVEfmt ", 8);
    PutU32(_file, 16);
    PutU16(_file, 1);   // PCM
    PutU16(_file, 1);   // mono
    PutU32(_file, static_cast<std::uint32_t>(_rate));
    PutU32(_file, static_cast<std::uint32_t>(_rate) * 2);
    PutU16(_file, 2);
    PutU16(_file, 16);
    _file.write("data", 4);
    PutU32(_file, dataBytes);
}

bool WavRecorder::Start(const std::filesystem::path& path, int sampleRateHz, double maxSeconds) {
    Stop();
    _file.open(path, std::ios::binary | std::ios::trunc);
    if (!_file) return false;
    _rate = sampleRateHz;
    _writtenSamples = 0;
    {
        std::lock_guard lock(_mutex);
        _pending.clear();
        _acceptedSamples = 0;
        _pending.reserve(static_cast<std::size_t>(sampleRateHz) * 4);   // four seconds of room: the queue is emptied twice a second
        _maxSamples = static_cast<std::size_t>(std::max(1.0, maxSeconds) * sampleRateHz);
    }
    WriteHeader(0);
    if (!_file) return false;
    _recording.store(true, std::memory_order_release);
    return true;
}

void WavRecorder::Push(std::span<const float> samples) {
    if (!_recording.load(std::memory_order_relaxed)) return;
    std::lock_guard lock(_mutex);
    const std::size_t room = _maxSamples > _acceptedSamples ? _maxSamples - _acceptedSamples : 0;
    const std::size_t take = std::min(room, samples.size());
    for (std::size_t i = 0; i < take; ++i) {
        _pending.push_back(static_cast<std::int16_t>(std::lrintf(std::clamp(samples[i], -1.0f, 1.0f) * 32767.0f)));
    }
    _acceptedSamples += take;
    if (_acceptedSamples >= _maxSamples) _recording.store(false, std::memory_order_release);   // length limit reached; Stop() finishes the file
}

void WavRecorder::Flush() {
    std::vector<std::int16_t> chunk;
    {
        // Copy out and clear (keeping the queue's capacity) so the real-time thread never has to grow it again.
        std::lock_guard lock(_mutex);
        chunk.assign(_pending.begin(), _pending.end());
        _pending.clear();
    }
    if (chunk.empty() || !_file.is_open()) return;
    _file.seekp(0, std::ios::end);
    for (std::int16_t v : chunk) PutU16(_file, static_cast<std::uint16_t>(v));
    _writtenSamples += chunk.size();
    _file.flush();
}

void WavRecorder::Stop() {
    _recording.store(false, std::memory_order_release);
    if (!_file.is_open()) return;
    Flush();
    WriteHeader(static_cast<std::uint32_t>(_writtenSamples * 2));
    _file.close();
}

double WavRecorder::Seconds() const {
    std::lock_guard lock(const_cast<std::mutex&>(_mutex));
    return static_cast<double>(_acceptedSamples) / _rate;
}

} // namespace hl2::audio
