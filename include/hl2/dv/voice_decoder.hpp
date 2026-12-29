#pragma once

#include <cstddef>
#include <memory>
#include <span>

// DMR and D-STAR voice, receive only (2026-12-22). Takes the receiver's 192 kHz I/Q (the application's orientation), demodulates it
// and hands back the decoded speech at 48 kHz. Decoding runs on its own thread because the decoder underneath pulls its samples.
namespace hl2::dv {

enum class Mode { Dmr, Dstar };
enum class Status { Searching, DmrVoice, DmrData, DstarVoice, DstarHeader };

/// False in a build configured with HL2_DMR_VOICE=OFF, which holds no DMR decoder.
#ifdef HL2_NO_DMR
inline constexpr bool kHasDmr = false;
inline constexpr const char* kWindowTitle = "Digital Voice (D-STAR)";
#else
inline constexpr bool kHasDmr = true;
inline constexpr const char* kWindowTitle = "Digital Voice (DMR / D-STAR)";
#endif

class VoiceDecoder {
public:
    VoiceDecoder();
    ~VoiceDecoder();
    VoiceDecoder(const VoiceDecoder&) = delete;
    VoiceDecoder& operator=(const VoiceDecoder&) = delete;

    [[nodiscard]] static bool Available();   // false when the program was built without the decoder sources

    /// Returns false if unavailable or if another VoiceDecoder is already running (only one can).
    bool Start(Mode mode, bool inverted = false);
    void Stop();
    [[nodiscard]] bool Running() const;
    [[nodiscard]] Status CurrentStatus() const;

    /// Call with each block of I/Q; `audio` receives one 48 kHz sample for every four in (silence while there is no voice).
    void Process(std::span<const float> i, std::span<const float> q, std::span<float> audio);

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::dv
