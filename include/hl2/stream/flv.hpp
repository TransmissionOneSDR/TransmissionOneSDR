#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <span>
#include <string>
#include <variant>
#include <vector>

// Building blocks for streaming to an RTMP server (YouTube Live and others) or saving a test file: the FLV tag bodies for H.264 video
// and AAC audio, a small AMF0 writer / reader (RTMP commands and the stream metadata), and an FLV file writer. Plain C++, no Qt, no
// Windows. The encoders themselves (Media Foundation) live in the GUI; they hand their output to these.
namespace hl2::stream {

using Bytes = std::vector<std::uint8_t>;

// ---- AMF0 --------------------------------------------------------------------------------------------------------------------------

class AmfWriter {
public:
    AmfWriter& Number(double value);
    AmfWriter& Bool(bool value);
    AmfWriter& String(const std::string& value);
    AmfWriter& Null();
    AmfWriter& ObjectStart();                 // then Key() + a value, repeatedly, then ObjectEnd()
    AmfWriter& EcmaArrayStart(std::uint32_t count);   // same, ended by ObjectEnd()
    AmfWriter& Key(const std::string& name);
    AmfWriter& ObjectEnd();
    [[nodiscard]] const Bytes& Data() const noexcept { return _data; }
    [[nodiscard]] Bytes Take() { return std::move(_data); }

private:
    Bytes _data;
};

struct AmfValue;
using AmfObject = std::map<std::string, AmfValue>;
struct AmfValue {
    std::variant<std::monostate, double, bool, std::string, AmfObject> value;   // monostate = null / undefined
    [[nodiscard]] bool IsNumber() const { return std::holds_alternative<double>(value); }
    [[nodiscard]] bool IsString() const { return std::holds_alternative<std::string>(value); }
    [[nodiscard]] bool IsObject() const { return std::holds_alternative<AmfObject>(value); }
    [[nodiscard]] double Number() const { return IsNumber() ? std::get<double>(value) : 0.0; }
    [[nodiscard]] std::string Str() const { return IsString() ? std::get<std::string>(value) : std::string(); }
    [[nodiscard]] const AmfObject* Object() const { return IsObject() ? &std::get<AmfObject>(value) : nullptr; }
};

/// Reads every top-level AMF0 value in `data` (stops quietly at the first thing it does not understand).
[[nodiscard]] std::vector<AmfValue> ParseAmf(std::span<const std::uint8_t> data);

// ---- H.264 / AAC for FLV -------------------------------------------------------------------------------------------------------------

/// The NAL units of an Annex B byte stream (start codes 00 00 01 or 00 00 00 01), without the start codes.
[[nodiscard]] std::vector<std::span<const std::uint8_t>> SplitAnnexB(std::span<const std::uint8_t> data);

struct AvccFrame {
    Bytes payload;      // the picture NAL units, each with a 4-byte length in front (SPS, PPS and delimiters are taken out)
    bool keyframe = false;
    Bytes sps;          // set when this access unit carried a sequence parameter set
    Bytes pps;
};
[[nodiscard]] AvccFrame AnnexBToAvcc(std::span<const std::uint8_t> annexB);

/// The AVCDecoderConfigurationRecord for the FLV "sequence header" video tag.
[[nodiscard]] Bytes BuildAvcDecoderConfig(std::span<const std::uint8_t> sps, std::span<const std::uint8_t> pps);

/// The two-byte AAC-LC AudioSpecificConfig for the "sequence header" audio tag.
[[nodiscard]] Bytes BuildAudioSpecificConfig(int sampleRate, int channels);

/// Tag bodies. Video: frame type + codec, AVC packet type (0 = sequence header, 1 = NAL units), 3-byte composition time, payload.
[[nodiscard]] Bytes MakeVideoTagBody(bool keyframe, bool sequenceHeader, std::span<const std::uint8_t> payload);
/// Audio: AAC, 44 kHz-class flags, 16-bit, stereo (the AAC tag always says so; the real values are in the AudioSpecificConfig).
[[nodiscard]] Bytes MakeAudioTagBody(bool sequenceHeader, std::span<const std::uint8_t> payload);
/// The "onMetaData" script-data body.
[[nodiscard]] Bytes BuildOnMetaData(int width, int height, double fps, int videoKbps, int audioKbps, int audioSampleRate, int audioChannels);

// ---- FLV file ------------------------------------------------------------------------------------------------------------------------

enum class FlvTagType : std::uint8_t { Audio = 8, Video = 9, Script = 18 };

/// Writes an FLV file (header, then tags). Used for the "save a test file instead of going live" mode.
class FlvFileWriter {
public:
    explicit FlvFileWriter(const std::filesystem::path& path);
    [[nodiscard]] bool IsOpen() const { return _file.is_open() && _file.good(); }
    bool WriteTag(FlvTagType type, std::uint32_t timestampMs, std::span<const std::uint8_t> body);
    void Close();

private:
    std::ofstream _file;
    std::uint32_t _previousTagSize = 0;
};

} // namespace hl2::stream
