#include "hl2/stream/rtmp.hpp"

#include <algorithm>
#include <chrono>
#include <random>

namespace hl2::stream {

namespace {

constexpr size_t kHandshakeSize = 1536;
constexpr std::uint32_t kOurChunkSize = 4096;

void PutU32BE(Bytes& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v >> 24));
    b.push_back(static_cast<std::uint8_t>(v >> 16));
    b.push_back(static_cast<std::uint8_t>(v >> 8));
    b.push_back(static_cast<std::uint8_t>(v));
}

std::chrono::steady_clock::time_point Now() { return std::chrono::steady_clock::now(); }

} // namespace

// ---- chunk encoding / decoding -------------------------------------------------------------------------------------------------------

Bytes EncodeRtmpMessage(int chunkStreamId, const RtmpMessage& message, std::uint32_t chunkSize) {
    Bytes out;
    const std::uint32_t total = static_cast<std::uint32_t>(message.payload.size());
    const bool extended = message.timestamp >= 0xFFFFFF;
    const std::uint32_t tsField = extended ? 0xFFFFFF : message.timestamp;
    out.reserve(total + 16 + (total / std::max<std::uint32_t>(chunkSize, 1)) * 5);
    out.push_back(static_cast<std::uint8_t>(chunkStreamId & 0x3F));   // type 0
    out.push_back(static_cast<std::uint8_t>(tsField >> 16));
    out.push_back(static_cast<std::uint8_t>(tsField >> 8));
    out.push_back(static_cast<std::uint8_t>(tsField));
    out.push_back(static_cast<std::uint8_t>(total >> 16));
    out.push_back(static_cast<std::uint8_t>(total >> 8));
    out.push_back(static_cast<std::uint8_t>(total));
    out.push_back(message.type);
    out.push_back(static_cast<std::uint8_t>(message.streamId));   // the message stream id is little-endian
    out.push_back(static_cast<std::uint8_t>(message.streamId >> 8));
    out.push_back(static_cast<std::uint8_t>(message.streamId >> 16));
    out.push_back(static_cast<std::uint8_t>(message.streamId >> 24));
    if (extended) PutU32BE(out, message.timestamp);
    size_t offset = 0;
    bool first = true;
    do {
        if (!first) {
            out.push_back(static_cast<std::uint8_t>(0xC0 | (chunkStreamId & 0x3F)));   // type 3 continuation
            if (extended) PutU32BE(out, message.timestamp);
        }
        const size_t n = std::min<size_t>(chunkSize, total - offset);
        out.insert(out.end(), message.payload.begin() + static_cast<std::ptrdiff_t>(offset),
                   message.payload.begin() + static_cast<std::ptrdiff_t>(offset + n));
        offset += n;
        first = false;
    } while (offset < total);
    return out;
}

bool RtmpChunkReader::Next(RtmpMessage& message) {
    while (true) {
        size_t pos = 0;
        if (_input.size() < 1) return false;
        const int fmt = _input[0] >> 6;
        std::uint32_t csid = _input[0] & 0x3F;
        pos = 1;
        if (csid == 0) {
            if (_input.size() < 2) return false;
            csid = 64 + _input[1];
            pos = 2;
        } else if (csid == 1) {
            if (_input.size() < 3) return false;
            csid = 64 + _input[1] + (static_cast<std::uint32_t>(_input[2]) << 8);
            pos = 3;
        }
        static constexpr size_t kHeaderSize[4] = {11, 7, 3, 0};
        if (_input.size() < pos + kHeaderSize[fmt]) return false;
        StreamState state = _streams.contains(csid) ? _streams[csid] : StreamState{};
        std::uint32_t tsField = 0;
        if (fmt <= 2) {
            tsField = (static_cast<std::uint32_t>(_input[pos]) << 16) | (static_cast<std::uint32_t>(_input[pos + 1]) << 8) | _input[pos + 2];
            if (fmt <= 1) {
                state.length = (static_cast<std::uint32_t>(_input[pos + 3]) << 16) | (static_cast<std::uint32_t>(_input[pos + 4]) << 8) | _input[pos + 5];
                state.type = _input[pos + 6];
            }
            if (fmt == 0) {
                state.streamId = _input[pos + 7] | (static_cast<std::uint32_t>(_input[pos + 8]) << 8) |
                                 (static_cast<std::uint32_t>(_input[pos + 9]) << 16) | (static_cast<std::uint32_t>(_input[pos + 10]) << 24);
            }
        }
        pos += kHeaderSize[fmt];
        const bool startsMessage = state.partial.empty();
        bool extended = fmt <= 2 ? tsField == 0xFFFFFF : state.extendedTimestamp;
        std::uint32_t extendedValue = 0;
        if (extended) {
            if (_input.size() < pos + 4) return false;
            extendedValue = (static_cast<std::uint32_t>(_input[pos]) << 24) | (static_cast<std::uint32_t>(_input[pos + 1]) << 16) |
                            (static_cast<std::uint32_t>(_input[pos + 2]) << 8) | _input[pos + 3];
            pos += 4;
        }
        const size_t already = state.partial.size();
        if (state.length < already) return false;   // corrupt: drop out and wait (the connection is unusable anyway)
        const size_t take = std::min<size_t>(_chunkSize, state.length - already);
        if (_input.size() < pos + take) return false;

        // The whole chunk is here: commit it.
        if (fmt <= 2) {
            const std::uint32_t value = extended ? extendedValue : tsField;
            if (fmt == 0) {
                state.timestamp = value;
                state.timestampDelta = 0;
            } else {
                state.timestampDelta = value;
                state.timestamp += value;
            }
            state.extendedTimestamp = extended;
        } else if (startsMessage) {
            state.timestamp += state.timestampDelta;
        }
        state.partial.insert(state.partial.end(), _input.begin() + static_cast<std::ptrdiff_t>(pos),
                             _input.begin() + static_cast<std::ptrdiff_t>(pos + take));
        _input.erase(_input.begin(), _input.begin() + static_cast<std::ptrdiff_t>(pos + take));
        if (state.partial.size() >= state.length) {
            message.type = state.type;
            message.timestamp = state.timestamp;
            message.streamId = state.streamId;
            message.payload = std::move(state.partial);
            state.partial.clear();
            _streams[csid] = std::move(state);
            return true;
        }
        _streams[csid] = std::move(state);
    }
}

// ---- publisher -----------------------------------------------------------------------------------------------------------------------

int RtmpPublisher::ReadInto(int timeoutMs) {
    std::uint8_t buffer[4096];
    const int n = _transport.Receive(buffer, sizeof(buffer), timeoutMs);
    if (n < 0) {
        _closed = true;
        return -1;
    }
    if (n > 0) {
        _bytesReceived += static_cast<std::uint64_t>(n);
        _reader.Feed(std::span<const std::uint8_t>(buffer, static_cast<size_t>(n)));
    }
    return n;
}

bool RtmpPublisher::SendMessage(int chunkStreamId, const RtmpMessage& message) {
    const Bytes wire = EncodeRtmpMessage(chunkStreamId, message, _sendChunkSize);
    if (!_transport.Send(wire)) {
        _closed = true;
        return false;
    }
    _bytesSent += wire.size();
    return true;
}

bool RtmpPublisher::SendCommand(int chunkStreamId, std::uint32_t streamId, const Bytes& amfBody) {
    RtmpMessage m;
    m.type = static_cast<std::uint8_t>(RtmpMessageType::CommandAmf0);
    m.streamId = streamId;
    m.payload = amfBody;
    return SendMessage(chunkStreamId, m);
}

bool RtmpPublisher::Handshake(std::string* error, int timeoutMs) {
    Bytes c0c1(1 + kHandshakeSize);
    c0c1[0] = 3;
    std::mt19937 rng{std::random_device{}()};
    for (size_t i = 9; i < c0c1.size(); ++i) c0c1[i] = static_cast<std::uint8_t>(rng());   // time (4) and zero (4) stay 0
    if (!_transport.Send(c0c1)) {
        if (error) *error = "Could not send to the server";
        return false;
    }
    Bytes server;   // S0 + S1 + S2
    const auto deadline = Now() + std::chrono::milliseconds(timeoutMs);
    while (server.size() < 1 + 2 * kHandshakeSize) {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Now()).count();
        if (left <= 0) {
            if (error) *error = "The server did not answer the handshake";
            return false;
        }
        std::uint8_t buffer[4096];
        const int n = _transport.Receive(buffer, std::min<size_t>(sizeof(buffer), 1 + 2 * kHandshakeSize - server.size()), static_cast<int>(left));
        if (n < 0) {
            if (error) *error = "The server closed the connection during the handshake";
            return false;
        }
        server.insert(server.end(), buffer, buffer + n);
    }
    if (server[0] != 3) {
        if (error) *error = "The server uses an unsupported RTMP version";
        return false;
    }
    const Bytes c2(server.begin() + 1, server.begin() + 1 + static_cast<std::ptrdiff_t>(kHandshakeSize));   // S1 echoed back
    if (!_transport.Send(c2)) {
        if (error) *error = "Could not send to the server";
        return false;
    }
    return true;
}

bool RtmpPublisher::HandleMessage(const RtmpMessage& m, std::vector<AmfValue>* commandOut, std::string* error) {
    switch (static_cast<RtmpMessageType>(m.type)) {
    case RtmpMessageType::SetChunkSize:
        if (m.payload.size() >= 4) {
            _reader.SetChunkSize((static_cast<std::uint32_t>(m.payload[0]) << 24) | (static_cast<std::uint32_t>(m.payload[1]) << 16) |
                                 (static_cast<std::uint32_t>(m.payload[2]) << 8) | m.payload[3]);
        }
        break;
    case RtmpMessageType::WindowAckSize:
        if (m.payload.size() >= 4) {
            _windowAckSize = (static_cast<std::uint32_t>(m.payload[0]) << 24) | (static_cast<std::uint32_t>(m.payload[1]) << 16) |
                             (static_cast<std::uint32_t>(m.payload[2]) << 8) | m.payload[3];
            if (_windowAckSize == 0) _windowAckSize = 2500000;
        }
        break;
    case RtmpMessageType::UserControl:
        if (m.payload.size() >= 6 && m.payload[0] == 0 && m.payload[1] == 6) {   // ping request -> ping response with the same time
            RtmpMessage pong;
            pong.type = static_cast<std::uint8_t>(RtmpMessageType::UserControl);
            pong.payload = {0, 7, m.payload[2], m.payload[3], m.payload[4], m.payload[5]};
            if (!SendMessage(2, pong)) return false;
        }
        break;
    case RtmpMessageType::CommandAmf0: {
        std::vector<AmfValue> values = ParseAmf(m.payload);
        if (values.empty()) break;
        const std::string name = values[0].Str();
        if (name == "_error" || name == "onStatus") {
            const AmfObject* info = values.size() > 3 ? values[3].Object() : nullptr;
            std::string code, description;
            if (info) {
                if (auto it = info->find("code"); it != info->end()) code = it->second.Str();
                if (auto it = info->find("description"); it != info->end()) description = it->second.Str();
            }
            const bool bad = name == "_error" || code.find("Failed") != std::string::npos || code.find("BadName") != std::string::npos ||
                             code.find("Rejected") != std::string::npos || code.find("Unpublish") != std::string::npos ||
                             code.find("Closed") != std::string::npos;
            if (name == "onStatus" && code == "NetStream.Publish.Start") _publishStarted = true;
            if (bad) {
                if (error) *error = "The server refused the stream: " + (code.empty() ? name : code) + (description.empty() ? "" : " - " + description);
                _closed = true;
                return false;
            }
        }
        if (commandOut) *commandOut = std::move(values);
        break;
    }
    default:
        break;
    }
    if (_bytesReceived - _lastAckSent >= _windowAckSize) {   // the server counts what it has sent us and wants to hear it back
        RtmpMessage ack;
        ack.type = static_cast<std::uint8_t>(RtmpMessageType::Acknowledgement);
        PutU32BE(ack.payload, static_cast<std::uint32_t>(_bytesReceived));
        _lastAckSent = _bytesReceived;
        if (!SendMessage(2, ack)) return false;
    }
    return true;
}

bool RtmpPublisher::WaitForCommand(const std::string& name, double transaction, std::vector<AmfValue>& out, std::string* error, int timeoutMs) {
    const auto deadline = Now() + std::chrono::milliseconds(timeoutMs);
    while (true) {
        RtmpMessage m;
        while (_reader.Next(m)) {
            std::vector<AmfValue> command;
            if (!HandleMessage(m, &command, error)) {
                if (error && error->empty()) *error = "The connection was lost";
                return false;
            }
            if (command.empty()) continue;
            if (command[0].Str() == name && (transaction < 0 || (command.size() > 1 && command[1].Number() == transaction))) {
                out = std::move(command);
                return true;
            }
        }
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Now()).count();
        if (left <= 0) {
            if (error) *error = "The server did not answer in time (" + name + ")";
            return false;
        }
        if (ReadInto(static_cast<int>(left)) < 0) {
            if (error) *error = "The server closed the connection";
            return false;
        }
    }
}

bool RtmpPublisher::Connect(const std::string& app, const std::string& tcUrl, const std::string& streamKey, std::string* error, int stepTimeoutMs) {
    if (!Handshake(error, stepTimeoutMs)) return false;
    auto fail = [&](const char* what) {
        if (error && error->empty()) *error = what;
        return false;
    };

    RtmpMessage chunkSize;
    chunkSize.type = static_cast<std::uint8_t>(RtmpMessageType::SetChunkSize);
    PutU32BE(chunkSize.payload, kOurChunkSize);
    if (!SendMessage(2, chunkSize)) return fail("Could not send to the server");
    _sendChunkSize = kOurChunkSize;

    AmfWriter connect;
    connect.String("connect").Number(1).ObjectStart();
    connect.Key("app").String(app);
    connect.Key("type").String("nonprivate");
    connect.Key("flashVer").String("FMLE/3.0 (compatible; Transmission One SDR)");
    connect.Key("tcUrl").String(tcUrl);
    connect.ObjectEnd();
    if (!SendCommand(3, 0, connect.Data())) return fail("Could not send to the server");
    std::vector<AmfValue> reply;
    if (!WaitForCommand("_result", 1.0, reply, error, stepTimeoutMs)) return fail("The server did not accept the connection");
    if (reply.size() > 3) {
        if (const AmfObject* info = reply[3].Object()) {
            if (auto it = info->find("code"); it != info->end() && it->second.Str() != "NetConnection.Connect.Success") {
                if (error) *error = "The server refused the connection: " + it->second.Str();
                return false;
            }
        }
    }

    AmfWriter release;
    release.String("releaseStream").Number(2).Null().String(streamKey);
    AmfWriter fcPublish;
    fcPublish.String("FCPublish").Number(3).Null().String(streamKey);
    AmfWriter create;
    create.String("createStream").Number(4).Null();
    if (!SendCommand(3, 0, release.Data()) || !SendCommand(3, 0, fcPublish.Data()) || !SendCommand(3, 0, create.Data()))
        return fail("Could not send to the server");
    if (!WaitForCommand("_result", 4.0, reply, error, stepTimeoutMs)) return fail("The server did not create a stream");
    _streamId = reply.size() > 3 ? static_cast<std::uint32_t>(reply[3].Number()) : 1;
    if (_streamId == 0) _streamId = 1;

    AmfWriter publish;
    publish.String("publish").Number(0).Null().String(streamKey).String("live");
    if (!SendCommand(4, _streamId, publish.Data())) return fail("Could not send to the server");
    _publishStarted = false;
    if (!WaitForCommand("onStatus", -1, reply, error, stepTimeoutMs)) return fail("The server did not start the stream");
    if (!_publishStarted) return fail("The server did not confirm the stream (check the stream key)");
    return true;
}

bool RtmpPublisher::SendMetadata(std::span<const std::uint8_t> body) {
    RtmpMessage m;
    m.type = static_cast<std::uint8_t>(RtmpMessageType::DataAmf0);
    m.streamId = _streamId;
    AmfWriter prefix;
    prefix.String("@setDataFrame");
    m.payload = prefix.Take();
    m.payload.insert(m.payload.end(), body.begin(), body.end());
    return SendMessage(6, m);
}

bool RtmpPublisher::SendVideo(std::uint32_t timestampMs, std::span<const std::uint8_t> body) {
    RtmpMessage m;
    m.type = static_cast<std::uint8_t>(RtmpMessageType::Video);
    m.timestamp = timestampMs;
    m.streamId = _streamId;
    m.payload.assign(body.begin(), body.end());
    return SendMessage(5, m);
}

bool RtmpPublisher::SendAudio(std::uint32_t timestampMs, std::span<const std::uint8_t> body) {
    RtmpMessage m;
    m.type = static_cast<std::uint8_t>(RtmpMessageType::Audio);
    m.timestamp = timestampMs;
    m.streamId = _streamId;
    m.payload.assign(body.begin(), body.end());
    return SendMessage(4, m);
}

bool RtmpPublisher::Poll(std::string* error) {
    if (_closed) {
        if (error && error->empty()) *error = "The connection was closed";
        return false;
    }
    while (true) {
        const int n = ReadInto(0);
        if (n < 0) {
            if (error) *error = "The server closed the connection";
            return false;
        }
        RtmpMessage m;
        while (_reader.Next(m)) {
            if (!HandleMessage(m, nullptr, error)) return false;
        }
        if (n == 0) return true;
    }
}

} // namespace hl2::stream
