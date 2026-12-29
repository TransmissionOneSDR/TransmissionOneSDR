#pragma once

#include "hl2/kiwi/kiwi_protocol.hpp"

#include <QObject>
#include <QTimer>
#include <QWebSocket>
#include <span>

namespace hl2::kiwi {

// One receive-only connection to a KiwiSDR. It never reconnects by itself: owners set time and use limits.
class KiwiClient : public QObject {
    Q_OBJECT
public:
    explicit KiwiClient(QObject* parent = nullptr);

    void Connect(const Address& address, const QString& password, const Tuning& tuning);
    void Disconnect();
    void Tune(const Tuning& tuning);
    void SetView(const View& view);   // what the waterfall shows
    [[nodiscard]] bool IsOpen() const { return _open; }

signals:
    void SoundStarted(int sampleRate);
    void Sound(const std::vector<float>& samples, double dbm, bool overload);
    void BandwidthKnown(double khz);                  // the top of the receiver's range
    void Waterfall(const std::vector<float>& dbm);    // one line across the view
    void Ended(const QString& why);   // once for each Connect, unless Disconnect was called

private:
    void Send(const QString& command);
    void OnFrame(const QByteArray& frame);
    void OnWaterfallFrame(const QByteArray& frame);
    void SendWaterfall(const QString& command);
    void End(const QString& why);

    QWebSocket _socket;
    QWebSocket _waterfall;   // a second connection with the same number; losing it costs only the picture
    View _view;
    int _calibration = -13;
    bool _waterfallReady = false;
    QTimer _keepalive;
    QTimer _silence;   // nothing arriving for this long means the receiver has gone
    Tuning _tuning;
    QString _password;
    bool _open = false;
    bool _ready = false;   // set up, so tuning commands may follow
};

} // namespace hl2::kiwi
