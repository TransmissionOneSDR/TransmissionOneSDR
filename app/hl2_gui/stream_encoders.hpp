#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// H.264 video and AAC audio encoders for the live stream (Go Live), using the encoders that ship with Windows (Media Foundation), so no
// extra library is needed. Each one is used from a single thread. Create with Create(), which returns null and fills `error` when this PC
// has no suitable encoder.
namespace hl2::gui {

struct EncodedVideoFrame {
    std::vector<std::uint8_t> annexB;   // one access unit in Annex B form (start codes); keyframes carry the SPS and PPS
    bool keyframe = false;
    std::int64_t timeHns = 0;           // the time given to Encode(), in 100 ns units
};

class H264Encoder {
public:
    virtual ~H264Encoder() = default;
    /// 1280x720 style sizes must be even. `kbps` is the average video bitrate; a keyframe is made every `keyframeSeconds`.
    /// With `preferHardware` the graphics card's encoder (NVENC, AMD or Intel) is tried first and the Windows software encoder is the fallback.
    [[nodiscard]] static std::unique_ptr<H264Encoder> Create(int width, int height, int fps, int kbps, int keyframeSeconds, std::string* error,
                                                             bool preferHardware = false);
    [[nodiscard]] virtual std::string Name() const = 0;
    [[nodiscard]] virtual bool IsHardware() const = 0;
    /// Pictures the encoder could not take because it was still busy (only an asynchronous hardware encoder drops any).
    [[nodiscard]] virtual int DroppedPictures() const = 0;
    /// Collects finished frames without giving a new picture (an asynchronous encoder delivers them a little later). Safe to call at any time.
    virtual std::vector<EncodedVideoFrame> Poll() = 0;
    /// Encodes one NV12 picture. May return nothing for a call (the encoder is still filling its pipeline) or one finished frame.
    virtual std::vector<EncodedVideoFrame> Encode(const std::uint8_t* nv12, std::int64_t timeHns, bool forceKeyframe) = 0;
};

class AacEncoder {
public:
    virtual ~AacEncoder() = default;
    /// 48 kHz stereo, `kbps` 96, 128, 160 or 192.
    [[nodiscard]] static std::unique_ptr<AacEncoder> Create(int kbps, std::string* error);
    /// Encodes interleaved 16-bit stereo frames at 48 kHz (any count; the encoder collects them into 1024-sample AAC frames) and returns the
    /// raw AAC frames (no ADTS header) that are complete. Frame k covers samples [1024 k, 1024 (k + 1)).
    virtual std::vector<std::vector<std::uint8_t>> Encode(const std::int16_t* stereoFrames, size_t frameCount) = 0;
};

} // namespace hl2::gui
