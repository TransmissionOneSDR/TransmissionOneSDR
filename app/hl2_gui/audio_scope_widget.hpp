#pragma once

// The waveform scope strip under a receiver's spectrum: its receive audio, and on RX1 the transmit audio while transmitting.

#include <cstdint>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include <QImage>
#include <QPainterPath>
#include <QPointF>
#include <QWidget>

#include "audio_scope.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QPainter;
class QPushButton;
class QTimer;

namespace hl2::gui {

/// What the strip draws.
enum class ScopeView { Waveform = 0, Spectrum = 1, Envelope = 2 };

/// How the audio spectrum is drawn.
// 2 was "LED bars", removed 2026-12-15; a saved 2 falls back to Classic. Heat keeps 3 so saved choices still match.
enum class SpectrumStyle { Classic = 0, Glow = 1, Heat = 3 };

/// How the waveform is drawn.
enum class WaveStyle { Classic = 0, Glow = 1, Bars = 2, Phosphor = 3 };

class AudioScopeWidget : public QWidget {
public:
    /// Gives the TX envelope view its source: the size of the processed transmit signal, filled only while transmitting.
    void SetEnvelopeSource(std::shared_ptr<AudioScopeBuffer> envelope);
    /// The audio filter edges (Hz) marked on the spectrum: the receive filter, or the transmit filter when `transmit`.
    void SetPassbandSource(std::function<std::pair<double, double>(bool transmit)> passband) { _passband = std::move(passband); }
    void SetView(ScopeView view);
    [[nodiscard]] ScopeView View() const;
    /// The smooth line through `points` (left to right) that every spectrum style but the bars draws.
    [[nodiscard]] static QPainterPath SmoothCurve(const std::vector<QPointF>& points);
    void SetStyle(SpectrumStyle style);
    [[nodiscard]] SpectrumStyle Style() const;
    void SetWaveformStyle(WaveStyle style);
    [[nodiscard]] WaveStyle WaveformStyle() const;
    /// Where the audio spectrum starts and how far it runs, in Hz.
    [[nodiscard]] std::pair<double, double> VisibleRange() const;
    /// The dB figures and their lines across the audio spectrum.
    [[nodiscard]] QCheckBox* DbScaleBox() const { return _dbScale; }
    /// The held peak of each FFT step in dB: it stays a moment, then falls.
    [[nodiscard]] const std::vector<float>& Peaks() const { return _peaks; }
    /// The spectrum view's picture: smoothed power per FFT step.
    [[nodiscard]] const std::vector<float>& Spectrum() const { return _spectrum; }

    /// `tx` and `transmitting` may be empty (RX2). `settingsSuffix` keeps each strip's own choices ("" or "Rx2").
    AudioScopeWidget(QWidget* parent, std::shared_ptr<AudioScopeBuffer> rx, std::shared_ptr<AudioScopeBuffer> tx, std::function<bool()> transmitting,
                     const QString& settingsSuffix);
    ~AudioScopeWidget() override;

    /// Takes the newest audio into the picture (the timer's work; nothing happens while frozen).
    void Refresh();
    [[nodiscard]] bool ShowingTransmit() const { return _showingTx; }
    [[nodiscard]] const std::vector<float>& Shown() const { return _shown; }
    [[nodiscard]] bool Clipped() const { return _clipHold > 0; }
    [[nodiscard]] QPushButton* FreezeButton() const { return _freeze; }
    [[nodiscard]] int WindowSamples() const;

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    [[nodiscard]] QRectF PlotArea() const;
    void SetWanted(bool wanted);
    void ViewChanged();
    void PaintTrace(QPainter& painter, const QRectF& area);
    void PaintWaveGlow(QPainter& painter, const QRectF& area, double gain);
    void PaintWaveBars(QPainter& painter, const QRectF& area, double gain);
    void PaintPhosphor(QPainter& painter, const QRectF& area, double gain);
    void PaintSpectrum(QPainter& painter, const QRectF& area);
    void PaintEnvelope(QPainter& painter, const QRectF& area);
    void PaintGlow(QPainter& painter, const QRectF& plot, double spanHz);
    void PaintHeat(QPainter& painter, const QRectF& plot, double spanHz);
    void HoldPeaks();
    void ClearSpectrum();
    void PaintCaption(QPainter& painter, const QRectF& area, const QString& caption);

    std::shared_ptr<AudioScopeBuffer> _rx;   // shared: the strip is destroyed after the main window's own members
    std::shared_ptr<AudioScopeBuffer> _tx;
    std::uint64_t _lastTotal = 0;
    int _staleRefreshes = 0;
    std::function<bool()> _transmitting;
    QWidget* _controls = nullptr;
    QComboBox* _time = nullptr;
    QComboBox* _height = nullptr;
    QComboBox* _view = nullptr;
    QComboBox* _envelopeTime = nullptr;
    QComboBox* _span = nullptr;
    QLabel* _timeLabel = nullptr;
    QLabel* _heightLabel = nullptr;
    QLabel* _spanLabel = nullptr;
    std::shared_ptr<AudioScopeBuffer> _envelope;
    std::function<std::pair<double, double>(bool)> _passband;
    std::vector<float> _spectrum;
    std::vector<float> _peaks;
    std::vector<int> _peakHold;
    QImage _history;   // the heat style's waterfall: one column per FFT step, newest row at the top
    std::vector<float> _rowLevels;   // the loudest dB of each step in the top row so far
    int _rowAge = 0;
    QComboBox* _style = nullptr;
    QComboBox* _waveStyle = nullptr;
    QLabel* _styleLabel = nullptr;
    QCheckBox* _dbScale = nullptr;
    QPushButton* _freeze = nullptr;
    QTimer* _timer = nullptr;
    std::vector<float> _shown;
    float _peak = 0.0f;
    int _clipHold = 0;   // refreshes the CLIP warning still stays up
    bool _showingTx = false;
    double _fromHz = 0.0;   // the lowest frequency the spectrum being drawn shows
};

} // namespace hl2::gui
