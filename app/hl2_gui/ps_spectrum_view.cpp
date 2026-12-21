#include "ps_spectrum_view.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace hl2::gui {

/// The drawing area: grid, held trace, live trace.
class PsSpectrumView::Plot : public QWidget {
public:
    explicit Plot(QWidget* parent) : QWidget(parent) {
        setMinimumHeight(180);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }
    const std::vector<float>* current = nullptr;
    const std::vector<float>* held = nullptr;
    double binHz = 1.0;
    double spanHz = 20000.0;   // shown: -span..+span around the tuned frequency
    double rangeDb = 100.0;    // shown: 0 dB (strongest peak) down to -rangeDb
    QString message;           // shown instead of a trace when set
    struct Mark {              // a short label over a point of the spectrum
        double hz = 0.0;
        double db = 0.0;
        QString text;
        QColor colour;
        int shiftPx = 0;       // moves the label to one side of its peak
    };
    std::vector<Mark> marks;
    bool shadeRemoved = false;   // colour what the held (uncorrected) trace has and the live one no longer does

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(), QColor(10, 12, 16));
        const int textHeight = fontMetrics().height();   // margins and label boxes follow the text size
        const int scaleWidth = fontMetrics().horizontalAdvance("-188") + textHeight + 8;
        const QRectF area(scaleWidth, 8, width() - scaleWidth - 10, height() - textHeight - 16);
        p.setPen(QColor(70, 76, 88));
        p.drawRect(area);
        QFont small = font();
        if (small.pixelSize() > 0) small.setPixelSize(std::max(9, small.pixelSize() - 1));
        else small.setPointSizeF(std::max(7.0, small.pointSizeF() - 1.0));
        p.setFont(small);
        // horizontal grid every 10 dB
        for (double db = 0.0; db >= -rangeDb + 0.1; db -= 10.0) {
            const double y = area.top() + (-db / rangeDb) * area.height();
            p.setPen(QColor(38, 42, 52));
            p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            p.setPen(QColor(150, 156, 168));
            p.drawText(QRectF(0, y - textHeight / 2.0, area.left() - 4, textHeight), Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(db)));
        }
        // vertical grid at a round step
        const double stepHz = spanHz > 60000 ? 20000.0 : spanHz > 25000 ? 10000.0 : spanHz > 12000 ? 5000.0 : spanHz > 6000 ? 2000.0 : 1000.0;
        for (double f = -std::floor(spanHz / stepHz) * stepHz; f <= spanHz + 0.1; f += stepHz) {
            const double x = area.left() + (f + spanHz) / (2.0 * spanHz) * area.width();
            p.setPen(f == 0.0 ? QColor(80, 90, 110) : QColor(38, 42, 52));
            p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            p.setPen(QColor(150, 156, 168));
            p.drawText(QRectF(x - 2 * textHeight, area.bottom() + 2, 4 * textHeight, textHeight + 2), Qt::AlignCenter, QString("%1 k").arg(f / 1000.0, 0, 'f', f == std::round(f / 1000.0) * 1000.0 ? 0 : 1));
        }
        p.setPen(QColor(150, 156, 168));
        p.save();
        p.translate(textHeight / 2.0 + 2, area.center().y());
        p.rotate(-90);
        p.drawText(QRectF(-4 * textHeight, -textHeight / 2.0, 8 * textHeight, textHeight), Qt::AlignCenter, "dB below peak");
        p.restore();
        if (!message.isEmpty()) {
            p.setPen(QColor(190, 196, 208));
            p.drawText(area, Qt::AlignCenter | Qt::TextWordWrap, message);
            return;
        }
        const int pixels = std::max(2, static_cast<int>(area.width()));
        const auto yOf = [&](double level) { return area.top() + std::clamp(-level / rangeDb, 0.0, 1.0) * area.height(); };
        // The strongest level in each pixel column: exactly what was measured, nothing smoothed.
        const auto columns = [&](const std::vector<float>* trace) {
            std::vector<float> out;
            if (!trace || trace->empty()) return out;
            out.reserve(static_cast<size_t>(pixels));
            const size_t n = trace->size();
            const double centre = static_cast<double>(n) / 2.0;
            for (int px = 0; px < pixels; ++px) {
                const double f0 = -spanHz + 2.0 * spanHz * px / pixels, f1 = -spanHz + 2.0 * spanHz * (px + 1) / pixels;
                long k0 = static_cast<long>(std::floor(centre + f0 / binHz)), k1 = static_cast<long>(std::ceil(centre + f1 / binHz));
                k0 = std::clamp<long>(k0, 0, static_cast<long>(n) - 1);
                k1 = std::clamp<long>(k1, k0, static_cast<long>(n) - 1);
                float level = -1000.0f;
                for (long k = k0; k <= k1; ++k) level = std::max(level, (*trace)[static_cast<size_t>(k)]);
                out.push_back(level);
            }
            return out;
        };
        const std::vector<float> now = columns(current), before = columns(held);
        const auto line = [&](const std::vector<float>& values) {
            QPainterPath path;
            for (size_t px = 0; px < values.size(); ++px) {
                const QPointF pt(area.left() + static_cast<double>(px), yOf(values[px]));
                if (px == 0) path.moveTo(pt);
                else path.lineTo(pt);
            }
            return path;
        };
        p.setClipRect(area);
        if (!now.empty()) {
            QPainterPath fill = line(now);
            fill.lineTo(area.left() + static_cast<double>(now.size() - 1), area.bottom());
            fill.lineTo(area.left(), area.bottom());
            fill.closeSubpath();
            p.fillPath(fill, QColor(74, 222, 128, 34));
        }
        if (shadeRemoved && now.size() == before.size()) {
            for (size_t px = 0; px < now.size(); ++px) {
                if (before[px] - now[px] < 6.0f) continue;   // smaller differences are mostly the noise moving
                const double top = yOf(before[px]);
                p.fillRect(QRectF(area.left() + static_cast<double>(px), top, 1.0, yOf(now[px]) - top), QColor(240, 150, 74, 115));
            }
        }
        if (!before.empty()) {
            p.setPen(QPen(QColor(125, 129, 140), 1.2));
            p.drawPath(line(before));
        }
        if (!now.empty()) {
            p.setPen(QPen(QColor(74, 222, 128), 1.6));
            p.drawPath(line(now));
        }
        for (const Mark& mark : marks) {
            if (std::abs(mark.hz) > spanHz) continue;
            const double x = area.left() + (mark.hz + spanHz) / (2.0 * spanHz) * area.width();
            p.setPen(mark.colour);
            const double wide = p.fontMetrics().horizontalAdvance(mark.text) + 6.0;
            const double shift = mark.shiftPx == 0 ? 0.0 : (mark.shiftPx < 0 ? -wide / 2.0 - 6.0 : wide / 2.0 + 6.0);
            p.drawText(QRectF(x - wide / 2.0 + shift, std::max(area.top(), yOf(mark.db) - textHeight - 3), wide, textHeight), Qt::AlignCenter, mark.text);
        }
        p.setClipping(false);
    }
};

PsSpectrumView::PsSpectrumView(QWidget* parent) : QWidget(parent) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    _title = new QLabel(this);
    _title->setWordWrap(true);
    layout->addWidget(_title);
    _plot = new Plot(this);
    layout->addWidget(_plot, 1);
    _readout = new QLabel(this);
    _readout->setWordWrap(true);
    _readout->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(_readout);

    auto* row = new QHBoxLayout();
    layout->addLayout(row);
    QSettings settings;
    row->addWidget(new QLabel("Span:", this));
    _span = new QComboBox(this);
    for (const int k : {5, 10, 20, 40, 96}) _span->addItem(QString("±%1 kHz").arg(k), k * 1000);
    _span->setCurrentIndex(std::clamp(settings.value("puresignal/view/spanIndex", 2).toInt(), 0, _span->count() - 1));
    row->addWidget(_span);
    row->addWidget(new QLabel("Range:", this));
    _range = new QComboBox(this);
    for (const int db : {60, 80, 100, 120}) _range->addItem(QString("%1 dB").arg(db), db);
    _range->setCurrentIndex(std::clamp(settings.value("puresignal/view/rangeIndex", 2).toInt(), 0, _range->count() - 1));
    row->addWidget(_range);
    row->addWidget(new QLabel("Average:", this));
    _averages = new QSpinBox(this);
    _averages->setRange(1, 32);
    _averages->setValue(std::clamp(settings.value("puresignal/view/averages", 8).toInt(), 1, 32));
    row->addWidget(_averages);
    _hold = new QPushButton("Hold trace", this);
    row->addWidget(_hold);
    _clearHold = new QPushButton("Clear hold", this);
    row->addWidget(_clearHold);
    _pause = new QPushButton("Pause correction", this);
    _pause->setCheckable(true);
    row->addWidget(_pause);
    _compare = new QPushButton("Compare on / off", this);
    row->addWidget(_compare);
    row->addStretch(1);

    const auto applyView = [this] {
        _plot->spanHz = _span->currentData().toDouble();
        _plot->rangeDb = _range->currentData().toDouble();
        QSettings s;
        s.setValue("puresignal/view/spanIndex", _span->currentIndex());
        s.setValue("puresignal/view/rangeIndex", _range->currentIndex());
        s.setValue("puresignal/view/averages", _averages->value());
        _plot->update();
    };
    connect(_span, &QComboBox::currentIndexChanged, this, applyView);
    connect(_range, &QComboBox::currentIndexChanged, this, applyView);
    connect(_averages, &QSpinBox::valueChanged, this, applyView);
    connect(_hold, &QPushButton::clicked, this, &PsSpectrumView::HoldCurrent);
    connect(_clearHold, &QPushButton::clicked, this, &PsSpectrumView::ClearHold);
    connect(_pause, &QPushButton::toggled, this, [this](bool on) { emit correctionPauseRequested(on); });
    connect(_compare, &QPushButton::clicked, this, &PsSpectrumView::StartCompare);
    _compareTimer = new QTimer(this);
    _compareTimer->setInterval(250);
    connect(_compareTimer, &QTimer::timeout, this, &PsSpectrumView::CompareTick);
    applyView();
    _title->setText("Feedback spectrum.");

    _timer = new QTimer(this);
    _timer->setInterval(120);
    connect(_timer, &QTimer::timeout, this, &PsSpectrumView::Refresh);
    SetActive(false);
}

void PsSpectrumView::SetActive(bool active) {
    _active = active;
    if (active) {
        _plot->message.clear();
        _timer->start();
    } else {
        _timer->stop();
        if (_compareStep != CompareStep::Idle) EndCompare("Comparison stopped: PureSignal was switched off.");
        _current.clear();
        _plot->current = nullptr;
        _plot->message = "Switch PureSignal on and press 2-tone to see the feedback spectrum here.";
        _readout->setText({});
        _currentReport = {};
        _plot->marks.clear();
        _plot->shadeRemoved = false;
        _title->setText("Feedback spectrum.");
        emit reportsChanged(_currentReport, _heldReport, false);
        _plot->update();
    }
}

void PsSpectrumView::SetCorrectionPaused(bool paused) {
    const QSignalBlocker blocker(_pause);
    _pause->setChecked(paused);
    _pause->setText(paused ? "Resume correction" : "Pause correction");
}

void PsSpectrumView::Refresh() {
    if (!_active || !_source) return;
    if (_source->Compute(_averages->value())) {
        _current = _source->Db();
        _binHz = _source->BinHz();
        _plot->binHz = _binHz;
        _plot->current = &_current;
        _plot->held = _held.empty() ? nullptr : &_held;
        _currentReport = hl2::wdsp::PsSpectrum::Analyze(_current, _binHz);
        _plot->message.clear();
    } else if (_current.empty()) {
        _plot->message = "Waiting for transmit: press 2-tone (or key the radio).";
    }
    UpdateReadout();
    _plot->update();
}

void PsSpectrumView::HoldCurrent() {
    if (_current.empty()) return;
    _held = _current;
    _heldReport = _currentReport;
    _heldUncorrected = _appliedProbe && !_appliedProbe();
    _plot->held = &_held;
    UpdateReadout();
    _plot->update();
}

void PsSpectrumView::ClearHold() {
    _held.clear();
    _heldReport = {};
    _heldUncorrected = false;
    _plot->held = nullptr;
    UpdateReadout();
    _plot->update();
}

bool PsSpectrumView::Comparable() const {
    return _heldUncorrected && !_held.empty() && _currentReport.valid && _heldReport.valid &&
           std::abs(_currentReport.tone1Hz - _heldReport.tone1Hz) < 100.0 && std::abs(_currentReport.tone2Hz - _heldReport.tone2Hz) < 100.0;
}

void PsSpectrumView::UpdateReadout() {
    const bool comparable = Comparable();
    _title->setText(comparable ? "What correction removed.  Green: now.  Grey line: held without correction.  Orange: removed."
                    : _held.empty() ? QString("Feedback spectrum.  Green: now.")
                                    : QString("Feedback spectrum.  Green: now.  Grey line: held."));
    // Labels over the peaks, only where a two-tone signal was found.
    _plot->marks.clear();
    _plot->shadeRemoved = comparable;
    if (_currentReport.valid && !_current.empty()) {
        const double f1 = _currentReport.tone1Hz, f2 = _currentReport.tone2Hz, gap = f2 - f1;
        const double tone = _currentReport.toneLevelDb;
        const QColor white(240, 239, 236), orange(240, 150, 74);
        _plot->marks.push_back({f1, tone - 4.0, "Tone 1", white, -28});
        _plot->marks.push_back({f2, tone - 4.0, "Tone 2", white, 28});
        struct Product { double hz, now, held; const char* name; };
        const Product products[] = {{f1 - gap, _currentReport.imd3LowDbc, _heldReport.imd3LowDbc, "3rd"},
                                    {f2 + gap, _currentReport.imd3HighDbc, _heldReport.imd3HighDbc, "3rd"},
                                    {f1 - 2.0 * gap, _currentReport.imd5LowDbc, _heldReport.imd5LowDbc, "5th"},
                                    {f2 + 2.0 * gap, _currentReport.imd5HighDbc, _heldReport.imd5HighDbc, "5th"}};
        for (const Product& product : products) {
            if (!comparable) {
                _plot->marks.push_back({product.hz, tone + product.now, product.name, white});
                continue;
            }
            const double removed = (_heldReport.toneLevelDb + product.held) - (tone + product.now);
            const double better = product.held - product.now;
            if (better >= 1.0) _plot->marks.push_back({product.hz, std::max(tone + product.now, tone + product.now + removed), QString("%1 dB").arg(better, 0, 'f', 0), orange});
        }
    }
    emit reportsChanged(_currentReport, _heldReport, comparable);

    const auto line = [](const hl2::wdsp::ToneReport& r) {
        return QString("tones %1 and %2 kHz   third-order products %3 / %4 dBc (worst %5)   fifth-order %6 / %7 dBc")
            .arg(r.tone1Hz / 1000.0, 0, 'f', 2).arg(r.tone2Hz / 1000.0, 0, 'f', 2)
            .arg(r.imd3LowDbc, 0, 'f', 1).arg(r.imd3HighDbc, 0, 'f', 1).arg(r.WorstImd3Dbc(), 0, 'f', 1)
            .arg(r.imd5LowDbc, 0, 'f', 1).arg(r.imd5HighDbc, 0, 'f', 1);
    };
    QString text;
    if (_currentReport.valid) text += "Live (green): " + line(_currentReport);
    else if (!_current.empty()) text += "Live (green): no two-tone signal found. Press 2-tone and let it run.";
    if (_heldReport.valid) {
        text += "\nHeld (grey): " + line(_heldReport);
        if (!comparable && !_heldUncorrected)
            text += "\nThe held trace was taken with the correction on, so no improvement is shown against it.";
        if (comparable)
            text += QString("\nImprovement of the worst third-order product against the held trace: %1 dB")
                        .arg(_heldReport.WorstImd3Dbc() - _currentReport.WorstImd3Dbc(), 0, 'f', 1);
    }
    if (!_compareNote.isEmpty()) text = _compareNote + (text.isEmpty() ? QString() : QString("\n") + text);
    _readout->setText(text);
}

} // namespace hl2::gui

namespace hl2::gui {

void PsSpectrumView::StartCompare() {
    if (_compareStep != CompareStep::Idle) { EndCompare("Comparison cancelled."); return; }
    if (!_active || !_currentReport.valid) {
        _compareNote = "Comparison needs PureSignal on and a 2-tone signal running (press 2-tone first, wait for the green trace to show the two tones).";
        UpdateReadout();
        return;
    }
    ClearHold();
    _compareStep = CompareStep::Uncorrected;
    _compareClock.restart();
    _compare->setText("Cancel comparison");
    _compareNote = "Comparison 1/2: correction paused, measuring the uncorrected signal...";
    emit correctionPauseRequested(true);
    _compareTimer->start();
    UpdateReadout();
}

void PsSpectrumView::CompareTick() {
    if (!_active) { EndCompare("Comparison stopped: PureSignal was switched off."); return; }
    const qint64 ms = _compareClock.elapsed();
    if (_compareStep == CompareStep::Uncorrected) {
        // Needs the transmit to carry on: a lost two-tone ends the comparison rather than holding an empty trace.
        if (ms > 15000) { EndCompare("Comparison stopped: no steady two-tone signal. Keep 2-tone running."); emit correctionPauseRequested(false); return; }
        if (ms >= 5000 && _currentReport.valid) {   // 5 s: the reset has taken effect and the average has refilled with uncorrected signal
            HoldCurrent();
            _compareStep = CompareStep::Relearning;
            _compareClock.restart();
            _compareNote = "Comparison 2/2: correction back on, waiting until it has been learned again...";
            emit correctionPauseRequested(false);
        }
        UpdateReadout();
        return;
    }
    if (_compareStep == CompareStep::Relearning) {
        const bool applied = _appliedProbe ? _appliedProbe() : (ms > 15000);
        if ((applied && ms >= 8000) || ms > 40000) {   // at least 8 s so the average holds corrected signal
            const bool done = applied;
            EndCompare(done && _currentReport.valid && _heldReport.valid
                           ? QString("Comparison done: the worst third-order product went from %1 dBc (uncorrected, grey) to %2 dBc (corrected, green): %3 dB better.")
                                 .arg(_heldReport.WorstImd3Dbc(), 0, 'f', 1).arg(_currentReport.WorstImd3Dbc(), 0, 'f', 1)
                                 .arg(_heldReport.WorstImd3Dbc() - _currentReport.WorstImd3Dbc(), 0, 'f', 1)
                           : QString("Comparison ended: the correction was not learned again in 40 seconds, so the green trace may still be uncorrected. Check FB and the calibrations count, then try again."));
        }
    }
}

void PsSpectrumView::EndCompare(const QString& note) {
    _compareTimer->stop();
    _compareStep = CompareStep::Idle;
    _compare->setText("Compare on / off");
    _compareNote = note;
    UpdateReadout();
}

} // namespace hl2::gui
