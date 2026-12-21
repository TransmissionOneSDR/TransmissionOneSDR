#pragma once

#include <QObject>
#include <QString>
#include <functional>

// How far the PC's clock is from the correct time (2026-10-08). WSPR, FT8 and FT4 all work to the second: if the clock is more than about
// a second out, signals are decoded late or not at all, and your own transmissions land in the wrong slot. This asks one internet time
// server (pool.ntp.org, simple SNTP over UDP port 123) for the time, once, when the operator presses the button - nothing is sent
// otherwise and the PC's clock is never changed.
namespace hl2::gui {

struct ClockCheckResult {
    bool ok = false;
    double offsetSeconds = 0.0; // correct time minus the PC's time: positive means the PC clock is slow
    QString error;
};

/// Starts the check; `done` is called once, on the calling thread's event loop, when the server answers or after a few seconds.
void CheckClockAgainstNtp(QObject* parent, std::function<void(const ClockCheckResult&)> done);

/// A sentence for the operator describing the result.
[[nodiscard]] QString DescribeClockCheck(const ClockCheckResult& result);

} // namespace hl2::gui
