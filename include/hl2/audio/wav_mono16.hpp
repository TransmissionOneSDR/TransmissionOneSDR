#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace hl2::audio {

/// Minimal mono 16-bit PCM WAV reading/writing, for short stored clips (the custom roger beeps) and for playing a preview from memory.
/// Samples are floats in -1..1.

/// The bytes of a complete .wav file holding `samples` at `sampleRate`.
inline std::vector<std::uint8_t> EncodeWavMono16(const std::vector<float>& samples, int sampleRate) {
    const std::uint32_t dataBytes = static_cast<std::uint32_t>(samples.size() * 2);
    std::vector<std::uint8_t> wav(44 + dataBytes);
    auto put32 = [&](size_t at, std::uint32_t v) { std::memcpy(&wav[at], &v, 4); };
    auto put16 = [&](size_t at, std::uint16_t v) { std::memcpy(&wav[at], &v, 2); };
    std::memcpy(&wav[0], "RIFF", 4);
    put32(4, 36 + dataBytes);
    std::memcpy(&wav[8], "WAVEfmt ", 8);
    put32(16, 16);
    put16(20, 1);  // PCM
    put16(22, 1);  // mono
    put32(24, static_cast<std::uint32_t>(sampleRate));
    put32(28, static_cast<std::uint32_t>(sampleRate) * 2);
    put16(32, 2);
    put16(34, 16);
    std::memcpy(&wav[36], "data", 4);
    put32(40, dataBytes);
    for (size_t i = 0; i < samples.size(); ++i) {
        const float clamped = std::clamp(samples[i], -1.0f, 1.0f);
        const auto value = static_cast<std::int16_t>(std::lround(clamped * 32767.0f));
        std::memcpy(&wav[44 + i * 2], &value, 2);
    }
    return wav;
}

/// Reads a file produced by EncodeWavMono16 (mono, 16-bit PCM). Returns false for anything else.
inline bool DecodeWavMono16(const std::vector<std::uint8_t>& wav, std::vector<float>& samples, int& sampleRate) {
    samples.clear();
    if (wav.size() < 44 || std::memcmp(wav.data(), "RIFF", 4) != 0 || std::memcmp(wav.data() + 8, "WAVEfmt ", 8) != 0) return false;
    std::uint16_t format = 0, channels = 0, bits = 0;
    std::uint32_t rate = 0, dataBytes = 0;
    std::memcpy(&format, &wav[20], 2);
    std::memcpy(&channels, &wav[22], 2);
    std::memcpy(&rate, &wav[24], 4);
    std::memcpy(&bits, &wav[34], 2);
    if (format != 1 || channels != 1 || bits != 16 || std::memcmp(&wav[36], "data", 4) != 0) return false;
    std::memcpy(&dataBytes, &wav[40], 4);
    dataBytes = std::min<std::uint32_t>(dataBytes, static_cast<std::uint32_t>(wav.size() - 44));
    sampleRate = static_cast<int>(rate);
    samples.resize(dataBytes / 2);
    for (size_t i = 0; i < samples.size(); ++i) {
        std::int16_t value = 0;
        std::memcpy(&value, &wav[44 + i * 2], 2);
        samples[i] = static_cast<float>(value) / 32768.0f;
    }
    return true;
}

} // namespace hl2::audio
