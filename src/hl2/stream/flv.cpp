#include "hl2/stream/flv.hpp"

#include <algorithm>
#include <bit>
#include <cstring>

namespace hl2::stream {

namespace {

void PutU16(Bytes& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v >> 8));
    b.push_back(static_cast<std::uint8_t>(v));
}
void PutU24(Bytes& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v >> 16));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
    b.push_back(static_cast<std::uint8_t>(v));
}
void PutU32(Bytes& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v >> 24));
    b.push_back(static_cast<std::uint8_t>(v >> 16));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
    b.push_back(static_cast<std::uint8_t>(v));
}

} // namespace

// ---- AMF0 writer ---------------------------------------------------------------------------------------------------------------------

AmfWriter& AmfWriter::Number(double value) {
    _data.push_back(0x00);
    const auto bits = std::bit_cast<std::uint64_t>(value);
    for (int shift = 56; shift >= 0; shift -= 8) _data.push_back(static_cast<std::uint8_t>(bits >> shift));
    return *this;
}
AmfWriter& AmfWriter::Bool(bool value) {
    _data.push_back(0x01);
    _data.push_back(value ? 1 : 0);
    return *this;
}
AmfWriter& AmfWriter::String(const std::string& value) {
    _data.push_back(0x02);
    PutU16(_data, static_cast<std::uint16_t>(std::min<size_t>(value.size(), 0xFFFF)));
    _data.insert(_data.end(), value.begin(), value.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(value.size(), 0xFFFF)));
    return *this;
}
AmfWriter& AmfWriter::Null() {
    _data.push_back(0x05);
    return *this;
}
AmfWriter& AmfWriter::ObjectStart() {
    _data.push_back(0x03);
    return *this;
}
AmfWriter& AmfWriter::EcmaArrayStart(std::uint32_t count) {
    _data.push_back(0x08);
    PutU32(_data, count);
    return *this;
}
AmfWriter& AmfWriter::Key(const std::string& name) {
    PutU16(_data, static_cast<std::uint16_t>(name.size()));
    _data.insert(_data.end(), name.begin(), name.end());
    return *this;
}
AmfWriter& AmfWriter::ObjectEnd() {
    _data.push_back(0x00);
    _data.push_back(0x00);
    _data.push_back(0x09);
    return *this;
}

// ---- AMF0 reader ---------------------------------------------------------------------------------------------------------------------

namespace {

struct Reader {
    std::span<const std::uint8_t> data;
    size_t pos = 0;
    bool Has(size_t n) const { return pos + n <= data.size(); }
    std::uint8_t U8() { return data[pos++]; }
    std::uint16_t U16() {
        const std::uint16_t v = static_cast<std::uint16_t>((data[pos] << 8) | data[pos + 1]);
        pos += 2;
        return v;
    }
    std::uint32_t U32() {
        const std::uint32_t v = (static_cast<std::uint32_t>(data[pos]) << 24) | (static_cast<std::uint32_t>(data[pos + 1]) << 16) |
                                (static_cast<std::uint32_t>(data[pos + 2]) << 8) | data[pos + 3];
        pos += 4;
        return v;
    }
};

bool ReadValue(Reader& r, AmfValue& out, int depth);

bool ReadProperties(Reader& r, AmfObject& object, int depth) {
    while (true) {
        if (!r.Has(2)) return false;
        const std::uint16_t keyLen = r.U16();
        if (keyLen == 0) {   // the end marker is an empty key followed by 0x09
            if (!r.Has(1)) return false;
            return r.U8() == 0x09;
        }
        if (!r.Has(keyLen)) return false;
        std::string key(reinterpret_cast<const char*>(r.data.data() + r.pos), keyLen);
        r.pos += keyLen;
        AmfValue value;
        if (!ReadValue(r, value, depth + 1)) return false;
        object.emplace(std::move(key), std::move(value));
    }
}

bool ReadValue(Reader& r, AmfValue& out, int depth) {
    if (depth > 8 || !r.Has(1)) return false;
    const std::uint8_t marker = r.U8();
    switch (marker) {
    case 0x00: {
        if (!r.Has(8)) return false;
        std::uint64_t bits = 0;
        for (int i = 0; i < 8; ++i) bits = (bits << 8) | r.U8();
        out.value = std::bit_cast<double>(bits);
        return true;
    }
    case 0x01:
        if (!r.Has(1)) return false;
        out.value = r.U8() != 0;
        return true;
    case 0x02: {
        if (!r.Has(2)) return false;
        const std::uint16_t len = r.U16();
        if (!r.Has(len)) return false;
        out.value = std::string(reinterpret_cast<const char*>(r.data.data() + r.pos), len);
        r.pos += len;
        return true;
    }
    case 0x03: {
        AmfObject object;
        if (!ReadProperties(r, object, depth)) return false;
        out.value = std::move(object);
        return true;
    }
    case 0x05:
    case 0x06:
        out.value = std::monostate{};
        return true;
    case 0x08: {
        if (!r.Has(4)) return false;
        r.U32();   // the count is only a hint
        AmfObject object;
        if (!ReadProperties(r, object, depth)) return false;
        out.value = std::move(object);
        return true;
    }
    default:
        return false;
    }
}

} // namespace

std::vector<AmfValue> ParseAmf(std::span<const std::uint8_t> data) {
    std::vector<AmfValue> values;
    Reader r{data};
    while (r.pos < data.size()) {
        AmfValue v;
        if (!ReadValue(r, v, 0)) break;
        values.push_back(std::move(v));
    }
    return values;
}

// ---- H.264 / AAC ---------------------------------------------------------------------------------------------------------------------

std::vector<std::span<const std::uint8_t>> SplitAnnexB(std::span<const std::uint8_t> data) {
    std::vector<std::span<const std::uint8_t>> nals;
    const size_t n = data.size();
    size_t i = 0;
    size_t start = std::string::npos;
    while (i + 2 < n) {
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            if (start != std::string::npos) {
                size_t end = i;
                while (end > start && data[end - 1] == 0) --end;   // the zero of a 4-byte start code belongs to the next start code
                if (end > start) nals.push_back(data.subspan(start, end - start));
            }
            start = i + 3;
            i += 3;
        } else {
            ++i;
        }
    }
    if (start != std::string::npos && start < n) nals.push_back(data.subspan(start, n - start));
    return nals;
}

AvccFrame AnnexBToAvcc(std::span<const std::uint8_t> annexB) {
    AvccFrame frame;
    for (const auto nal : SplitAnnexB(annexB)) {
        if (nal.empty()) continue;
        const int type = nal[0] & 0x1F;
        if (type == 7) {
            frame.sps.assign(nal.begin(), nal.end());
        } else if (type == 8) {
            frame.pps.assign(nal.begin(), nal.end());
        } else if (type == 9) {
            continue;   // access unit delimiter
        } else {
            if (type == 5) frame.keyframe = true;
            PutU32(frame.payload, static_cast<std::uint32_t>(nal.size()));
            frame.payload.insert(frame.payload.end(), nal.begin(), nal.end());
        }
    }
    return frame;
}

Bytes BuildAvcDecoderConfig(std::span<const std::uint8_t> sps, std::span<const std::uint8_t> pps) {
    Bytes b;
    if (sps.size() < 4) return b;
    b.push_back(1);        // configurationVersion
    b.push_back(sps[1]);   // profile
    b.push_back(sps[2]);   // profile compatibility
    b.push_back(sps[3]);   // level
    b.push_back(0xFF);     // 4-byte NAL lengths
    b.push_back(0xE1);     // one SPS
    PutU16(b, static_cast<std::uint16_t>(sps.size()));
    b.insert(b.end(), sps.begin(), sps.end());
    b.push_back(1);        // one PPS
    PutU16(b, static_cast<std::uint16_t>(pps.size()));
    b.insert(b.end(), pps.begin(), pps.end());
    return b;
}

Bytes BuildAudioSpecificConfig(int sampleRate, int channels) {
    static constexpr int kRates[] = {96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350};
    int index = 4;
    for (int i = 0; i < 13; ++i) {
        if (kRates[i] == sampleRate) { index = i; break; }
    }
    const int objectType = 2;   // AAC LC
    const std::uint16_t v = static_cast<std::uint16_t>((objectType << 11) | (index << 7) | ((channels & 0xF) << 3));
    return {static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)};
}

Bytes MakeVideoTagBody(bool keyframe, bool sequenceHeader, std::span<const std::uint8_t> payload) {
    Bytes b;
    b.reserve(payload.size() + 5);
    b.push_back(static_cast<std::uint8_t>((keyframe ? 0x10 : 0x20) | 0x07));   // frame type, codec 7 = AVC
    b.push_back(sequenceHeader ? 0 : 1);
    PutU24(b, 0);   // composition time: no B-frames
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}

Bytes MakeAudioTagBody(bool sequenceHeader, std::span<const std::uint8_t> payload) {
    Bytes b;
    b.reserve(payload.size() + 2);
    b.push_back(0xAF);   // AAC, 44 kHz flag, 16 bit, stereo
    b.push_back(sequenceHeader ? 0 : 1);
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}

Bytes BuildOnMetaData(int width, int height, double fps, int videoKbps, int audioKbps, int audioSampleRate, int audioChannels) {
    AmfWriter w;
    w.String("onMetaData");
    w.EcmaArrayStart(11);
    w.Key("duration").Number(0);
    w.Key("width").Number(width);
    w.Key("height").Number(height);
    w.Key("videodatarate").Number(videoKbps);
    w.Key("framerate").Number(fps);
    w.Key("videocodecid").Number(7);
    w.Key("audiodatarate").Number(audioKbps);
    w.Key("audiosamplerate").Number(audioSampleRate);
    w.Key("audiosamplesize").Number(16);
    w.Key("stereo").Bool(audioChannels == 2);
    w.Key("audiocodecid").Number(10);
    w.ObjectEnd();
    return w.Take();
}

// ---- FLV file ------------------------------------------------------------------------------------------------------------------------

FlvFileWriter::FlvFileWriter(const std::filesystem::path& path) : _file(path, std::ios::binary | std::ios::trunc) {
    if (!_file) return;
    const std::uint8_t header[13] = {'F', 'L', 'V', 1, 0x05, 0, 0, 0, 9, 0, 0, 0, 0};   // audio + video, header size 9, PreviousTagSize0 = 0
    _file.write(reinterpret_cast<const char*>(header), sizeof(header));
}

bool FlvFileWriter::WriteTag(FlvTagType type, std::uint32_t timestampMs, std::span<const std::uint8_t> body) {
    if (!IsOpen()) return false;
    Bytes tag;
    tag.reserve(body.size() + 15);
    tag.push_back(static_cast<std::uint8_t>(type));
    PutU24(tag, static_cast<std::uint32_t>(body.size()));
    PutU24(tag, timestampMs & 0xFFFFFF);
    tag.push_back(static_cast<std::uint8_t>(timestampMs >> 24));
    PutU24(tag, 0);   // stream id
    tag.insert(tag.end(), body.begin(), body.end());
    PutU32(tag, static_cast<std::uint32_t>(body.size() + 11));
    _file.write(reinterpret_cast<const char*>(tag.data()), static_cast<std::streamsize>(tag.size()));
    return _file.good();
}

void FlvFileWriter::Close() {
    if (_file.is_open()) _file.close();
}

} // namespace hl2::stream
