#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

#include <map>
#include <vector>

namespace hl2::gui {

/// One automatic mode that is switched on.
struct AutoModeBadge {
    QString key;     ///< which mode: stays the same while it is on
    QString text;    ///< what the badge says
    QString event;   ///< the badge flashes when this changes
    bool working = false; ///< false while it stands aside (transmitting, wrong mode, not connected, a digital decoder)
};

/// The lamps beside the frequency readout on a spectrum that show which automatic modes are on (4 December 2026): Auto Fit,
/// Whistle hunter, Auto level and Auto NR. A badge flashes when its mode is switched on and when it changes what it is doing.
/// They stack in one column where the spectrum is too narrow for two. Mouse-transparent, so tuning on the spectrum underneath is not disturbed. Call Show a few times a second.
class AutoModeBadges : public QWidget {
public:
    static constexpr qint64 kFlashMs = 3000;
    static constexpr qint64 kBlinkMs = 250; ///< half a blink

    explicit AutoModeBadges(QWidget* parent);

    /// `rightEdge`, `middle`: where the badges end and what they are centred on, in the parent's coordinates (the left of the
    /// frequency readout). `leftLimit`: they are not drawn further left than this. Hidden when `badges` is empty.
    void Show(const std::vector<AutoModeBadge>& badges, int rightEdge, int middle, int leftLimit, qint64 nowMs);

    [[nodiscard]] bool Lit(const QString& key, qint64 nowMs) const; ///< in the bright half of a flash

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct Seen {
        QString event;
        qint64 flashFrom = 0;
    };
    std::vector<AutoModeBadge> _badges;
    std::map<QString, Seen> _seen;
    qint64 _nowMs = 0;
    int _rows = 2; ///< two high; one column when there is no room for more beside the readout
};

} // namespace hl2::gui
