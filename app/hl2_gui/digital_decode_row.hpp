#pragma once

#include <QDateTime>
#include <QString>

namespace hl2::gui {

// One FT8 / FT4 / WSPR / JTTY / CW / JT9 / JT65 decode, as listed in the Digital Decodes window and on its HUD list (own header so the shared table code
// and its tests need no widgets).
struct DigitalDecodeRow {
    QDateTime utc;
    QString mode;      // "FT8", "FT4", "WSPR", "JTTY" or "CW"
    double snrDb = 0.0;
    double freqHz = 0.0; // absolute RF frequency (dial + audio tone); 0 if the dial was unreadable
    QString message;   // e.g. "CQ K1ABC FN20" or "K1ABC FN20 37 dBm"
    QString call;      // the sending station's call
};

} // namespace hl2::gui
