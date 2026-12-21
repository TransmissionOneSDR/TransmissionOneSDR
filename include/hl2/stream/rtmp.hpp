#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "hl2/stream/flv.hpp"

// A small RTMP publishing client: simple handshake, chunk stream, and the connect / createStream / publish command sequence that
// YouTube Live and other RTMP ingest servers expect, then audio / video / metadata messages. The bytes go through a Transport, so the
// same code runs over a TLS socket (rtmps://) in the app and over a scripted fake in the tests. Not thread safe: use one thread.
namespace hl2::stream {

class Transport {
public:
    virtual ~Transport() = default;
    /// Sends all of `data`; false when the connection is gone.
    virtual bool Send(std::span<const std::uint8_t> data) = 0;
    /// Waits up to `timeoutMs` for bytes and copies at most `max` of them to `buffer`. Returns the count, 0 on timeout, -1 when the
    /// connection is closed or broken.
    virtual int Receive(std::uint8_t* buffer, size_t max, int timeoutMs) = 0;
};

enum class RtmpMessageType : std::uint8_t {
    SetChunkSize = 1,
    Abort = 2,
    Acknowledgement = 3,
    UserControl = 4,
    WindowAckSize = 5,
    SetPeerBandwidth = 6,
    Audio = 8,
    Video = 9,
    DataAmf0 = 18,
    CommandAmf0 = 20,
};

struct RtmpMessage {
    std::uint8_t type = 0;
    std::uint32_t timestamp = 0;
    std::uint32_t streamId = 0;
    Bytes payload;
};

/// Splits a message into chunks for sending (each message starts with a full type-0 header; the rest are type-3 continuations).
[[nodiscard]] Bytes EncodeRtmpMessage(int chunkStreamId, const RtmpMessage& message, std::uint32_t chunkSize);

/// Reassembles messages from a received byte stream (all four chunk header types, extended timestamps, a changeable chunk size).
class RtmpChunkReader {
public:
    void SetChunkSize(std::uint32_t size) { _chunkSize = size == 0 ? 128 : size; }
    [[nodiscard]] std::uint32_t ChunkSize() const { return _chunkSize; }
    /// Adds received bytes.
    void Feed(std::span<const std::uint8_t> data) { _input.insert(_input.end(), data.begin(), data.end()); }
    /// Takes the next complete message, or returns false when more bytes are needed.
    bool Next(RtmpMessage& message);

private:
    struct StreamState {
        std::uint32_t timestamp = 0;
        std::uint32_t timestampDelta = 0;
        std::uint32_t length = 0;
        std::uint8_t type = 0;
        std::uint32_t streamId = 0;
        bool extendedTimestamp = false;
        Bytes partial;
    };
    std::map<std::uint32_t, StreamState> _streams;
    Bytes _input;
    std::uint32_t _chunkSize = 128;
};

class RtmpPublisher {
public:
    explicit RtmpPublisher(Transport& transport) : _transport(transport) {}

    /// Handshake, connect, createStream and publish. `app` and `tcUrl` come from the ingest URL (for YouTube: app "live2",
    /// tcUrl "rtmp://a.rtmp.youtube.com/live2"); `streamKey` is the publish name. False with `error` set on failure.
    [[nodiscard]] bool Connect(const std::string& app, const std::string& tcUrl, const std::string& streamKey, std::string* error,
                               int stepTimeoutMs = 8000);

    [[nodiscard]] bool SendMetadata(std::span<const std::uint8_t> onMetaDataBody);
    [[nodiscard]] bool SendVideo(std::uint32_t timestampMs, std::span<const std::uint8_t> body);
    [[nodiscard]] bool SendAudio(std::uint32_t timestampMs, std::span<const std::uint8_t> body);

    /// Reads and answers whatever the server has sent (acknowledgement requests, pings). Call this regularly while streaming.
    /// False when the connection is closed or the server reported an error.
    [[nodiscard]] bool Poll(std::string* error = nullptr);

    [[nodiscard]] std::uint64_t BytesSent() const noexcept { return _bytesSent; }
    [[nodiscard]] std::uint32_t StreamId() const noexcept { return _streamId; }

private:
    bool SendMessage(int chunkStreamId, const RtmpMessage& message);
    bool SendCommand(int chunkStreamId, std::uint32_t streamId, const Bytes& amfBody);
    bool Handshake(std::string* error, int timeoutMs);
    /// Reads until a command message named `name` (or an error status) arrives; fills `out` with its AMF values.
    bool WaitForCommand(const std::string& name, double transaction, std::vector<AmfValue>& out, std::string* error, int timeoutMs);
    bool HandleMessage(const RtmpMessage& message, std::vector<AmfValue>* commandOut, std::string* error);
    int ReadInto(int timeoutMs);

    Transport& _transport;
    RtmpChunkReader _reader;
    std::uint32_t _sendChunkSize = 128;
    std::uint32_t _windowAckSize = 2500000;
    std::uint64_t _bytesReceived = 0;
    std::uint64_t _lastAckSent = 0;
    std::uint64_t _bytesSent = 0;
    std::uint32_t _streamId = 0;
    double _nextTransaction = 2.0;
    bool _closed = false;
    bool _publishStarted = false;
};

} // namespace hl2::stream
