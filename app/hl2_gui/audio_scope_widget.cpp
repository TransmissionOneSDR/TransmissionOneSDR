#include "audio_scope_widget.hpp"

#include <cmath>
#include <cstring>

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {

namespace {
/// A tip Qt will wrap: as plain text a long one is shown on a single line.
QString WrappingTip(const QString& text) { return "<qt>" + text + "</qt>"; }

constexpr int kSamplesPerMs = 48;     // the receive and microphone audio are both 48 kHz
constexpr int kDivisions = 10;
constexpr int kTriggerReach = 2400;   // 50 ms of extra audio to find a rising edge in
constexpr int kRefreshMs = 33;
constexpr int kClipHoldRefreshes = 1000 / kRefreshMs;
constexpr int kStaleRefreshes = 10;   // about a third of a second with no new audio: the old waveform is taken down
constexpr double kFloorDb = -100.0;
constexpr int kPeakHoldRefreshes = 700 / kRefreshMs;
constexpr float kPeakFallDb = 0.9f;   // per refresh, once the hold is over
constexpr int kHistoryRows = 24;        // about the waterfall's height in pixels, so no row is skipped when drawn
constexpr int kRefreshesPerRow = 4;     // each row is the loudest of this many looks: the rows together cover about 3 s

/// Blue for faint, through green and yellow, to red for loud.
QColor HeatColour(double db) {
    const double v = std::clamp((db + 85.0) / 65.0, 0.0, 1.0);
    return QColor::fromHslF(static_cast<float>((225.0 - 225.0 * v) / 360.0), 0.9f, static_cast<float>(0.18 + 0.4 * std::min(1.0, v * 1.4)));
}

/// The largest of `values` in each of `columns` equal slices of `spanHz` starting at `fromHz`.
std::vector<float> SliceMaximum(const std::vector<float>& values, int columns, double spanHz, double fromHz) {
    const double binHz = 24000.0 / static_cast<double>(values.size());
    std::vector<float> out(static_cast<std::size_t>(columns));
    for (int x = 0; x < columns; ++x) {
        const auto lo = std::min(static_cast<std::size_t>((fromHz + spanHz * x / columns) / binHz), values.size() - 1);
        const auto hi = std::clamp(static_cast<std::size_t>((fromHz + spanHz * (x + 1) / columns) / binHz), lo + 1, values.size());
        out[static_cast<std::size_t>(x)] = *std::max_element(values.begin() + static_cast<std::ptrdiff_t>(lo), values.begin() + static_cast<std::ptrdiff_t>(hi));
    }
    return out;
}

double LevelY(const QRectF& plot, double db) { return plot.top() + plot.height() * std::clamp(db / kFloorDb, 0.0, 1.0); }

// A soft glow round whatever `draw` draws in `area`: drawn small with a thin pen, then stretched back up. Far quicker than
// stroking the same lines with wide pens.
template <class Draw> void Halo(QPainter& painter, const QRectF& area, const QColor& colour, const Draw& draw) {
    constexpr double kShrink = 4.0;
    QImage small(std::max(1, static_cast<int>(area.width() / kShrink)), std::max(1, static_cast<int>(area.height() / kShrink)),
                 QImage::Format_ARGB32_Premultiplied);
    small.fill(Qt::transparent);
    {
        QPainter into(&small);
        into.setRenderHint(QPainter::Antialiasing);
        into.scale(small.width() / area.width(), small.height() / area.height());
        into.translate(-area.topLeft());
        QPen pen(colour, 1.0);
        pen.setCosmetic(true);
        into.setPen(pen);
        draw(into);
    }
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(area, small);
    painter.restore();
}

// The points a smooth curve is drawn through. With room to spare, one at the middle of every FFT step, so the curve has no flat
// stretches; otherwise the loudest step in each pixel, so nothing is skipped. `values` are powers, or already dB.
std::vector<QPointF> SpectrumPoints(const QRectF& plot, const std::vector<float>& values, bool isPower, double spanHz, double fromHz) {
    const auto level = [&](float value) { return LevelY(plot, isPower ? ScopePowerDb(value) : value); };
    const double binWidth = plot.width() * 24000.0 / static_cast<double>(values.size()) / spanHz;
    std::vector<QPointF> points;
    if (binWidth >= 1.0) {
        const double start = plot.left() - fromHz / 24000.0 * static_cast<double>(values.size()) * binWidth;   // where 0 Hz falls
        if (fromHz <= 0.0) points.emplace_back(plot.left(), level(values.front()));
        const double skip = std::floor((plot.left() - start) / binWidth) - 1.0;   // one step beyond the left edge
        for (std::size_t i = static_cast<std::size_t>(std::max(0.0, skip)); i < values.size(); ++i) {
            const double x = start + (static_cast<double>(i) + 0.5) * binWidth;
            points.emplace_back(x, level(values[i]));
            if (x > plot.right()) break;
        }
    } else {
        const std::vector<float> loudest = SliceMaximum(values, std::max(2, static_cast<int>(plot.width())), spanHz, fromHz);
        for (std::size_t i = 0; i < loudest.size(); ++i) points.emplace_back(plot.left() + static_cast<double>(i) + 0.5, level(loudest[i]));
    }
    return points;
}
} // namespace

AudioScopeWidget::AudioScopeWidget(QWidget* parent, std::shared_ptr<AudioScopeBuffer> rx, std::shared_ptr<AudioScopeBuffer> tx,
                                   std::function<bool()> transmitting,
                                   const QString& settingsSuffix)
    : QWidget(parent), _rx(std::move(rx)), _tx(std::move(tx)), _transmitting(std::move(transmitting)) {
    setObjectName("audioScope" + settingsSuffix);
    setFixedHeight(150);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    _controls = new QWidget(this);
    auto* row = new QHBoxLayout(_controls);
    row->setContentsMargins(4, 1, 4, 1);
    row->addStretch(1);
    row->addWidget(new QLabel("View:", _controls));
    _view = new QComboBox(_controls);
    _view->setAccessibleName("Scope view");
    _view->addItem("Waveform", static_cast<int>(ScopeView::Waveform));
    _view->addItem("Audio spectrum", static_cast<int>(ScopeView::Spectrum));
    _view->setToolTip(WrappingTip("What the scope shows. Waveform: the audio over time. Audio spectrum: which tones are in the audio, with the filter "
                      "edges marked. On RX1 these show your transmit audio, before processing, while you transmit."));
    row->addWidget(_view);
    _styleLabel = new QLabel("Style:", _controls);
    row->addWidget(_styleLabel);
    _style = new QComboBox(_controls);
    _style->setAccessibleName("Audio spectrum style");
    _style->addItem("Classic", static_cast<int>(SpectrumStyle::Classic));
    _style->addItem("Smooth glow", static_cast<int>(SpectrumStyle::Glow));
    _style->addItem("Heat and waterfall", static_cast<int>(SpectrumStyle::Heat));
    _style->setToolTip(WrappingTip("How the audio spectrum is drawn. Classic: a plain line. Smooth glow: a soft, finely detailed curve with a thin line holding the recent "
                                   "peaks and the filter range shaded. Heat and waterfall: colour shows the "
                                   "level, with the last few seconds scrolling underneath."));
    row->addWidget(_style);
    _waveStyle = new QComboBox(_controls);
    _waveStyle->setAccessibleName("Waveform style");
    _waveStyle->addItem("Classic", static_cast<int>(WaveStyle::Classic));
    _waveStyle->addItem("Smooth glow", static_cast<int>(WaveStyle::Glow));
    _waveStyle->addItem("Level bars", static_cast<int>(WaveStyle::Bars));
    _waveStyle->addItem("Phosphor", static_cast<int>(WaveStyle::Phosphor));
    _waveStyle->setToolTip(WrappingTip("How the waveform is drawn. Classic: a thin trace. Smooth glow: a soft filled shape with a bright centre showing "
                                       "the average loudness. Level bars: rounded bars, green when quiet and through yellow to red near full scale. "
                                       "Phosphor: a glowing line like a bench oscilloscope."));
    row->addWidget(_waveStyle);
    _timeLabel = new QLabel("Time / div:", _controls);
    row->addWidget(_timeLabel);
    _time = new QComboBox(_controls);
    _time->setAccessibleName("Scope time per division");
    for (const int ms : {1, 2, 5, 10, 20, 50}) _time->addItem(QString("%1 ms").arg(ms), ms);
    _time->setToolTip(WrappingTip("How much time each of the ten squares across the scope covers."));
    row->addWidget(_time);
    _envelopeTime = new QComboBox(_controls);
    _envelopeTime->setAccessibleName("Envelope time per division");
    for (const int ms : {10, 20, 50, 100}) _envelopeTime->addItem(QString("%1 ms").arg(ms), ms);
    _envelopeTime->setToolTip(WrappingTip("How much time each of the ten squares across the transmit envelope covers."));
    row->addWidget(_envelopeTime);
    _spanLabel = new QLabel("Span:", _controls);
    row->addWidget(_spanLabel);
    _span = new QComboBox(_controls);
    _span->setAccessibleName("Audio spectrum span");
    _span->addItem("Filter, centred", 0);
    for (const int khz : {3, 5, 10}) _span->addItem(QString("%1 kHz").arg(khz), khz);
    _span->setToolTip(WrappingTip("What the audio spectrum shows across its width. Filter, centred: just your filter's range, in the middle. "
                                  "3, 5 or 10 kHz: from 0 up to that."));
    row->addWidget(_span);
    _dbScale = new QCheckBox("dB scale", _controls);
    _dbScale->setAccessibleName("Audio spectrum dB scale");
    _dbScale->setToolTip(WrappingTip("The dB figures and their lines across the audio spectrum. Untick for a clean picture."));
    const QString dbScaleKey = "gui/audioScopeDbScale" + settingsSuffix;
    _dbScale->setChecked(QSettings().value(dbScaleKey, true).toBool());
    connect(_dbScale, &QCheckBox::toggled, this, [this, dbScaleKey](bool on) {
        QSettings().setValue(dbScaleKey, on);
        update();
    });
    row->addWidget(_dbScale);
    _heightLabel = new QLabel("Height:", _controls);
    row->addWidget(_heightLabel);
    _height = new QComboBox(_controls);
    _height->setAccessibleName("Scope height");
    for (const int times : {1, 2, 4, 8, 16}) _height->addItem(QString("x%1").arg(times), times);
    _height->setToolTip(WrappingTip("Magnifies a quiet waveform. It changes only the picture: the dB figure and the CLIP warning use the real level."));
    row->addWidget(_height);
    _freeze = new QPushButton("Freeze", _controls);
    _freeze->setObjectName("modeQuickButton");
    _freeze->setCheckable(true);
    _freeze->setToolTip(WrappingTip("Holds the picture still so you can look at it. Press again to carry on."));
    row->addWidget(_freeze);
    layout->addWidget(_controls);
    layout->addStretch(1);

    const auto restore = [this, &settingsSuffix](QComboBox* box, const QString& key, int usual) {
        const QString full = "gui/audioScope" + key + settingsSuffix;
        const int index = box->findData(QSettings().value(full, usual).toInt());
        box->setCurrentIndex(index >= 0 ? index : box->findData(usual));
        connect(box, &QComboBox::currentIndexChanged, this, [this, box, full](int) {
            QSettings().setValue(full, box->currentData().toInt());
            update();
        });
    };
    restore(_time, "TimeMs", 5);
    restore(_height, "Height", 1);
    restore(_envelopeTime, "EnvelopeMs", 50);
    restore(_span, "SpanKhz", 0);
    restore(_style, "Style", static_cast<int>(SpectrumStyle::Classic));
    restore(_waveStyle, "WaveStyle", static_cast<int>(WaveStyle::Classic));
    restore(_view, "View", static_cast<int>(ScopeView::Waveform));
    connect(_view, &QComboBox::currentIndexChanged, this, [this](int) { ViewChanged(); });
    ViewChanged();
    // The envelope item arrives later (SetEnvelopeSource): remember that it was the saved choice.
    setProperty("savedView", QSettings().value("gui/audioScopeView" + settingsSuffix, 0).toInt());

    _timer = new QTimer(this);
    _timer->setInterval(kRefreshMs);
    connect(_timer, &QTimer::timeout, this, [this] { Refresh(); });
}

AudioScopeWidget::~AudioScopeWidget() { SetWanted(false); }

void AudioScopeWidget::SetEnvelopeSource(std::shared_ptr<AudioScopeBuffer> envelope) {
    if (!envelope || _envelope) return;
    _envelope = std::move(envelope);
    const bool wasSaved = property("savedView").toInt() == static_cast<int>(ScopeView::Envelope);
    _view->addItem("TX envelope", static_cast<int>(ScopeView::Envelope));
    _view->setToolTip(_view->toolTip().chopped(5) +   // inside the closing </qt>
                      " TX envelope: the size of your transmit signal after processing, as sent to the radio. Flat tops mean it is being "
                      "limited hard. It does not show the TX power setting or the amplifier.</qt>");
    if (wasSaved) SetView(ScopeView::Envelope);
}

void AudioScopeWidget::SetView(ScopeView view) {
    const int index = _view->findData(static_cast<int>(view));
    if (index >= 0) _view->setCurrentIndex(index);
}

ScopeView AudioScopeWidget::View() const { return static_cast<ScopeView>(_view->currentData().toInt()); }

void AudioScopeWidget::SetStyle(SpectrumStyle style) {
    const int index = _style->findData(static_cast<int>(style));
    if (index >= 0) _style->setCurrentIndex(index);
}

SpectrumStyle AudioScopeWidget::Style() const { return static_cast<SpectrumStyle>(_style->currentData().toInt()); }

void AudioScopeWidget::SetWaveformStyle(WaveStyle style) {
    const int index = _waveStyle->findData(static_cast<int>(style));
    if (index >= 0) _waveStyle->setCurrentIndex(index);
}

WaveStyle AudioScopeWidget::WaveformStyle() const { return static_cast<WaveStyle>(_waveStyle->currentData().toInt()); }

void AudioScopeWidget::ClearSpectrum() {
    _spectrum.clear();
    _peaks.clear();
    _peakHold.clear();
    _history = QImage();
    _rowLevels.clear();
    _rowAge = 0;
}

// Kept up whatever the style.
void AudioScopeWidget::HoldPeaks() {
    if (_spectrum.empty()) return;
    if (_peaks.size() != _spectrum.size()) {
        _peaks.assign(_spectrum.size(), static_cast<float>(kFloorDb));
        _peakHold.assign(_spectrum.size(), 0);
    }
    if (_history.width() != static_cast<int>(_spectrum.size()) && !_spectrum.empty()) {
        _history = QImage(static_cast<int>(_spectrum.size()), kHistoryRows, QImage::Format_RGB32);
        _history.fill(QColor(6, 9, 14));
        _rowAge = 0;
    }
    if (_rowAge == 0) {   // the top row is finished: move everything down and start a new one
        for (int y = _history.height() - 1; y > 0; --y)
            std::memcpy(_history.scanLine(y), _history.constScanLine(y - 1), static_cast<std::size_t>(_history.bytesPerLine()));
        _rowLevels.assign(_spectrum.size(), static_cast<float>(kFloorDb));
    }
    _rowAge = (_rowAge + 1) % kRefreshesPerRow;
    for (std::size_t i = 0; i < _spectrum.size(); ++i) {
        const float db = ScopePowerDb(_spectrum[i]);
        if (db >= _peaks[i]) {
            _peaks[i] = db;
            _peakHold[i] = kPeakHoldRefreshes;
        } else if (_peakHold[i] > 0) --_peakHold[i];
        else _peaks[i] = std::max(db, _peaks[i] - kPeakFallDb);
        _rowLevels[i] = std::max(_rowLevels[i], db);
        reinterpret_cast<QRgb*>(_history.scanLine(0))[i] = HeatColour(_rowLevels[i]).rgb();
    }
}

void AudioScopeWidget::ViewChanged() {
    const ScopeView view = View();
    const bool waveform = view == ScopeView::Waveform;
    const bool spectrum = view == ScopeView::Spectrum;
    _timeLabel->setVisible(!spectrum);
    _time->setVisible(waveform);
    _envelopeTime->setVisible(view == ScopeView::Envelope);
    _spanLabel->setVisible(spectrum);
    _span->setVisible(spectrum);
    _dbScale->setVisible(spectrum);
    _styleLabel->setVisible(spectrum || waveform);
    _style->setVisible(spectrum);
    _waveStyle->setVisible(waveform);
    _heightLabel->setVisible(waveform);
    _height->setVisible(waveform);
    // A held or old picture belongs to the view it was taken in.
    if (_freeze->isChecked()) _freeze->setChecked(false);
    _shown.clear();
    ClearSpectrum();
    _peak = 0.0f;
    _clipHold = 0;
    _lastTotal = 0;
    _staleRefreshes = 0;
    if (_envelope) _envelope->SetWanted(isVisible() && view == ScopeView::Envelope);
    update();
}

int AudioScopeWidget::WindowSamples() const { return _time->currentData().toInt() * kSamplesPerMs * kDivisions; }

void AudioScopeWidget::SetWanted(bool wanted) {
    if (_rx) _rx->SetWanted(wanted);
    if (_tx) _tx->SetWanted(wanted);
    if (_envelope) _envelope->SetWanted(wanted && View() == ScopeView::Envelope);
}

void AudioScopeWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    SetWanted(true);
    _timer->start();
}

void AudioScopeWidget::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    _timer->stop();
    SetWanted(false);
}

void AudioScopeWidget::Refresh() {
    if (isVisible()) SetWanted(true);   // another strip on the same audio may have been hidden since
    if (_freeze->isChecked()) return;
    const bool tx = _tx && _transmitting && _transmitting();
    if (tx != _showingTx) {
        ClearSpectrum();   // the smoothing must not blend one source into the other
        _clipHold = 0;
        _staleRefreshes = 0;
    }
    _showingTx = tx;
    const ScopeView view = View();
    const AudioScopeBuffer* source = (view == ScopeView::Envelope ? _envelope : tx ? _tx : _rx).get();
    if (!source) return;
    const std::uint64_t total = source->Total();
    _staleRefreshes = total == _lastTotal ? _staleRefreshes + 1 : 0;
    _lastTotal = total;
    if (_staleRefreshes >= kStaleRefreshes) {
        _shown.clear();
        ClearSpectrum();
        _peak = 0.0f;
        _clipHold = 0;
        update();
        return;
    }
    if (view == ScopeView::Envelope) {
        _shown = source->Latest(static_cast<std::size_t>(_envelopeTime->currentData().toInt()) * kSamplesPerMs * kDivisions);
        _peak = ScopePeak(_shown);
        _clipHold = 0;   // the limiter holds the processed signal at full scale on purpose: no clip warning here
        update();
        return;
    }
    if (view == ScopeView::Spectrum) {
        const std::size_t size = kScopeFineFftSize;
        const std::vector<float> latest = source->Latest(size);
        const std::vector<float> power = ScopeSpectrumPower(latest, size);
        if (_spectrum.size() != power.size()) _spectrum = power;
        else
            for (std::size_t i = 0; i < power.size(); ++i) {
                // Fine curves rise quickly and settle gently, so they move without jitter.
                const float take = power[i] > _spectrum[i] ? 0.45f : 0.18f;
                _spectrum[i] += take * (power[i] - _spectrum[i]);
            }
        HoldPeaks();
        _shown = latest;
        _peak = ScopePeak(source->Latest(kSamplesPerMs * (kRefreshMs + 5)));
        if (_peak >= kScopeClipLevel) _clipHold = kClipHoldRefreshes;
        else if (_clipHold > 0) --_clipHold;
        update();
        return;
    }
    const auto window = static_cast<std::size_t>(WindowSamples());
    const std::vector<float> latest = source->Latest(window + kTriggerReach);
    const std::size_t start = ScopeTriggerStart(latest, window);
    const std::size_t count = std::min(window, latest.size() - start);
    _shown.assign(latest.begin() + static_cast<std::ptrdiff_t>(start), latest.begin() + static_cast<std::ptrdiff_t>(start + count));
    // The warning looks at everything since the last look, not only the part drawn.
    const std::vector<float> since = source->Latest(kSamplesPerMs * (kRefreshMs + 5));
    _peak = ScopePeak(since);
    if (_peak >= kScopeClipLevel) _clipHold = kClipHoldRefreshes;
    else if (_clipHold > 0) --_clipHold;
    update();
}

QRectF AudioScopeWidget::PlotArea() const {
    const double top = _controls ? _controls->height() : 0;
    return QRectF(0.0, top, width(), std::max(0.0, height() - top));
}

void AudioScopeWidget::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    const QRectF area = PlotArea();
    painter.fillRect(rect(), QColor(6, 9, 14));
    if (area.height() < 10.0) return;
    switch (View()) {
    case ScopeView::Spectrum: PaintSpectrum(painter, area); break;
    case ScopeView::Envelope: PaintEnvelope(painter, area); break;
    default: PaintTrace(painter, area); break;
    }
    if (_clipHold > 0) {
        painter.setPen(QColor(255, 80, 80));
        painter.drawText(area.adjusted(6.0, 2.0, -6.0, -2.0), Qt::AlignTop | Qt::AlignRight, "CLIP");
    }
}

void AudioScopeWidget::PaintCaption(QPainter& painter, const QRectF& area, const QString& caption) {
    painter.setPen(QColor(205, 215, 225));
    painter.drawText(area.adjusted(6.0, 2.0, -6.0, -2.0), Qt::AlignTop | Qt::AlignLeft,
                     _freeze->isChecked() ? caption + "   (frozen)" : caption);
}

void AudioScopeWidget::PaintTrace(QPainter& painter, const QRectF& area) {
    const double middle = area.center().y();
    const double half = area.height() / 2.0 - 2.0;

    painter.setPen(QPen(QColor(40, 52, 66), 1));
    for (int i = 0; i <= kDivisions; ++i) {
        const double x = area.left() + area.width() * i / kDivisions;
        painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
    }
    painter.setPen(QPen(QColor(70, 86, 104), 1));
    painter.drawLine(QPointF(area.left(), middle), QPointF(area.right(), middle));

    // Full scale (red) and 6 dB under it (amber), where they fall inside the picture at this height.
    const double gain = _height->currentData().toInt();
    const auto guide = [&](double level, const QColor& colour) {
        if (level * gain > 1.0001) return;
        painter.setPen(QPen(colour, 1, Qt::DashLine));
        for (const double sign : {-1.0, 1.0}) {
            const double y = middle - sign * level * gain * half;
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
        }
    };
    guide(1.0, QColor(190, 60, 60));
    guide(0.5, QColor(170, 130, 40));

    painter.save();
    painter.setClipRect(area);
    switch (WaveformStyle()) {
    case WaveStyle::Glow: PaintWaveGlow(painter, area, gain); break;
    case WaveStyle::Bars: PaintWaveBars(painter, area, gain); break;
    case WaveStyle::Phosphor: PaintPhosphor(painter, area, gain); break;
    default: {
        const std::vector<ScopeColumn> columns = ScopeColumns(_shown, static_cast<std::size_t>(std::max(1, width())));
        painter.setPen(QPen(_showingTx ? QColor(255, 170, 60) : QColor(80, 235, 140), 1));
        const auto yOf = [&](float sample) { return middle - std::clamp(sample * gain, -1.0, 1.0) * half; };
        for (std::size_t x = 0; x < columns.size(); ++x) {
            const double top = yOf(columns[x].high);
            const double bottom = std::max(yOf(columns[x].low), top + 1.0);
            painter.drawLine(QPointF(x + 0.5, top), QPointF(x + 0.5, bottom));
        }
    }
    }
    painter.restore();

    const QString level = _shown.empty() ? QString("no audio")
                          : _peak > 0.00001f ? QString("peak %1 dB").arg(20.0 * std::log10(_peak), 0, 'f', 1) : QString("silent");
    PaintCaption(painter, area, QString("%1   %2").arg(_showingTx ? "TX audio in" : "RX audio", level));
}

// A soft shape filled from the middle line out to the highest and lowest of each few pixels (so no peak is lost). When each of
// those covers enough audio to hold a whole cycle or so, the average loudness is drawn inside it as a bright core.
void AudioScopeWidget::PaintWaveGlow(QPainter& painter, const QRectF& area, double gain) {
    const std::size_t count = static_cast<std::size_t>(std::max(2.0, area.width() / 4.0));
    const std::vector<ScopeColumn> columns = ScopeColumns(_shown, count);
    if (columns.empty()) return;
    painter.setRenderHint(QPainter::Antialiasing);
    const double middle = area.center().y();
    const double half = area.height() / 2.0 - 2.0;
    const auto yOf = [&](double level) { return middle - std::clamp(level * gain, -1.0, 1.0) * half; };
    std::vector<QPointF> high, low, loud, under;
    const std::size_t n = _shown.size();
    for (std::size_t i = 0; i < count; ++i) {
        const double x = area.left() + area.width() * static_cast<double>(i) / static_cast<double>(count - 1);
        const std::size_t from = std::min(i * n / count, n - 1);
        const std::size_t to = std::clamp((i + 1) * n / count, from + 1, n);
        double sum = 0.0;
        for (std::size_t k = from; k < to; ++k) sum += static_cast<double>(_shown[k]) * _shown[k];
        const double average = std::sqrt(sum / static_cast<double>(to - from));
        high.emplace_back(x, yOf(std::max(columns[i].high, 0.0f)));
        low.emplace_back(x, yOf(std::min(columns[i].low, 0.0f)));
        loud.emplace_back(x, yOf(average));
        under.emplace_back(x, yOf(-average));
    }
    const auto between = [](const std::vector<QPointF>& upper, const std::vector<QPointF>& lower) {
        QPainterPath path = SmoothCurve(upper);
        path.lineTo(lower.back());
        path.connectPath(SmoothCurve(lower).toReversed());
        path.closeSubpath();
        return path;
    };
    const QColor colour = _showingTx ? QColor(255, 170, 60) : QColor(70, 245, 200);
    const auto faded = [](QColor c, int alpha) { c.setAlpha(alpha); return c; };
    QLinearGradient shade(0.0, area.top(), 0.0, area.bottom());
    shade.setColorAt(0.0, faded(colour, 185));
    shade.setColorAt(0.5, faded(_showingTx ? QColor(220, 110, 30) : QColor(30, 130, 210), 55));
    shade.setColorAt(1.0, faded(colour, 185));
    painter.fillPath(between(high, low), shade);
    if (n / count >= 48)   // shorter than a millisecond is only part of a cycle: its average says nothing about loudness
        painter.fillPath(between(loud, under), faded(_showingTx ? QColor(255, 232, 200) : QColor(210, 255, 244), 150));
    const QPainterPath top = SmoothCurve(high), bottom = SmoothCurve(low);
    const auto edges = [&](QPainter& into) {
        into.setBrush(Qt::NoBrush);
        into.drawPath(top);
        into.drawPath(bottom);
    };
    Halo(painter, area, faded(colour, 150), edges);
    painter.setPen(QPen(colour, 1.0));
    edges(painter);
}

// Rounded bars, the same above and below the middle, as long as the loudest sample under each. The colour follows the real level,
// whatever the Height magnification: red only near full scale.
void AudioScopeWidget::PaintWaveBars(QPainter& painter, const QRectF& area, double gain) {
    const std::vector<ScopeColumn> columns = ScopeColumns(_shown, static_cast<std::size_t>(std::max(1.0, area.width() / 6.0)));
    if (columns.empty()) return;
    painter.setRenderHint(QPainter::Antialiasing);
    const double middle = area.center().y();
    const double half = area.height() / 2.0 - 2.0;
    const double full = half * gain;   // where full scale falls, often outside the picture
    QLinearGradient shade(0.0, middle - full, 0.0, middle + full);
    for (const auto& [level, colour] : {std::pair{1.0, QColor(255, 65, 75)}, std::pair{0.75, QColor(255, 165, 45)}, std::pair{0.5, QColor(215, 235, 60)},
                                        std::pair{0.25, QColor(60, 225, 120)}, std::pair{0.0, QColor(30, 190, 165)}}) {
        shade.setColorAt(0.5 - level / 2.0, colour);
        shade.setColorAt(0.5 + level / 2.0, colour);
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(shade);
    const double slot = area.width() / static_cast<double>(columns.size());
    for (std::size_t i = 0; i < columns.size(); ++i) {
        const double peak = std::max(columns[i].high, -columns[i].low);
        const double reach = std::max(1.0, std::clamp(peak * gain, 0.0, 1.0) * half);
        painter.drawRoundedRect(QRectF(area.left() + static_cast<double>(i) * slot + 1.0, middle - reach, slot - 2.0, reach * 2.0), 2.0, 2.0);
    }
}

// A glowing line, as on a bench oscilloscope: through every sample when there is room, otherwise up and down each pixel's range.
void AudioScopeWidget::PaintPhosphor(QPainter& painter, const QRectF& area, double gain) {
    if (_shown.size() < 2) return;
    const double middle = area.center().y();
    const double half = area.height() / 2.0 - 2.0;
    const auto yOf = [&](float sample) { return middle - std::clamp(sample * gain, -1.0, 1.0) * half; };
    QPolygonF line;
    const auto pixels = static_cast<std::size_t>(std::max(1.0, area.width()));
    if (_shown.size() <= pixels * 2) {
        for (std::size_t i = 0; i < _shown.size(); ++i)
            line << QPointF(area.left() + area.width() * static_cast<double>(i) / static_cast<double>(_shown.size() - 1), yOf(_shown[i]));
    } else {
        const std::vector<ScopeColumn> columns = ScopeColumns(_shown, pixels);
        for (std::size_t x = 0; x < columns.size(); ++x) {
            const double at = area.left() + static_cast<double>(x) + 0.5;
            const bool up = x % 2 == 0;   // turn about, so the line carries on from where the last pixel ended
            line << QPointF(at, yOf(up ? columns[x].low : columns[x].high)) << QPointF(at, yOf(up ? columns[x].high : columns[x].low));
        }
    }
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor colour = _showingTx ? QColor(255, 180, 90) : QColor(90, 255, 130);
    Halo(painter, area, QColor(colour.red(), colour.green(), colour.blue(), 130), [&](QPainter& into) { into.drawPolyline(line); });
    painter.setPen(QPen(colour, 1.0));
    painter.drawPolyline(line);
}

// Where the spectrum starts and how far it runs. "Filter, centred" leaves the same margin each side of the filter, so its middle is
// the middle of the picture; the margin never takes the start below 0 Hz.
std::pair<double, double> AudioScopeWidget::VisibleRange() const {
    const int khz = _span->currentData().toInt();
    if (khz > 0) return {0.0, khz * 1000.0};
    if (_passband) {
        const auto [low, high] = _passband(_showingTx);
        if (high > low) {
            const double margin = std::min(std::max(100.0, (high - low) * 0.08), std::max(0.0, low));
            const double from = std::max(0.0, low - margin);
            return {from, std::min(24000.0, high + margin) - from};
        }
    }
    return {0.0, 5000.0};
}

namespace {

// Shades the area between a trace and the bottom of the plot. Qt takes tens of milliseconds to fill a long jagged shape, so the
// shading is built one screen column at a time in a small picture and laid down in one go (2026-12-26, sluggish on Linux).
void ShadeUnder(QPainter& painter, const QRectF& plot, const QList<QPolygonF>& line, const QColor& colour) {
    const qreal dpr = painter.device()->devicePixelRatioF();
    const int width = static_cast<int>(std::ceil(plot.width() * dpr));
    const int height = static_cast<int>(std::ceil(plot.height() * dpr));
    if (width <= 0 || height <= 0) return;
    std::vector<int> top(static_cast<std::size_t>(width), height);
    for (const QPolygonF& part : line) {
        for (qsizetype i = 1; i < part.size(); ++i) {
            const double x0 = (part[i - 1].x() - plot.left()) * dpr;
            const double x1 = (part[i].x() - plot.left()) * dpr;
            for (int x = std::max(0, static_cast<int>(x0)); x < width && x <= static_cast<int>(x1); ++x) {
                const double f = x1 > x0 ? std::clamp((x + 0.5 - x0) / (x1 - x0), 0.0, 1.0) : 0.0;
                const double y = (part[i - 1].y() + f * (part[i].y() - part[i - 1].y()) - plot.top()) * dpr;
                top[static_cast<std::size_t>(x)] = std::clamp(static_cast<int>(std::lround(y)), 0, height);
            }
        }
    }
    QImage shade(width, height, QImage::Format_ARGB32_Premultiplied);
    shade.fill(Qt::transparent);
    const QRgb pixel = qPremultiply(colour.rgba());
    for (int y = 0; y < height; ++y) {
        auto* row = reinterpret_cast<QRgb*>(shade.scanLine(y));
        for (int x = 0; x < width; ++x)
            if (y >= top[static_cast<std::size_t>(x)]) row[x] = pixel;
    }
    shade.setDevicePixelRatio(dpr);
    painter.drawImage(plot.topLeft(), shade);
}

}  // namespace

void AudioScopeWidget::PaintSpectrum(QPainter& painter, const QRectF& area) {
    const auto [fromHz, spanHz] = VisibleRange();
    _fromHz = fromHz;
    const double endHz = fromHz + spanHz;
    const double binHz = _spectrum.empty() ? 48000.0 / static_cast<double>(kScopeFftSize) : 24000.0 / static_cast<double>(_spectrum.size());
    const SpectrumStyle style = Style();
    const double fallHeight = style == SpectrumStyle::Heat ? std::round(area.height() * 0.22) : 0.0;
    const QRectF plot = area.adjusted(0.0, 0.0, 0.0, -14.0 - fallHeight);   // under it: the frequency figures, then the waterfall
    const auto xOf = [&](double hz) { return plot.left() + plot.width() * (hz - fromHz) / spanHz; };
    const auto yOf = [&](double db) { return plot.top() + plot.height() * std::clamp(db / kFloorDb, 0.0, 1.0); };

    painter.setPen(QPen(QColor(40, 52, 66), 1));
    for (int db = -20; _dbScale->isChecked() && db > kFloorDb; db -= 20) {
        painter.setPen(QPen(QColor(40, 52, 66), 1));
        painter.drawLine(QPointF(plot.left(), yOf(db)), QPointF(plot.right(), yOf(db)));
        painter.setPen(QColor(140, 155, 172));
        painter.drawText(QRectF(plot.right() - 70.0, yOf(db) - 14.0, 66.0, 14.0), Qt::AlignRight | Qt::AlignBottom, QString("%1 dB").arg(db));
    }
    const double stepHz = spanHz > 6000.0 ? 1000.0 : spanHz > 2000.0 ? 500.0 : spanHz > 900.0 ? 200.0 : 100.0;
    for (double hz = std::ceil(fromHz / stepHz) * stepHz; hz <= endHz + 1.0; hz += stepHz) {
        painter.setPen(QPen(QColor(40, 52, 66), 1));
        painter.drawLine(QPointF(xOf(hz), plot.top()), QPointF(xOf(hz), plot.bottom()));
        if (hz <= fromHz || hz >= endHz) continue;
        painter.setPen(QColor(140, 155, 172));
        painter.drawText(QRectF(xOf(hz) - 40.0, plot.bottom(), 80.0, 14.0), Qt::AlignCenter,
                         hz < 1000.0 ? QString("%1 Hz").arg(hz, 0, 'f', 0) : QString("%1 kHz").arg(hz / 1000.0));
    }

    std::size_t strongest = 0;
    if (!_spectrum.empty()) {
        painter.save();
        switch (style) {
        case SpectrumStyle::Glow: PaintGlow(painter, plot, spanHz); break;
        case SpectrumStyle::Heat: PaintHeat(painter, plot, spanHz); break;
        default: {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setClipRect(plot);
            const QList<QPolygonF> line = SmoothCurve(SpectrumPoints(plot, _spectrum, true, spanHz, _fromHz)).toSubpathPolygons();
            const QColor colour = _showingTx ? QColor(255, 170, 60) : QColor(80, 235, 140);
            QColor soft = colour;
            soft.setAlpha(60);
            ShadeUnder(painter, plot, line, soft);
            // One screen pixel wide: a wider smooth line is many times slower to draw at 125% screen scaling.
            QPen pen(colour, 1.0);
            pen.setCosmetic(true);
            painter.setPen(pen);
            for (const QPolygonF& part : line) painter.drawPolyline(part);
        }
        }
        painter.restore();
        if (style == SpectrumStyle::Heat && !_history.isNull()) {
            const double fromBin = std::min<double>(_history.width() - 1, fromHz / binHz);
            const double bins = std::min<double>(_history.width() - fromBin, spanHz / binHz);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QRectF(plot.left(), plot.bottom() + 14.0, plot.width(), fallHeight), _history, QRectF(fromBin, 0.0, bins, _history.height()));
        }
        // The strongest in what is shown, but not the steady offset at 0 Hz.
        const auto first = std::min(std::max(_spectrum.size() / 1024, static_cast<std::size_t>(fromHz / binHz)), _spectrum.size() - 1);
        const auto last = std::clamp(static_cast<std::size_t>(endHz / binHz), first + 1, _spectrum.size());
        strongest = static_cast<std::size_t>(std::max_element(_spectrum.begin() + static_cast<std::ptrdiff_t>(first),
                                                              _spectrum.begin() + static_cast<std::ptrdiff_t>(last)) - _spectrum.begin());
    }

    QString filter;
    if (_passband) {
        const auto [low, high] = _passband(_showingTx);
        painter.setPen(QPen(QColor(90, 180, 255), 1, Qt::DashLine));
        for (const double edge : {low, high})
            if (edge > fromHz && edge < endHz) painter.drawLine(QPointF(xOf(edge), plot.top()), QPointF(xOf(edge), plot.bottom()));
        filter = QString("   filter %1 to %2 Hz").arg(low, 0, 'f', 0).arg(high, 0, 'f', 0);
    }

    QString caption = _showingTx ? "TX audio in" : "RX audio";
    if (_spectrum.empty()) caption += "   no audio";
    else if (ScopePowerDb(_spectrum[strongest]) > kFloorDb)
        caption += QString("   strongest %1 Hz at %2 dB").arg(strongest * binHz, 0, 'f', 0).arg(ScopePowerDb(_spectrum[strongest]), 0, 'f', 0);
    else caption += "   silent";
    PaintCaption(painter, area, caption + filter);
}

// Through every point and never beyond its neighbours, so a sharp tone keeps its real height (monotone cubic).
QPainterPath AudioScopeWidget::SmoothCurve(const std::vector<QPointF>& points) {
    if (points.empty()) return {};
    const auto slopeAt = [&](std::size_t i) {
        if (i == 0 || i + 1 >= points.size()) return 0.0;
        const double before = (points[i].y() - points[i - 1].y()) / (points[i].x() - points[i - 1].x());
        const double after = (points[i + 1].y() - points[i].y()) / (points[i + 1].x() - points[i].x());
        return before * after <= 0.0 ? 0.0 : 2.0 * before * after / (before + after);   // flat at every peak and dip
    };
    QPainterPath path(points.front());
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        const double third = (points[i + 1].x() - points[i].x()) / 3.0;
        path.cubicTo(points[i] + QPointF(third, slopeAt(i) * third), points[i + 1] - QPointF(third, slopeAt(i + 1) * third), points[i + 1]);
    }
    return path;
}

void AudioScopeWidget::PaintGlow(QPainter& painter, const QRectF& plot, double spanHz) {
    painter.setRenderHint(QPainter::Antialiasing);
    if (_passband) {
        const auto [low, high] = _passband(_showingTx);
        const double from = plot.left() + plot.width() * std::clamp((low - _fromHz) / spanHz, 0.0, 1.0);
        const double to = plot.left() + plot.width() * std::clamp((high - _fromHz) / spanHz, 0.0, 1.0);
        painter.fillRect(QRectF(from, plot.top(), std::max(0.0, to - from), plot.height()), QColor(80, 170, 255, 20));
    }
    painter.setClipRect(plot);
    const QPainterPath curve = SmoothCurve(SpectrumPoints(plot, _spectrum, true, spanHz, _fromHz));

    const QColor colour = _showingTx ? QColor(255, 170, 60) : QColor(70, 245, 200);
    QPainterPath fill = curve;
    fill.lineTo(plot.bottomRight());
    fill.lineTo(plot.bottomLeft());
    QLinearGradient shade(0.0, plot.top(), 0.0, plot.bottom());
    const auto faded = [](QColor c, int alpha) { c.setAlpha(alpha); return c; };
    shade.setColorAt(0.0, faded(colour, 190));
    shade.setColorAt(0.55, faded(_showingTx ? QColor(220, 110, 30) : QColor(30, 170, 220), 80));
    shade.setColorAt(1.0, faded(_showingTx ? QColor(150, 60, 20) : QColor(30, 80, 200), 5));
    painter.fillPath(fill, shade);
    // Wide see-through pens cost most of the frame here, so the glow is a Halo and the lines are one pixel wide.
    const QList<QPolygonF> line = curve.toSubpathPolygons();
    const auto trace = [&](QPainter& into) {
        for (const QPolygonF& part : line) into.drawPolyline(part);
    };
    Halo(painter, plot, faded(colour, 170), trace);
    painter.setPen(QPen(colour, 1.0));
    trace(painter);
    if (!_peaks.empty()) {
        painter.setPen(QPen(QColor(255, 255, 255, 115), 1));
        for (const QPolygonF& part : SmoothCurve(SpectrumPoints(plot, _peaks, false, spanHz, _fromHz)).toSubpathPolygons()) painter.drawPolyline(part);
    }
}

void AudioScopeWidget::PaintHeat(QPainter& painter, const QRectF& plot, double spanHz) {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setClipRect(plot);
    const std::vector<QPointF> points = SpectrumPoints(plot, _spectrum, true, spanHz, _fromHz);
    const QPainterPath curve = SmoothCurve(points);
    // Under the curve, the colour of the level at each place, blending from one to the next.
    QGradientStops colours;
    for (const QPointF& point : points) {
        QColor colour = HeatColour(kFloorDb * (point.y() - plot.top()) / plot.height());
        colour.setAlpha(215);
        colours.emplace_back(std::clamp((point.x() - plot.left()) / plot.width(), 0.0, 1.0), colour);
    }
    QLinearGradient shade(plot.topLeft(), plot.topRight());
    shade.setStops(colours);
    QPainterPath fill = curve;
    fill.lineTo(plot.bottomRight());
    fill.lineTo(plot.bottomLeft());
    painter.fillPath(fill, shade);
    painter.setPen(QPen(QColor(244, 248, 255), 1.2));
    painter.drawPath(curve);
}

void AudioScopeWidget::PaintEnvelope(QPainter& painter, const QRectF& area) {
    const double middle = area.center().y();
    const double half = area.height() / 2.0 - 2.0;
    painter.setPen(QPen(QColor(40, 52, 66), 1));
    for (int i = 0; i <= kDivisions; ++i) {
        const double x = area.left() + area.width() * i / kDivisions;
        painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
    }
    // The envelope is mirrored about the middle, as on a station monitor scope.
    const std::vector<ScopeColumn> columns = ScopeColumns(_shown, static_cast<std::size_t>(std::max(1, width())));
    painter.setPen(QPen(QColor(255, 120, 90), 1));
    for (std::size_t x = 0; x < columns.size(); ++x) {
        const double reach = std::max(std::min<double>(columns[x].high, 1.0) * half, 0.5);
        painter.drawLine(QPointF(x + 0.5, middle - reach), QPointF(x + 0.5, middle + reach));
    }
    painter.setPen(QPen(QColor(190, 60, 60), 1, Qt::DashLine));   // full scale
    for (const double sign : {-1.0, 1.0})
        painter.drawLine(QPointF(area.left(), middle - sign * half), QPointF(area.right(), middle - sign * half));

    QString caption = "TX envelope (after processing)";
    if (_shown.empty()) caption += "   transmit to see it";
    else if (_peak > 0.01f)
        caption += QString("   peak %1 dB   peak to average %2 dB").arg(20.0 * std::log10(_peak), 0, 'f', 1).arg(ScopePeakToAverageDb(_shown), 0, 'f', 1);
    else caption += "   silent";
    PaintCaption(painter, area, caption);
}

} // namespace hl2::gui
