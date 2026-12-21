#pragma once

#include <QCheckBox>
#include <QEvent>

namespace hl2::gui {

/// A second tick box for a setting whose own box is elsewhere (NR3 and DFN: the NR Group menu and Settings > Receive).
/// It is ticked and greyed out along with the original, carries its tooltip, and ticking either one works. The original stays in charge:
/// it is the one that is saved and acted on.
class MirrorCheck final : public QCheckBox {
public:
    MirrorCheck(QCheckBox* source, const QString& text, QWidget* parent) : QCheckBox(text, parent), _source(source) {
        setChecked(source->isChecked());
        setEnabled(source->isEnabled());
        setToolTip(source->toolTip());
        // Read the original rather than the signal's value: it may have unticked itself again (DFN that will not load).
        connect(source, &QCheckBox::toggled, this, [this] { setChecked(_source->isChecked()); });
        connect(this, &QCheckBox::toggled, source, &QCheckBox::setChecked);
        source->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == _source && event->type() == QEvent::EnabledChange) setEnabled(_source->isEnabled());
        if (watched == _source && event->type() == QEvent::ToolTipChange) setToolTip(_source->toolTip());   // why it would not start
        return QCheckBox::eventFilter(watched, event);
    }

private:
    QCheckBox* _source;
};

} // namespace hl2::gui
