#include "live_streamer.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>

#include <QPainter>
#include <QSslSocket>
#include <QString>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "hl2/stream/convert.hpp"
#include "hl2/stream/flv.hpp"
#include "hl2/stream/rtmp.hpp"
#include "stream_encoders.hpp"

namespace hl2::gui {

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kAudioRate = 48000;
constexpr size_t kAacFrame = 1024;
constexpr size_t kMaxQueuedAudio = 96000;   // two seconds per source
constexpr size_t kMaxQueuedPictures = 2;

// RTMP over a blocking Qt socket (TLS for rtmps://). Used only on the streamer's own worker thread.
class SocketTransport final : public hl2::stream::Transport {
public:
    explicit SocketTransport(const std::atomic<bool>& abort) : _abort(abort) {}
    // Waits in short slices so a stop request ends the wait at once instead of after the full timeout.
    template <typename Wait>
    bool WaitSliced(int timeoutMs, Wait wait) {
        for (int waited = 0; waited < timeoutMs; waited += 100) {
            if (_abort.load()) return false;
            if (wait(100)) return true;
        }
        return false;
    }
    bool Open(const QString& host, int port, bool tls, std::string* error) {
        if (tls) _socket.connectToHostEncrypted(host, static_cast<quint16>(port));
        else _socket.connectToHost(host, static_cast<quint16>(port));
        if (!WaitSliced(10000, [&](int ms) { return _socket.waitForConnected(ms); })) {
            if (error) *error = "Could not reach " + host.toStdString() + ": " + _socket.errorString().toStdString();
            return false;
        }
        if (tls && !WaitSliced(10000, [&](int ms) { return _socket.waitForEncrypted(ms); })) {
            if (error) *error = "The secure connection failed: " + _socket.errorString().toStdString();
            return false;
        }
        return true;
    }
    bool Send(std::span<const std::uint8_t> data) override {
        if (_socket.state() != QAbstractSocket::ConnectedState) return false;
        size_t sent = 0;
        while (sent < data.size()) {
            const qint64 n = _socket.write(reinterpret_cast<const char*>(data.data()) + sent, static_cast<qint64>(data.size() - sent));
            if (n < 0) return false;
            sent += static_cast<size_t>(n);
            if (!WaitSliced(10000, [&](int ms) { return _socket.waitForBytesWritten(ms); })) return false;   // a stalled network ends the stream instead of freezing it
        }
        return true;
    }
    int Receive(std::uint8_t* buffer, size_t max, int timeoutMs) override {
        if (_abort.load()) return -1;
        if (_socket.bytesAvailable() <= 0) {
            _socket.waitForReadyRead(std::min(timeoutMs, 200));
            if (_socket.bytesAvailable() <= 0) return _socket.state() == QAbstractSocket::ConnectedState ? 0 : -1;
        }
        const qint64 n = _socket.read(reinterpret_cast<char*>(buffer), static_cast<qint64>(max));
        return n < 0 ? -1 : static_cast<int>(n);
    }
    void Close() { _socket.disconnectFromHost(); }

private:
    QSslSocket _socket;
    const std::atomic<bool>& _abort;
};

struct ParsedUrl {
    bool tls = false;
    QString host;
    int port = 1935;
    std::string app;
    std::string tcUrl;
};

bool ParseRtmpUrl(const std::string& text, ParsedUrl& out) {
    const QString url = QString::fromStdString(text).trimmed();
    QString rest;
    if (url.startsWith("rtmps://", Qt::CaseInsensitive)) {
        out.tls = true;
        out.port = 443;
        rest = url.mid(8);
    } else if (url.startsWith("rtmp://", Qt::CaseInsensitive)) {
        rest = url.mid(7);
    } else {
        return false;
    }
    const int slash = rest.indexOf('/');
    if (slash <= 0) return false;
    QString hostPort = rest.left(slash);
    QString path = rest.mid(slash + 1);
    while (path.endsWith('/')) path.chop(1);
    if (path.isEmpty()) return false;
    if (const int colon = hostPort.lastIndexOf(':'); colon > 0) {
        bool ok = false;
        const int port = hostPort.mid(colon + 1).toInt(&ok);
        if (!ok || port <= 0 || port > 65535) return false;
        out.port = port;
        hostPort = hostPort.left(colon);
    }
    out.host = hostPort;
    out.app = path.toStdString();
    out.tcUrl = url.left(url.indexOf('/', url.indexOf("://") + 3)).toStdString() + "/" + out.app;
    return !out.host.isEmpty();
}

} // namespace

LiveStreamer::~LiveStreamer() { Stop(); }

LiveStatus LiveStreamer::Status() const {
    std::lock_guard lock(_statusMutex);
    LiveStatus s = _status;
    s.queueDropped = _dropped.load();
    s.droppedFrames = s.queueDropped + s.encoderDropped;
    s.captureMs = _captureMs.load();
    return s;
}

void LiveStreamer::SetState(LiveState state, const std::string& message) {
    std::lock_guard lock(_statusMutex);
    _status.state = state;
    _status.message = message;
}

bool LiveStreamer::WantsPicture() const {
    if (!_running.load()) return false;
    std::lock_guard lock(_pictureMutex);
    return _pictures.size() < kMaxQueuedPictures;
}

bool LiveStreamer::Start(const LiveStreamSettings& settings, std::string* error) {
    if (_running.load()) {
        if (error) *error = "A stream is already running";
        return false;
    }
    if (settings.width < 128 || settings.height < 96 || settings.width % 2 || settings.height % 2 || settings.fps < 5 || settings.fps > 60) {
        if (error) *error = "Bad video settings";
        return false;
    }
    if (settings.filePath.empty()) {
        ParsedUrl parsed;
        if (!ParseRtmpUrl(settings.url, parsed)) {
            if (error) *error = "The server address must look like rtmps://a.rtmps.youtube.com:443/live2";
            return false;
        }
        if (settings.streamKey.empty()) {
            if (error) *error = "Enter the stream key from YouTube Studio first";
            return false;
        }
    }
    if (_thread.joinable()) _thread.join();
    if (_captureThread.joinable()) _captureThread.join();
    {
        std::lock_guard lock(_statusMutex);
        _status = LiveStatus{};
        _status.state = LiveState::Connecting;
        _status.message = "Connecting...";
    }
    {
        std::lock_guard lock(_pictureMutex);
        _pictures.clear();
    }
    {
        std::lock_guard lock(_audioMutex);
        for (auto& q : _audio) q.clear();
        for (double& d : _drift) d = 0.0;
    }
    _dropped = 0;
    _captureMs = 0.0;
    _stopRequested = false;
    _running = true;
    _thread = std::thread([this, settings] { Run(settings); });
    bool hasSource = false;
    {
        std::lock_guard lock(_sourceMutex);
        hasSource = static_cast<bool>(_pictureSource);
    }
    if (hasSource) _captureThread = std::thread([this, fps = settings.fps] { CaptureLoop(fps); });
    return true;
}

void LiveStreamer::Stop() {
    _stopRequested = true;
    _pictureReady.notify_all();
    if (_captureThread.joinable()) _captureThread.join();
    if (_thread.joinable()) _thread.join();
}

void LiveStreamer::CaptureLoop(int fps) {
    using namespace std::chrono;
    const auto interval = duration_cast<steady_clock::duration>(duration<double>(1.0 / std::max(1, fps)));
    auto next = steady_clock::now();
    while (_running.load() && !_stopRequested.load()) {
        const auto now = steady_clock::now();
        if (now < next) {
            std::this_thread::sleep_for(std::min<steady_clock::duration>(next - now, milliseconds(5)));
            continue;
        }
        next = std::max(next + interval, now - interval);   // never more than one picture behind: a slow capture skips, it does not pile up
        if (!WantsPicture()) continue;                       // the encoder has not caught up: skip this one
        const auto captureStart = steady_clock::now();
        std::function<QImage()> source;
        {
            std::lock_guard lock(_sourceMutex);
            source = _pictureSource;
        }
        QImage picture = source ? source() : QImage();
        const double ms = duration<double, std::milli>(steady_clock::now() - captureStart).count();
        const double previous = _captureMs.load();
        _captureMs = previous == 0.0 ? ms : 0.9 * previous + 0.1 * ms;
        PushPicture(picture);
    }
}

void LiveStreamer::PushPicture(const QImage& image) {
    if (!_running.load() || image.isNull()) return;
    {
        std::lock_guard lock(_pictureMutex);
        if (_pictures.size() >= kMaxQueuedPictures) {
            _pictures.pop_front();
            ++_dropped;
        }
        _pictures.push_back(image);
    }
    _pictureReady.notify_one();
}

void LiveStreamer::PushAudio(LiveAudioSource source, std::span<const float> samples) {
    const auto index = static_cast<size_t>(source);
    if (!_running.load(std::memory_order_relaxed) || !_sourceEnabled[index].load(std::memory_order_relaxed)) return;
    std::lock_guard lock(_audioMutex);
    auto& q = _audio[index];
    q.insert(q.end(), samples.begin(), samples.end());
    if (q.size() > kMaxQueuedAudio) q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(q.size() - kMaxQueuedAudio));
}

void LiveStreamer::PullMixedFrame(std::vector<float>& out, size_t frames) {
    out.assign(frames, 0.0f);
    std::lock_guard lock(_audioMutex);
    // Each source is read at the stream clock; one that runs a little fast is caught up gradually so lag never builds (see DrainWithCatchUp).
    for (size_t s = 0; s < 3; ++s) hl2::stream::DrainWithCatchUp(_audio[s], out, frames * 3, _drift[s]);
}

void LiveStreamer::Run(LiveStreamSettings s) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // An exception escaping a std::thread ends the whole program; a failed stream must only end the stream.
    try {
        RunStream(std::move(s));   // the encoders (COM objects) are gone again when this returns
    } catch (const std::exception& e) {
        SetState(LiveState::Failed, std::string("The stream stopped unexpectedly: ") + e.what());
        _running = false;
    } catch (...) {
        SetState(LiveState::Failed, "The stream stopped unexpectedly");
        _running = false;
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

void LiveStreamer::RunStream(LiveStreamSettings s) {
    auto finish = [&](LiveState state, const std::string& message) {
        SetState(state, message);
        _running = false;
    };

    std::string error;
    auto video = H264Encoder::Create(s.width, s.height, s.fps, s.videoKbps, 2, &error, s.hardwareEncoder);
    if (!video) return finish(LiveState::Failed, error);
    {
        std::lock_guard lock(_statusMutex);
        _status.encoderName = video->Name();
    }
    auto audio = AacEncoder::Create(s.audioKbps, &error);
    if (!audio) return finish(LiveState::Failed, error);

    // Where the encoded data goes: an FLV file, or the RTMP server.
    std::unique_ptr<hl2::stream::FlvFileWriter> file;
    std::unique_ptr<SocketTransport> socket;
    std::unique_ptr<hl2::stream::RtmpPublisher> rtmp;
    if (!s.filePath.empty()) {
        file = std::make_unique<hl2::stream::FlvFileWriter>(s.filePath);
        if (!file->IsOpen()) return finish(LiveState::Failed, "Could not create the test file");
    } else {
        ParsedUrl url;
        ParseRtmpUrl(s.url, url);
        socket = std::make_unique<SocketTransport>(_stopRequested);
        if (!socket->Open(url.host, url.port, url.tls, &error)) return finish(LiveState::Failed, error);
        rtmp = std::make_unique<hl2::stream::RtmpPublisher>(*socket);
        if (!rtmp->Connect(url.app, url.tcUrl, s.streamKey, &error)) return finish(LiveState::Failed, error);
    }
    std::uint64_t fileBytes = 0;
    bool sendFailed = false;
    auto sendMeta = [&](std::span<const std::uint8_t> body) {
        if (rtmp) sendFailed |= !rtmp->SendMetadata(body);
        else if (file) sendFailed |= !file->WriteTag(hl2::stream::FlvTagType::Script, 0, body);
    };
    auto sendVideo = [&](std::uint32_t ts, const hl2::stream::Bytes& body) {
        if (rtmp) sendFailed |= !rtmp->SendVideo(ts, body);
        else {
            sendFailed |= !file->WriteTag(hl2::stream::FlvTagType::Video, ts, body);
            fileBytes += body.size() + 15;
        }
    };
    auto sendAudio = [&](std::uint32_t ts, const hl2::stream::Bytes& body) {
        if (rtmp) sendFailed |= !rtmp->SendAudio(ts, body);
        else {
            sendFailed |= !file->WriteTag(hl2::stream::FlvTagType::Audio, ts, body);
            fileBytes += body.size() + 15;
        }
    };

    sendMeta(hl2::stream::BuildOnMetaData(s.width, s.height, s.fps, s.videoKbps, s.audioKbps, kAudioRate, 2));
    sendAudio(0, hl2::stream::MakeAudioTagBody(true, hl2::stream::BuildAudioSpecificConfig(kAudioRate, 2)));
    if (sendFailed) return finish(LiveState::Failed, "Could not send to the server");

    SetState(LiveState::Live, file ? "Writing the test file" : "Live");
    const auto t0 = Clock::now();
    auto elapsed = [&] { return std::chrono::duration<double>(Clock::now() - t0).count(); };

    std::vector<std::uint8_t> nv12(static_cast<size_t>(s.width) * s.height * 3 / 2);
    QImage canvas;       // the stream-sized canvas pictures are fitted onto (made on first use)
    QRect lastTarget;    // where the last picture sat on it
    std::vector<float> mono;
    float limiterGain = 1.0f;
    std::uint64_t audioIn = 0, aacFrames = 0, videoFrames = 0;   // audioIn: 1024-sample blocks fed to the encoder; aacFrames: frames it has returned
    bool sentVideoHeader = false;
    std::uint64_t picturesIn = 0;
    // Sends finished frames; the stream starts with the first complete keyframe (it carries the sequence parameter sets).
    auto emitVideo = [&](const std::vector<EncodedVideoFrame>& frames) {
        for (const EncodedVideoFrame& f : frames) {
            const hl2::stream::AvccFrame avcc = hl2::stream::AnnexBToAvcc(f.annexB);
            if (avcc.payload.empty()) continue;
            const auto ts = static_cast<std::uint32_t>(f.timeHns / 10000);
            if (!sentVideoHeader) {
                if (!avcc.keyframe || avcc.sps.size() < 4 || avcc.pps.empty()) continue;   // (an SPS under 4 bytes cannot make a decoder config)
                sendVideo(ts, hl2::stream::MakeVideoTagBody(true, true, hl2::stream::BuildAvcDecoderConfig(avcc.sps, avcc.pps)));
                sentVideoHeader = true;
            }
            sendVideo(ts, hl2::stream::MakeVideoTagBody(avcc.keyframe, false, avcc.payload));
            ++videoFrames;
        }
    };
    double lastKeyAt = -100.0, lastPoll = 0.0, lastStat = 0.0;
    std::uint64_t lastStatBytes = 0;
    std::deque<double> kbpsWindow;
    double workerMsAverage = 0.0;

    while (!_stopRequested.load()) {
        QImage picture;
        {
            std::unique_lock lock(_pictureMutex);
            _pictureReady.wait_for(lock, std::chrono::milliseconds(8), [&] { return !_pictures.empty() || _stopRequested.load(); });
            if (!_pictures.empty()) {
                picture = std::move(_pictures.back());   // only the newest picture matters; older ones were late
                _dropped += _pictures.size() - 1;
                _pictures.clear();
            }
        }
        const double now = elapsed();

        // Audio: produce as many AAC frames as the clock says are due, silence where no source had samples.
        int guard = 0;
        while (static_cast<double>(audioIn + 1) * kAacFrame <= now * kAudioRate && guard++ < 40) {
            PullMixedFrame(mono, kAacFrame);
            // Receiver plus microphone can add up past full scale: a fast-attack, slow-release limiter keeps the sum from clipping.
            for (float& v : mono) {
                const float peak = std::fabs(v);
                const float needed = peak * limiterGain > 0.97f ? 0.97f / peak : 1.0f;
                limiterGain = needed < limiterGain ? needed : std::min(1.0f, limiterGain + 0.00005f);
                v *= limiterGain;
            }
            const auto stereo = hl2::stream::MonoFloatToStereoS16(mono);
            for (const auto& frame : audio->Encode(stereo.data(), kAacFrame)) {
                const auto ts = static_cast<std::uint32_t>(aacFrames * kAacFrame * 1000 / kAudioRate);
                sendAudio(ts, hl2::stream::MakeAudioTagBody(false, frame));
                ++aacFrames;
            }
            ++audioIn;
        }

        // Video
        if (!picture.isNull()) {
            const auto pictureStart = Clock::now();
            const QSize fitted = picture.size().scaled(s.width, s.height, Qt::KeepAspectRatio);
            if (fitted == QSize(s.width, s.height) && picture.format() == QImage::Format_RGB32) {
                // The picture already has the stream's size: convert it straight, no intermediate copy.
                hl2::stream::ConvertBgraToNv12(picture.constBits(), static_cast<int>(picture.bytesPerLine()), s.width, s.height, nv12.data());
            } else {
                // One canvas for the whole stream; it is cleared only when the picture's place on it changes (the bars around a smaller picture).
                const QRect target((s.width - fitted.width()) / 2, (s.height - fitted.height()) / 2, fitted.width(), fitted.height());
                if (canvas.isNull()) canvas = QImage(s.width, s.height, QImage::Format_RGB32);
                if (target != lastTarget) {
                    canvas.fill(Qt::black);
                    lastTarget = target;
                }
                {
                    QPainter p(&canvas);
                    if (fitted == picture.size()) {
                        p.drawImage(target.topLeft(), picture);   // already the right size: a plain copy
                    } else if (picture.width() >= 2 * fitted.width()) {
                        p.drawImage(target.topLeft(), picture.scaled(fitted, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));   // big reduction: box filter
                    } else {
                        p.setRenderHint(QPainter::SmoothPixmapTransform);
                        p.drawImage(target, picture);
                    }
                }
                hl2::stream::ConvertBgraToNv12(canvas.constBits(), static_cast<int>(canvas.bytesPerLine()), s.width, s.height, nv12.data());
            }
            const bool forceKey = (now - lastKeyAt) >= 2.0;
            if (forceKey) lastKeyAt = now;
            emitVideo(video->Encode(nv12.data(), static_cast<std::int64_t>(now * 10000000.0), forceKey));
            ++picturesIn;
            if (picturesIn == 90 && videoFrames == 0 && video->IsHardware()) {
                // The graphics card encoder took its settings but has produced nothing: switch to the software encoder instead of streaming nothing.
                std::string softwareError;
                if (auto software = H264Encoder::Create(s.width, s.height, s.fps, s.videoKbps, 2, &softwareError, false)) {
                    video = std::move(software);
                    lastKeyAt = -100.0;
                    std::lock_guard lock(_statusMutex);
                    _status.encoderName = video->Name() + " (the graphics card encoder gave no pictures)";
                }
            }
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - pictureStart).count();
            workerMsAverage = workerMsAverage == 0.0 ? ms : 0.9 * workerMsAverage + 0.1 * ms;
        }

        if (picture.isNull()) emitVideo(video->Poll());   // no new picture: still collect what the encoder has finished
        if (sendFailed) return finish(LiveState::Failed, "The connection to the server was lost");
        if (rtmp && now - lastPoll >= 0.2) {
            lastPoll = now;
            std::string pollError;
            if (!rtmp->Poll(&pollError)) return finish(LiveState::Failed, pollError.empty() ? "The server closed the connection" : pollError);
        }
        if (now - lastStat >= 1.0) {
            const std::uint64_t bytes = rtmp ? rtmp->BytesSent() : fileBytes;
            kbpsWindow.push_back(static_cast<double>(bytes - lastStatBytes) * 8.0 / 1000.0 / (now - lastStat));
            if (kbpsWindow.size() > 5) kbpsWindow.pop_front();
            lastStatBytes = bytes;
            lastStat = now;
            double sum = 0;
            for (double v : kbpsWindow) sum += v;
            std::lock_guard lock(_statusMutex);
            _status.seconds = now;
            _status.videoFrames = videoFrames;
            _status.kbps = sum / static_cast<double>(kbpsWindow.size());
            _status.workerMs = workerMsAverage;
            _status.encoderDropped = static_cast<std::uint64_t>(video->DroppedPictures());
        }
    }
    if (socket) socket->Close();
    finish(LiveState::Stopped, "Stopped");
}

} // namespace hl2::gui
