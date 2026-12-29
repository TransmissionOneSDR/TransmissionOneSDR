#include "hl2/kiwi/kiwi_protocol.hpp"

#include <QUrl>
#include <algorithm>

namespace hl2::kiwi {

std::optional<Address> ParseAddress(const QString& text) {
    QString t = text.trimmed();
    if (t.isEmpty() || t.contains(' ')) return std::nullopt;
    if (!t.contains("://")) t.prepend("http://");
    const QUrl url(t, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty()) return std::nullopt;
    return Address{url.host(), url.port(DefaultPort)};
}

namespace {
Passband UsualPassband(const QString& m);
}

Passband PassbandFor(const QString& mode, int width) {
    const QString m = mode.toUpper();
    Passband p = UsualPassband(m);
    if (width <= 0) return p;
    // The receiver sends sound at 12 kHz, so nothing reaches past 5.9 kHz from the carrier.
    if (p.low < 0 && p.high > 0) {   // AM, FM: both sides
        const int half = std::clamp(width / 2, 100, 5900);
        p.low = -half;
        p.high = half;
    } else if (m == "CWU" || m == "CWL") {   // about the 500 Hz note
        const int half = std::clamp(width / 2, 25, 450);
        const int sign = m == "CWL" ? -1 : 1;
        p.low = std::min(sign * (500 - half), sign * (500 + half));
        p.high = std::max(sign * (500 - half), sign * (500 + half));
    } else {   // one sideband: widening past 2.4 kHz also reaches lower, for fuller sound
        const int near = width > 2400 ? 100 : 300;
        const int far = std::clamp(near + width, near + 100, 5900);
        const bool lower = p.high < 0;
        p.low = lower ? -far : near;
        p.high = lower ? -near : far;
    }
    return p;
}

namespace {
Passband UsualPassband(const QString& m) {
    if (m == "LSB") return {"lsb", -2700, -300};
    if (m == "DIGL") return {"lsb", -3000, -100};
    if (m == "DIGU") return {"usb", 100, 3000};
    if (m == "CWU") return {"cw", 300, 700};
    if (m == "CWL") return {"cw", -700, -300};
    if (m == "AM" || m == "SAM" || m == "DSB" || m == "DRM") return {"am", -4900, 4900};
    if (m == "FM") return {"nbfm", -6000, 6000};
    return {"usb", 300, 2700};
}
}  // namespace

QString TuneCommand(const Tuning& tuning) {
    const Passband p = PassbandFor(tuning.mode, tuning.width);
    return QString("SET mod=%1 low_cut=%2 high_cut=%3 freq=%4").arg(p.mode).arg(p.low).arg(p.high).arg(tuning.frequencyKhz, 0, 'f', 3);
}

QString ViewCommand(const View& view) {
    return QString("SET zoom=%1 cf=%2").arg(view.zoom).arg(view.centreKhz, 0, 'f', 3);
}

QStringList WaterfallSetup(const View& view) {
    return {ViewCommand(view), "SET maxdb=-10 mindb=-110", "SET wf_speed=4", "SET wf_comp=0", "SET interp=13",
            "SET ident_user=TransmissionOne", "SET keepalive"};
}

std::vector<float> ParseWaterfall(const QByteArray& body, int calibration) {
    // one byte to skip, three 32-bit numbers, then one byte for each point
    constexpr int Header = 13;
    std::vector<float> out;
    if (body.size() <= Header) return out;
    out.reserve(static_cast<size_t>(body.size() - Header));
    for (qsizetype i = Header; i < body.size(); ++i)
        out.push_back(static_cast<float>(static_cast<unsigned char>(body[i]) - 255 + calibration));
    return out;
}

QString AuthCommand(const QString& password) {
    // Percent-encoded: a space would otherwise start a new field. "#" stands for no password.
    return "SET auth t=kiwi p=" + (password.isEmpty() ? QString("#") : QString::fromLatin1(QUrl::toPercentEncoding(password)));
}

QStringList SetupCommands(const Tuning& tuning) {
    return {"SET squelch=0 max=0", "SET genattn=0", "SET gen=0 mix=-1", "SET ident_user=TransmissionOne", TuneCommand(tuning),
            "SET agc=1 hang=0 thresh=-100 slope=6 decay=1000 manGain=50", "SET compression=0", "SET keepalive"};
}

QMap<QString, QString> ParseMessage(const QByteArray& body) {
    QMap<QString, QString> out;
    for (const QByteArray& part : body.split(' ')) {
        if (part.isEmpty()) continue;
        const qsizetype eq = part.indexOf('=');
        const QByteArray key = eq < 0 ? part : part.left(eq);
        out.insert(QString::fromUtf8(key), eq < 0 ? QString() : QString::fromUtf8(QByteArray::fromPercentEncoding(part.mid(eq + 1))));
    }
    return out;
}

std::optional<SoundFrame> ParseSound(const QByteArray& body) {
    // flags(1), sequence(4), signal(2, big-endian), then 16-bit samples
    constexpr int Header = 7;
    constexpr unsigned Overload = 0x02, TwoChannel = 0x08, Compressed = 0x10, LittleEndian = 0x80;
    if (body.size() < Header) return std::nullopt;
    const auto* p = reinterpret_cast<const unsigned char*>(body.constData());
    const unsigned flags = p[0];
    if (flags & (TwoChannel | Compressed)) return std::nullopt;
    SoundFrame frame;
    frame.overload = (flags & Overload) != 0;
    frame.dbm = 0.1 * ((p[5] << 8) | p[6]) - 127.0;
    const bool little = (flags & LittleEndian) != 0;
    frame.samples.reserve(static_cast<size_t>((body.size() - Header) / 2));
    for (qsizetype i = Header; i + 1 < body.size(); i += 2) {
        const auto value = static_cast<short>(little ? (p[i] | (p[i + 1] << 8)) : ((p[i] << 8) | p[i + 1]));
        frame.samples.push_back(static_cast<float>(value) / 32768.0f);
    }
    return frame;
}

QString RefusalText(int badp) {
    switch (badp) {
    case 1: return "Refused: a password is needed or wrong, or every open channel is taken.";
    case 2: return "The receiver is still starting up. Try again shortly.";
    case 5: return "Refused: this receiver allows one connection from each address.";
    case 6: return "The receiver is updating. Try again in a minute.";
    default: return QString("The receiver refused the connection (code %1).").arg(badp);
    }
}

} // namespace hl2::kiwi
