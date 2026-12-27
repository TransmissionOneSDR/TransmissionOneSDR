// Linux: reading audio files (libsndfile: WAV, FLAC, Ogg, MP3) and saving MP3 (LAME). The Windows versions use Media
// Foundation; see audio_file_decoder.hpp and mp3_encoder.hpp for what these promise. M4A and WMA are not read here.

#include "audio_file_decoder.hpp"
#include "mp3_encoder.hpp"

#include <lame/lame.h>
#include <sndfile.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>

namespace hl2::gui {

namespace {

struct SndClose {
    void operator()(SNDFILE* file) const { sf_close(file); }
};
using SndFile = std::unique_ptr<SNDFILE, SndClose>;

// Band-limited (windowed sinc) conversion to 48 kHz. Offline use only: clips are a few seconds long.
std::vector<float> To48k(const std::vector<float>& in, int inRate) {
    if (inRate == 48000) return in;
    const double step = inRate / 48000.0;
    const double cutoff = std::min(1.0, 48000.0 / inRate);   // below the lower of the two Nyquist limits
    const double half = 16.0 / cutoff;
    std::vector<float> out(static_cast<size_t>(in.size() / step));
    for (size_t n = 0; n < out.size(); ++n) {
        const double at = n * step;
        const auto first = static_cast<long long>(std::max(0.0, std::ceil(at - half)));
        const auto last = std::min(static_cast<long long>(in.size()) - 1, static_cast<long long>(std::floor(at + half)));
        double sum = 0.0, weight = 0.0;
        for (long long i = first; i <= last; ++i) {
            const double x = (i - at) * cutoff * std::numbers::pi;
            const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(x) / x;
            const double window = 0.5 + 0.5 * std::cos(std::numbers::pi * (i - at) / half);
            sum += in[i] * sinc * window;
            weight += sinc * window;
        }
        out[n] = weight != 0.0 ? static_cast<float>(sum / weight) : 0.0f;
    }
    return out;
}

}  // namespace

bool DecodeAudioFileToMono48k(const QString& path, std::vector<float>& out, QString& error, double maxSeconds, bool* truncated) {
    out.clear();
    if (truncated) *truncated = false;
    SF_INFO info{};
    const SndFile file(sf_open(path.toUtf8().constData(), SFM_READ, &info));
    if (!file || info.channels < 1 || info.samplerate < 1) {
        error = QStringLiteral("This file cannot be read as audio. WAV, FLAC, Ogg and MP3 files work.");
        return false;
    }
    const auto wanted = static_cast<sf_count_t>(maxSeconds * info.samplerate);
    std::vector<float> mono, block(4096 * static_cast<size_t>(info.channels));
    while (static_cast<sf_count_t>(mono.size()) <= wanted) {
        const sf_count_t got = sf_readf_float(file.get(), block.data(), 4096);
        if (got <= 0) break;
        for (sf_count_t f = 0; f < got; ++f) {
            float sum = 0.0f;
            for (int c = 0; c < info.channels; ++c) sum += block[f * info.channels + c];
            mono.push_back(sum / info.channels);
        }
    }
    if (static_cast<sf_count_t>(mono.size()) > wanted) {
        mono.resize(static_cast<size_t>(wanted));
        if (truncated) *truncated = true;
    }
    if (mono.empty()) {
        error = QStringLiteral("There is no sound in this file.");
        return false;
    }
    out = To48k(mono, info.samplerate);
    return true;
}

bool EncodeWavToMp3(const std::filesystem::path& wavPath, const std::filesystem::path& mp3Path, int kbps, std::string* error,
                    const std::atomic<bool>* cancel, int* usedKbps) {
    const auto fail = [error](const char* why) {
        if (error) *error = why;
        return false;
    };
    SF_INFO info{};
    const SndFile wav(sf_open(wavPath.c_str(), SFM_READ, &info));
    if (!wav || info.channels != 1) return fail("The recording cannot be read.");

    const std::unique_ptr<lame_global_flags, int (*)(lame_global_flags*)> lame(lame_init(), &lame_close);
    if (!lame) return fail("The MP3 encoder could not start.");
    lame_set_in_samplerate(lame.get(), info.samplerate);
    lame_set_num_channels(lame.get(), 1);
    lame_set_mode(lame.get(), MONO);
    lame_set_brate(lame.get(), kbps > 0 ? kbps : 320);
    lame_set_bWriteVbrTag(lame.get(), 0);
    if (lame_init_params(lame.get()) < 0) return fail("The MP3 encoder does not accept this recording.");

    std::FILE* mp3 = std::fopen(mp3Path.c_str(), "wb");
    if (!mp3) return fail("The MP3 file cannot be created.");

    std::vector<short> pcm(static_cast<size_t>(info.samplerate));   // one second
    std::vector<unsigned char> packed(pcm.size() * 5 / 4 + 7200);   // LAME's stated worst case
    const char* why = nullptr;
    while (!why) {
        if (cancel && cancel->load()) {
            why = "Cancelled";
            break;
        }
        const sf_count_t got = sf_readf_short(wav.get(), pcm.data(), static_cast<sf_count_t>(pcm.size()));
        const int size = got > 0 ? lame_encode_buffer(lame.get(), pcm.data(), pcm.data(), static_cast<int>(got), packed.data(), static_cast<int>(packed.size()))
                                 : lame_encode_flush(lame.get(), packed.data(), static_cast<int>(packed.size()));
        if (size < 0) why = "The MP3 encoder failed.";
        else if (std::fwrite(packed.data(), 1, static_cast<size_t>(size), mp3) != static_cast<size_t>(size)) why = "The MP3 file could not be written.";
        if (got <= 0) break;
    }
    if (std::fclose(mp3) != 0 && !why) why = "The MP3 file could not be written.";
    if (why) {
        std::error_code ignored;
        std::filesystem::remove(mp3Path, ignored);
        return fail(why);
    }
    if (usedKbps) *usedKbps = lame_get_brate(lame.get());
    return true;
}

}  // namespace hl2::gui
