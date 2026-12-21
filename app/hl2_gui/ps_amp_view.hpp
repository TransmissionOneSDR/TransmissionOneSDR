#pragma once

#include <QString>
#include <QWidget>

#include "hl2/wdsp/wdsp_tx_channel.hpp"

namespace hl2::gui {

/// AmpView (WDSP guide 6.3.20): what PureSignal measured on the amplifier and the correction it works out, both against drive level.
/// Two graphs sharing the drive scale. Gain: blue is what each measured point asks for, red the correction. Phase: yellow measured, green correction.
class PsAmpView : public QWidget {
    Q_OBJECT
public:
    explicit PsAmpView(QWidget* parent = nullptr);

    void SetData(hl2::wdsp::TxChannel::PureSignalDisplay data);
    /// Takes the graph away and says why.
    void Clear(const QString& message);
    [[nodiscard]] bool HasData() const { return !_data.level.empty(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    hl2::wdsp::TxChannel::PureSignalDisplay _data;
    QString _message;
};

} // namespace hl2::gui
