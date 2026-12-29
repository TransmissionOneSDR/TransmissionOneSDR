#include "waterfall_3d_decor.hpp"

#include <algorithm>

#include <QEvent>
#include <QFontMetrics>
#include <QMatrix4x4>
#include <QMouseEvent>
#include <QPainter>
#include <QVector3D>
#include <QVector4D>
#include <QWidget>

#include "scale_drag.hpp"

namespace hl2::gui {

namespace {
constexpr float kTerrainDepth = 2.2f;   // the 3D widgets' depthScale
} // namespace

double Waterfall3DFarEdgeTop(Waterfall3DCamera camera, double aspect) {
    // The same projection as the 3D widgets use (their sideways stretch does not move anything up or down).
    QMatrix4x4 projection;
    projection.perspective(55.0f, aspect > 0.0 ? static_cast<float>(aspect) : 1.0f, 0.1f, 10.0f);
    QMatrix4x4 view;
    const Waterfall3DCameraView cam = Waterfall3DCameraViewFor(camera);
    view.lookAt(QVector3D(cam.eye[0], cam.eye[1], cam.eye[2]), QVector3D(cam.target[0], cam.target[1], cam.target[2]),
                QVector3D(cam.up[0], cam.up[1], cam.up[2]));
    const QVector4D clip = projection * view * QVector4D(0.0f, 0.0f, -kTerrainDepth, 1.0f);
    if (clip.w() <= 0.0f) return 0.0;
    return std::clamp((1.0 - static_cast<double>(clip.y() / clip.w())) / 2.0, 0.0, 1.0);
}

float HologramHorizonY(Waterfall3DCamera camera, double aspect) {
    return static_cast<float>(std::min(1.0 - 2.0 * Waterfall3DFarEdgeTop(camera, aspect), 0.45));
}

class Waterfall3DDecor::Scale : public QWidget {
public:
    explicit Scale(QWidget* parent) : QWidget(parent) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setAutoFillBackground(false);
        setStyleSheet("background: transparent;");
    }

    void Set(const std::optional<HologramScale>& scale) {
        if (scale == _values) return;
        _values = scale;
        setVisible(_values.has_value());
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!_values || _values->maxDb <= _values->minDb) return;
        QPainter painter(this);
        QFont font = painter.font();
        font.setPixelSize(std::clamp(height() / 22, 11, 16));
        painter.setFont(font);
        const QFontMetrics metrics(font);
        for (int step = 0; step <= kHologramScaleSteps; ++step) {
            const float part = static_cast<float>(step) / kHologramScaleSteps;
            const double y = (1.0 - HologramFrontY(part, _values->heightScale)) / 2.0 * height();
            if (y < metrics.height()) continue;   // a tall gain setting takes the upper rails out of the view
            const QString text = QString("%1 dB").arg(qRound(HologramDbAtHeight(part, _values->minDb, _values->maxDb, _values->floorLift)));
            const double wide = metrics.horizontalAdvance(text) + 8.0;
            const double top = y - metrics.height() - 1.0;
            for (const double x : {4.0, width() - wide - 4.0}) {
                const QRectF box(x, top, wide, metrics.height());
                painter.fillRect(box, QColor(0, 0, 0, 170));   // readable over the glow
                painter.setPen(QColor::fromRgb(_values->colour));
                painter.drawText(box, Qt::AlignCenter, text);
            }
        }
    }

private:
    std::optional<HologramScale> _values;
};

Waterfall3DDecor::Waterfall3DDecor(QWidget* view, std::function<void(int, bool)> drag)
    : QObject(view), _view(view), _drag(std::move(drag)) {
    _scale = new Scale(view);
    _scale->setGeometry(view->rect());
    _scale->hide();
    view->installEventFilter(this);
}

QWidget* Waterfall3DDecor::ScaleLayer() const { return _scale; }

void Waterfall3DDecor::SetHologramScale(const std::optional<HologramScale>& scale) { _scale->Set(scale); }

bool Waterfall3DDecor::eventFilter(QObject* watched, QEvent* event) {
    if (watched != _view) return false;
    switch (event->type()) {
    case QEvent::Resize:
        _scale->setGeometry(_view->rect());
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease: {
        auto* mouse = static_cast<QMouseEvent*>(event);
        if (event->type() == QEvent::MouseMove) {
            if (!_pressed || !(mouse->buttons() & Qt::LeftButton)) return false;
            const QPoint moved = mouse->pos() - _press;
            if (!_dragging && StartsScaleDrag(moved.x(), moved.y())) {
                _dragging = true;
                _view->setCursor(Qt::SizeVerCursor);
                if (_drag) _drag(0, true);
            }
            if (_dragging && _drag) _drag(moved.y(), false);
            return true;
        }
        if (mouse->button() != Qt::LeftButton) return false;   // a right-click goes on to the options menu
        _pressed = event->type() == QEvent::MouseButtonPress;
        if (_pressed) _press = mouse->pos();
        else if (_dragging) _view->unsetCursor();
        _dragging = false;
        return true;
    }
    default:
        break;
    }
    return false;
}

} // namespace hl2::gui
