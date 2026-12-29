#include "hf_weather_window.hpp"
#include "window_options_menu.hpp"
#include "theme.hpp"

#include <cstring>

#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "window_placement.hpp"

namespace hl2::gui {

namespace {
constexpr int kMostLines = 2400;   // twenty minutes: a long chart
constexpr int kShownWidth = 905;   // half size
}

HfWeatherWindow::HfWeatherWindow(QWidget* parent, hl2::hf::Listener& listener, std::function<void(double)> tune)
    : QDialog(parent), _listener(listener), _tune(std::move(tune)), _image(hl2::hf::WeatherFax::kWidth, kMostLines, QImage::Format_Grayscale8) {
    setWindowTitle("Weather Fax and NAVTEX");
    _image.fill(Qt::black);
    auto* layout = new QVBoxLayout(this);
    _tabs = new QTabWidget(this);
    layout->addWidget(_tabs);

    const auto stations = [this](QWidget* page, QHBoxLayout* row, std::initializer_list<std::pair<const char*, double>> list) {
        auto* combo = new QComboBox(page);
        combo->setAccessibleName("Station");   // its name in the right-click menu
        combo->addItem("Choose a station...", 0.0);
        for (const auto& [name, mhz] : list) combo->addItem(name, mhz);
        combo->setToolTip("Tunes RX1, in USB, to hear this station. Reception depends on the time of day and your aerial.");
        connect(combo, &QComboBox::activated, this, [this, combo](int index) {
            const double mhz = combo->itemData(index).toDouble();
            if (mhz > 0.0 && _tune) _tune(mhz);
        });
        row->addWidget(combo);
    };

    // Weather fax: the dial sits 1.9 kHz below the station's published frequency.
    auto* faxPage = new QWidget(_tabs);
    auto* faxLayout = new QVBoxLayout(faxPage);
    auto* faxRow = new QHBoxLayout();
    faxLayout->addLayout(faxRow);
    stations(faxPage, faxRow,
             {{"Northwood (UK) 2618.5 kHz", 2.6166}, {"Northwood (UK) 4610 kHz", 4.6081}, {"Northwood (UK) 8040 kHz", 8.0381},
              {"Northwood (UK) 11086.5 kHz", 11.0846}, {"Hamburg (DWD) 3855 kHz", 3.8531}, {"Hamburg (DWD) 7880 kHz", 7.8781},
              {"Hamburg (DWD) 13882.5 kHz", 13.8806}});
    auto* slant = new QDoubleSpinBox(faxPage);
    slant->setRange(-2000.0, 2000.0);
    slant->setDecimals(0);
    slant->setSingleStep(20.0);
    slant->setSuffix(" ppm");
    slant->setValue(QSettings().value("hfWeather/slantPpm", 0.0).toDouble());
    slant->setToolTip("If the chart leans, change this and the lines still to come straighten.");
    _listener.SetSlantPpm(slant->value());
    connect(slant, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        QSettings().setValue("hfWeather/slantPpm", v);
        _listener.SetSlantPpm(v);
    });
    faxRow->addWidget(new QLabel("Slant", faxPage));
    faxRow->addWidget(slant);
    auto* clear = new QPushButton("New chart", faxPage);
    connect(clear, &QPushButton::clicked, this, [this] {
        _image.fill(Qt::black);
        _lines = 0;
        ShowPicture();
    });
    auto* save = new QPushButton("Save chart...", faxPage);
    connect(save, &QPushButton::clicked, this, [this] {
        if (_lines == 0) return;
        const QString start = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + "/weather-fax-" +
                              QDateTime::currentDateTimeUtc().toString("yyyy-MM-dd-HHmm") + "Z.png";
        const QString path = QFileDialog::getSaveFileName(this, "Save chart", start, "Pictures (*.png)");
        if (!path.isEmpty()) _turned.copy(0, 0, _turned.width(), _lines).save(path, "PNG");   // full size, not the half shown
    });
    clear->setToolTip("Empties the picture, ready for the next chart.");
    save->setToolTip("Saves the chart as a full-size picture.");
    faxRow->addWidget(clear);
    faxRow->addWidget(save);
    faxRow->addStretch(1);
    auto* help = new QLabel("The chart draws a line every half second. Click in it where the chart's left edge should be.", faxPage);
    help->setWordWrap(true);
    faxLayout->addWidget(help);
    _picture = new QLabel(faxPage);
    _picture->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    _picture->installEventFilter(this);
    _scroll = new QScrollArea(faxPage);
    _scroll->setWidget(_picture);
    _scroll->setMinimumSize(kShownWidth + 24, 420);
    faxLayout->addWidget(_scroll, 1);
    _tabs->addTab(faxPage, "Weather fax");

    // NAVTEX: the dial sits 1 kHz below, so that the two tones are heard about 1000 Hz.
    auto* navPage = new QWidget(_tabs);
    auto* navLayout = new QVBoxLayout(navPage);
    auto* navRow = new QHBoxLayout();
    navLayout->addLayout(navRow);
    stations(navPage, navRow, {{"518 kHz (English, international)", 0.517}, {"490 kHz (local language)", 0.489}, {"4209.5 kHz (tropical)", 4.2085}});
    _navtexState = new QLabel(navPage);
    navRow->addWidget(_navtexState, 1);
    auto* clearText = new QPushButton("Clear", navPage);
    clearText->setToolTip("Empties the text.");
    navRow->addWidget(clearText);
    _text = new QPlainTextEdit(navPage);
    _text->setReadOnly(true);
    _text->setToolTip("The NAVTEX messages received so far.");
    _text->setMaximumBlockCount(5000);
    _text->setPlaceholderText("Warnings appear here as they are received. Each station sends every few hours; * marks a letter that was not clear.");
    connect(clearText, &QPushButton::clicked, _text, &QPlainTextEdit::clear);
    navLayout->addWidget(_text, 1);
    _tabs->addTab(navPage, "NAVTEX");

    connect(_tabs, &QTabWidget::currentChanged, this, [this] { Listen(); });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &HfWeatherWindow::Collect);
    timer->start(500);
    // The app's theme, in RX1's accent like the other panels, and the right-click menu.
    EnableWindowOptionsMenu(this, {true, {}, {}, true});
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    RememberPlacement(this, "hfWeatherWindow/geometry");
    ShowPicture();
}

void HfWeatherWindow::Listen() {
    using Mode = hl2::hf::Listener::Mode;
    _listener.SetMode(!isVisible() ? Mode::Off : _tabs->currentIndex() == 0 ? Mode::Fax : Mode::Navtex);
}

void HfWeatherWindow::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    Listen();
}

// Minimising (a "spontaneous" hide) goes on receiving: a chart takes ten minutes or more.
void HfWeatherWindow::hideEvent(QHideEvent* event) {
    QDialog::hideEvent(event);
    if (!event->spontaneous()) _listener.SetMode(hl2::hf::Listener::Mode::Off);
}

bool HfWeatherWindow::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _picture && event->type() == QEvent::MouseButtonPress) {
        const int x = static_cast<int>(static_cast<QMouseEvent*>(event)->position().x());
        _shift = (_shift + x * 2) % hl2::hf::WeatherFax::kWidth;
        ShowPicture();
        return true;
    }
    return QDialog::eventFilter(watched, event);
}

void HfWeatherWindow::Collect() {
    std::vector<std::vector<std::uint8_t>> lines;
    std::string text;
    bool locked = false;
    _listener.Take(lines, text, locked);
    if (_tabs->currentIndex() == 1) _navtexState->setText(locked ? "Receiving a station." : "Listening...");
    if (!text.empty()) {
        _text->moveCursor(QTextCursor::End);
        _text->insertPlainText(QString::fromStdString(text));
        _text->ensureCursorVisible();
    }
    if (lines.empty()) return;
    const bool atBottom = _scroll->verticalScrollBar()->value() >= _scroll->verticalScrollBar()->maximum() - 4;
    for (const auto& line : lines) {
        if (_lines == kMostLines) {   // full: drop the oldest quarter
            const int keep = kMostLines * 3 / 4;
            std::memmove(_image.bits(), _image.scanLine(kMostLines - keep), static_cast<std::size_t>(keep * _image.bytesPerLine()));
            _lines = keep;
        }
        std::memcpy(_image.scanLine(_lines++), line.data(), line.size());
    }
    ShowPicture();
    if (atBottom) _scroll->verticalScrollBar()->setValue(_scroll->verticalScrollBar()->maximum());
}

void HfWeatherWindow::ShowPicture() {
    const int width = hl2::hf::WeatherFax::kWidth;
    const int height = std::max(_lines, 800);
    _turned = QImage(width, height, QImage::Format_Grayscale8);
    _turned.fill(Qt::black);
    for (int y = 0; y < _lines; ++y) {
        const uchar* from = _image.constScanLine(y);
        uchar* to = _turned.scanLine(y);
        std::memcpy(to, from + _shift, static_cast<std::size_t>(width - _shift));
        std::memcpy(to + width - _shift, from, static_cast<std::size_t>(_shift));
    }
    _picture->setPixmap(QPixmap::fromImage(_turned.scaled(kShownWidth, height / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)));
    _picture->resize(kShownWidth, height / 2);
}

} // namespace hl2::gui
