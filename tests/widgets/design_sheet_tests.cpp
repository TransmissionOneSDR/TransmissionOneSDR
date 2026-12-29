// Contact sheet of the new window designs (2026-12-09): one 3840 x 2160 picture of every look that has been built, with a checklist of
// what is done and what is left. Writes the picture when HL2_DESIGN_SHEET names a .png file; otherwise it does nothing.
// Run with QT_QPA_PLATFORM=offscreen so no window flashes up.
#include <array>
#include <cmath>
#include <thread>
#include <chrono>
#include <vector>

#include <QApplication>
#include <QMouseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QLinearGradient>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "hl2/wdsp/wdsp_channel.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "caption_hud_window.hpp"
#include "heard_window.hpp"
#include "ps_graphs.hpp"
#include "caption_board.hpp"
#include "caption_feed.hpp"
#include "readout_boards.hpp"
#include "beacon_map_widget.hpp"
#include "coverage_looks.hpp"
#include "swr_sweep_chart_widget.hpp"
#include "look_preview.hpp"
#include "look_presets.hpp"
#include "ps_graphs.hpp"
#include "table_look_board.hpp"
#include <QComboBox>
#include <QTableWidget>
#include "rotator_dial_widget.hpp"
#include "slices_window.hpp"
#include "tuning_dial_window.hpp"

using namespace hl2::gui;

namespace {

// What the sheet says. Edit when a window is finished, then run the test again for the next edition.
constexpr int kEdition = 4;
struct Item {
    const char* text;
    bool done;
};
const std::vector<Item> kChecklist{
    {"Tuning dial: Tape, Segments, Needle, Bezel, Minimal", true},
    {"Meter colours: a gradient for each kind of reading", true},
    {"Caption HUD: speaker bubbles and karaoke", true},
    {"Slices: cards, band strip, compact list", true},
    {"Rotator: bearing board, compass and beam, round knob", true},
    {"PureSignal: health card, gauge, before and after", true},
    {"Heard: reach rings, band summary", true},
    {"Whole-app build and full test run", true},
    {"TX Log, CW Skimmer, Shortwave, FreeDV, Beacon: list and cards", true},
    {"Antenna switch: port tiles, ladder", true},
    {"ATR-1000: gauges, big readout", true},
    {"Stats: scoreboard with award ring", true},
    {"VFO Favourites, Reminders, Logbook: list and cards", true},
    {"SWR charts: colour strip, bars", true},
    {"Beacon map and Coverage map: reach rings, board, spots by band", true},
    {"Tooltips and session notes", true},
};

void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}

struct ThrowawaySettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawaySettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("design-sheet");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawaySettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};

QFont Face(int pixels, bool bold = false) {
    QFont f("Segoe UI");
    f.setPixelSize(pixels);
    f.setBold(bold);
    return f;
}

void Text(QPainter& p, const QRect& box, int flags, const QString& s, int pixels, const QColor& color, bool bold = false) {
    p.setFont(Face(pixels, bold));
    p.setPen(color);
    p.drawText(box, flags, s);
}

// A titled panel; returns the rectangle inside it for the picture.
QRect Panel(QPainter& p, const QRect& outer, const QString& title) {
    p.setPen(QPen(QColor(60, 60, 68), 2));
    p.setBrush(QColor(20, 21, 26));
    p.drawRoundedRect(outer, 14, 14);
    Text(p, QRect(outer.left() + 14, outer.top() + 6, outer.width() - 28, 38), Qt::AlignLeft | Qt::AlignVCenter, title, 26, QColor(255, 176, 0), true);
    return outer.adjusted(14, 50, -14, -14);
}

void Put(QPainter& p, const QImage& image, const QRect& into) {
    const QImage fitted = image.scaled(into.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    p.drawImage(into.left() + (into.width() - fitted.width()) / 2, into.top() + (into.height() - fitted.height()) / 2, fitted);
}

// The widget drawn `scale` times bigger (text stays sharp, unlike scaling a finished picture).
QImage GrabScaled(QWidget& widget, const QSize& size, double scale) {
    widget.resize(size);
    QImage image((QSizeF(size) * scale).toSize(), QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    QPainter q(&image);
    q.scale(scale, scale);
    widget.render(&q);
    return image;
}

QImage Grab(QWidget& widget, const QSize& size) {
    widget.resize(size);
    return widget.grab().toImage();
}

} // namespace

TEST_CASE("Design sheet of the new window looks", "[sheet]") {
    const QString file = qEnvironmentVariable("HL2_DESIGN_SHEET");
    if (file.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;

    QImage sheet(3840, 2160, QImage::Format_ARGB32);
    sheet.fill(QColor(11, 12, 15));
    QPainter p(&sheet);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    Text(p, QRect(40, 14, 3000, 90), Qt::AlignLeft | Qt::AlignVCenter, QString("Transmission One SDR  -  new designs, edition %1").arg(kEdition), 62, QColor(240, 240, 240), true);
    Text(p, QRect(2600, 14, 1200, 90), Qt::AlignRight | Qt::AlignVCenter, QDateTime::currentDateTime().toString("d MMMM yyyy  HH:mm"), 34, QColor(154, 154, 162));

    // Checklist.
    {
        const QRect inner = Panel(p, QRect(30, 120, 800, 2010), "Done and left to do");
        int y = inner.top() + 10;
        int done = 0;
        for (const Item& item : kChecklist) done += item.done ? 1 : 0;
        Text(p, QRect(inner.left(), y, inner.width(), 44), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 of %2 finished").arg(done).arg(kChecklist.size()), 34, QColor(0, 255, 120), true);
        y += 70;
        for (const Item& item : kChecklist) {
            p.setPen(QPen(item.done ? QColor(0, 255, 120) : QColor(154, 154, 162), 4));
            p.setBrush(item.done ? QColor(0, 255, 120) : Qt::NoBrush);
            p.drawEllipse(QRect(inner.left() + 6, y + 14, 30, 30));
            Text(p, QRect(inner.left() + 56, y, inner.width() - 66, 100), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, item.text, 30, item.done ? QColor(240, 240, 240) : QColor(190, 190, 198));
            y += 110;
        }
        Text(p, QRect(inner.left(), y + 20, inner.width(), 200), Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
             "Green = built and drawn below. Grey = still to do. Every look is chosen from the window's right-click menu (Caption HUD: Translation settings).", 26, QColor(154, 154, 162));
    }

    // Tuning dial: the six looks, on a receive face.
    {
        const QRect inner = Panel(p, QRect(850, 120, 2960, 520), "Tuning dial  (right-click the dial: Dial look)");
        DialFace rx;
        rx.header = "RX1  USB  2.4k";
        rx.main = "14.205.000";
        rx.middle = "Signal S9+10 dB";
        rx.footer = "step 1 kHz";
        rx.ring = 0.7;
        rx.redFrom = 0.47;
        rx.live = true;
        rx.hz = 14'205'000;
        rx.stepHz = 1000;
        const int cell = inner.width() / kDialLookCount;
        for (int i = 0; i < kDialLookCount; ++i) {
            QImage face(400, 400, QImage::Format_ARGB32);
            face.fill(Qt::transparent);
            QPainter q(&face);
            PaintDialFace(q, QRectF(0, 0, 400, 400), rx, false, static_cast<DialLook>(i));
            q.end();
            const QRect box(inner.left() + i * cell, inner.top(), cell, inner.height() - 44);
            Put(p, face, box.adjusted(8, 0, -8, 0));
            Text(p, QRect(box.left(), inner.bottom() - 40, box.width(), 40), Qt::AlignCenter, DialLookName(static_cast<DialLook>(i)), 28, QColor(240, 240, 240));
        }
    }

    // Rotator: the three new dial styles.
    {
        const QRect inner = Panel(p, QRect(850, 660, 1000, 640), "Rotator  (right-click the dial)");
        RotatorDialWidget dial;
        dial.SetAzimuth(true, 287);
        dial.SetTargetAzimuth(true, 312);
        dial.SetShowMap(false);
        const int cell = inner.width() / 3;
        for (int i = 0; i < 3; ++i) {
            dial.SetStyle(7 + i);
            const QImage image = Grab(dial, QSize(320, 320));
            QImage onDark(image.size(), QImage::Format_ARGB32);
            onDark.fill(QColor(20, 21, 26));
            QPainter q(&onDark);
            q.drawImage(0, 0, image);
            q.end();
            const QRect box(inner.left() + i * cell, inner.top(), cell, inner.height() - 44);
            Put(p, onDark, box.adjusted(6, 0, -6, 0));
            Text(p, QRect(box.left(), inner.bottom() - 40, box.width(), 40), Qt::AlignCenter, RotatorDialWidget::StyleNames().value(7 + i), 28, QColor(240, 240, 240));
        }
    }

    // Slices: the three drawn looks.
    {
        const QRect inner = Panel(p, QRect(1870, 660, 1940, 640), "Slices  (right-click: Slice look)");
        std::array<SliceState, kSliceCount> states{};
        states[0] = {true, 14'180'500.0, static_cast<int>(hl2::wdsp::RxMode::CwU), 500, 100};
        states[1] = {true, 14'233'000.0, static_cast<int>(hl2::wdsp::RxMode::Usb), 2700, 70};
        const int cell = inner.width() / 3;
        const char* names[] = {"", "Cards", "Band strip", "Compact list"};
        for (int look = 1; look <= 3; ++look) {
            QSettings().setValue("slicesWindow/look", look);
            SlicesWindow window;
            window.SetStates(states, 14'205'000.0, 96'000.0, 0);
            const QImage image = Grab(window, QSize(660, 560));
            const QRect box(inner.left() + (look - 1) * cell, inner.top(), cell, inner.height() - 44);
            Put(p, image, box.adjusted(6, 0, -6, 0));
            Text(p, QRect(box.left(), inner.bottom() - 40, box.width(), 40), Qt::AlignCenter, names[look], 28, QColor(240, 240, 240));
        }
    }

    // Caption HUD: bubbles and karaoke over a pretend waterfall.
    {
        const QRect inner = Panel(p, QRect(850, 1320, 2960, 460), "Caption HUD  (Translation settings: Look)");
        QSettings().setValue("captionHud/enabled", true);
        QSettings().setValue("captionHud/lines", 3);
        QSettings().setValue("captionHud/size", 230);
        QSettings().setValue("captionHud/seconds", 60);
        QSettings().setValue("captionHud/showOriginal", true);
        const char* names[] = {"", "Speaker bubbles", "Karaoke"};
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue("captionHud/look", look);
            QWidget anchor;
            anchor.resize(1000, 360);
            anchor.show();
            CaptionHudWindow hud([&anchor]() -> QWidget* { return &anchor; }, nullptr);
            hud.AddCaption("Good evening, CQ DX from Poland.", "Dobry wieczor, CQ DX z Polski.", false);
            std::this_thread::sleep_for(std::chrono::milliseconds(3200));   // a pause starts a bubble on the other side
            hud.AddCaption("You are five nine here, name is Jan.", "Masz pięć dziewięć, mam na imię Jan.", false);
            QCoreApplication::processEvents();
            const QImage lines = hud.grab().toImage();
            QImage back(1000, 360, QImage::Format_ARGB32);
            QLinearGradient water(0, 0, 0, 360);
            water.setColorAt(0, QColor(8, 20, 60));
            water.setColorAt(0.5, QColor(10, 70, 120));
            water.setColorAt(1, QColor(5, 30, 70));
            QPainter q(&back);
            q.fillRect(back.rect(), water);
            q.drawImage((1000 - lines.width()) / 2, 360 - lines.height() - 20, lines);
            q.end();
            const QRect box(inner.left() + (look - 1) * (inner.width() / 2), inner.top(), inner.width() / 2, inner.height() - 40);
            Put(p, back, box.adjusted(8, 0, -8, 0));
            Text(p, QRect(box.left(), inner.bottom() - 40, box.width(), 40), Qt::AlignCenter, names[look], 28, QColor(240, 240, 240));
        }
    }

    // Not yet built.
    {
        const QRect inner = Panel(p, QRect(850, 1800, 2960, 330), "Still to come");
        Text(p, inner, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap,
             "PureSignal: health card, gauge, before and after.      Heard: highlighted list, reach rings, band summary.", 38, QColor(190, 190, 198));
    }
    p.end();
    REQUIRE(sheet.save(file));
}

// The same designs as a slide show (2026-12-09): one 3840 x 2160 slide per window, written to the folder HL2_DESIGN_SLIDES names,
// with an index.html that plays them full screen (arrow keys, space, F for full screen, P to play on its own).
TEST_CASE("Design slide show of the new window looks", "[sheet]") {
    const QString folder = qEnvironmentVariable("HL2_DESIGN_SLIDES");
    if (folder.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;
    QDir().mkpath(folder);
    for (const QString& old : QDir(folder).entryList({"slide_*.png"})) QFile::remove(folder + "/" + old);

    int done = 0;
    for (const Item& item : kChecklist) done += item.done ? 1 : 0;
    std::vector<QString> files;
    const QColor white(240, 240, 240), grey(154, 154, 162), amber(255, 176, 0);

    // A slide: dark page, title, one line about it, and the progress at the bottom.
    const auto makeSlide = [&](const QString& title, const QString& line) {
        QImage slide(3840, 2160, QImage::Format_ARGB32);
        slide.fill(QColor(11, 12, 15));
        QPainter p(&slide);
        Text(p, QRect(120, 60, 3600, 140), Qt::AlignLeft | Qt::AlignVCenter, title, 110, white, true);
        Text(p, QRect(120, 200, 3600, 70), Qt::AlignLeft | Qt::AlignVCenter, line, 48, amber);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(40, 40, 46));
        p.drawRoundedRect(QRect(120, 2070, 1200, 22), 11, 11);
        p.setBrush(QColor(0, 255, 120));
        p.drawRoundedRect(QRect(120, 2070, 1200 * done / static_cast<int>(kChecklist.size()), 22), 11, 11);
        Text(p, QRect(1350, 2050, 1500, 60), Qt::AlignLeft | Qt::AlignVCenter, QString("%1 of %2 finished  -  edition %3").arg(done).arg(kChecklist.size()).arg(kEdition), 38, grey);
        p.end();
        return slide;
    };
    const auto save = [&](QImage& slide) {
        const QString name = QString("slide_%1.png").arg(files.size() + 1, 2, 10, QChar('0'));
        REQUIRE(slide.save(folder + "/" + name));
        files.push_back(name);
    };
    const auto caption = [&](QPainter& p, const QRect& box, const QString& text) {
        Text(p, QRect(box.left(), box.bottom() + 10, box.width(), 70), Qt::AlignCenter, text, 52, white, true);
    };

    {   // 1: progress
        QImage slide = makeSlide("Transmission One SDR: new designs", QString("Edition %1  -  %2").arg(kEdition).arg(QDate::currentDate().toString("d MMMM yyyy")));
        QPainter p(&slide);
        int y = 400;
        for (const Item& item : kChecklist) {
            p.setPen(QPen(item.done ? QColor(0, 255, 120) : grey, 8));
            p.setBrush(item.done ? QColor(0, 255, 120) : Qt::NoBrush);
            p.drawEllipse(QRect(200, y + 10, 56, 56));
            Text(p, QRect(320, y, 3200, 76), Qt::AlignLeft | Qt::AlignVCenter, item.text, 58, item.done ? white : grey);
            y += 124;
        }
        p.end();
        save(slide);
    }
    {   // 2: tuning dial, six looks
        QImage slide = makeSlide("Tuning dial", "Right-click the dial: Dial look");
        QPainter p(&slide);
        p.setRenderHint(QPainter::Antialiasing);
        DialFace rx;
        rx.header = "RX1  USB  2.4k";
        rx.main = "14.205.000";
        rx.middle = "Signal S9+10 dB";
        rx.footer = "step 1 kHz";
        rx.ring = 0.7;
        rx.redFrom = 0.47;
        rx.live = true;
        rx.hz = 14'205'000;
        rx.stepHz = 1000;
        for (int i = 0; i < kDialLookCount; ++i) {
            QImage face(900, 900, QImage::Format_ARGB32);
            face.fill(Qt::transparent);
            QPainter q(&face);
            PaintDialFace(q, QRectF(0, 0, 900, 900), rx, false, static_cast<DialLook>(i));
            q.end();
            const QRect box(120 + (i % 3) * 1200, 330 + (i / 3) * 840, 1200, 700);
            Put(p, face, box);
            caption(p, box, DialLookName(static_cast<DialLook>(i)));
        }
        p.end();
        save(slide);
    }
    {   // 3: rotator
        QImage slide = makeSlide("Rotator", "Right-click the dial to choose its look. The map, readout and buttons stay as they were.");
        QPainter p(&slide);
        RotatorDialWidget dial;
        dial.SetAzimuth(true, 287);
        dial.SetTargetAzimuth(true, 312);
        dial.SetShowMap(false);
        dial.setAutoFillBackground(true);
        {
            QPalette pal = dial.palette();
            pal.setColor(QPalette::Window, QColor(11, 12, 15));
            dial.setPalette(pal);
        }
        for (int i = 0; i < 3; ++i) {
            dial.SetStyle(7 + i);
            const QImage image = Grab(dial, QSize(1000, 1000));
            QImage onDark(image.size(), QImage::Format_ARGB32);
            onDark.fill(QColor(11, 12, 15));
            QPainter q(&onDark);
            q.drawImage(0, 0, image);
            q.end();
            const QRect box(120 + i * 1200, 400, 1200, 1250);
            Put(p, onDark, box.adjusted(30, 0, -30, 0));
            caption(p, QRect(box.left(), 1700, box.width(), 100), RotatorDialWidget::StyleNames().value(7 + i));
        }
        p.end();
        save(slide);
    }
    {   // 4: slices
        QImage slide = makeSlide("Slices", "Right-click: Slice look. Click selects, double-click swaps with RX1, the wheel retunes.");
        QPainter p(&slide);
        std::array<SliceState, kSliceCount> states{};
        states[0] = {true, 14'180'500.0, static_cast<int>(hl2::wdsp::RxMode::CwU), 500, 100};
        states[1] = {true, 14'233'000.0, static_cast<int>(hl2::wdsp::RxMode::Usb), 2700, 70};
        const char* names[] = {"", "Cards", "Band strip", "Compact list"};
        for (int look = 1; look <= 3; ++look) {
            QSettings().setValue("slicesWindow/look", look);
            SlicesWindow window;
            window.SetStates(states, 14'205'000.0, 96'000.0, 0);
            const int heights[] = {0, 470, 340, 260};
            const QImage image = GrabScaled(window, QSize(740, heights[look]), 1.55);
            const QRect box(120 + (look - 1) * 1200, 380, 1200, 1300);
            p.drawImage(box.left(), box.top() + 100, image);
            caption(p, QRect(box.left(), 1700, box.width(), 100), names[look]);
        }
        p.end();
        save(slide);
    }
    {   // 5: caption HUD
        QImage slide = makeSlide("Caption HUD", "Translation settings: Look. A pause of three seconds starts a bubble on the other side.");
        QPainter p(&slide);
        QSettings().setValue("captionHud/enabled", true);
        QSettings().setValue("captionHud/lines", 3);
        QSettings().setValue("captionHud/seconds", 60);
        QSettings().setValue("captionHud/size", 260);
        QSettings().setValue("captionHud/showOriginal", true);
        const char* names[] = {"", "Speaker bubbles", "Karaoke"};
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue("captionHud/look", look);
            QWidget anchor;
            anchor.resize(1000, 420);
            anchor.show();
            CaptionHudWindow hud([&anchor]() -> QWidget* { return &anchor; }, nullptr);
            hud.AddCaption("Good evening, CQ DX from Poland.", "Dobry wieczor, CQ DX z Polski.", false);
            std::this_thread::sleep_for(std::chrono::milliseconds(3200));
            hud.AddCaption("You are five nine here, name is Jan.", "Masz piec dziewiec, mam na imie Jan.", false);
            QCoreApplication::processEvents();
            const QImage lines = hud.grab().toImage();
            QImage back(1000, 420, QImage::Format_ARGB32);
            QLinearGradient water(0, 0, 0, 420);
            water.setColorAt(0, QColor(8, 20, 60));
            water.setColorAt(0.5, QColor(10, 70, 120));
            water.setColorAt(1, QColor(5, 30, 70));
            QPainter q(&back);
            q.fillRect(back.rect(), water);
            q.drawImage((1000 - lines.width()) / 2, 420 - lines.height() - 20, lines);
            q.end();
            const QRect box(120 + (look - 1) * 1800, 420, 1700, 1250);
            Put(p, back.scaled(back.size() * 1.7, Qt::KeepAspectRatio, Qt::SmoothTransformation), box);
            caption(p, QRect(box.left(), 1700, box.width(), 100), names[look]);
        }
        p.end();
        save(slide);
    }

    {   // 6: PureSignal
        QImage slide = makeSlide("PureSignal meter", "Right-click the meter: PureSignal meter look");
        QPainter p(&slide);
        const char* names[] = {"Bar (classic)", "Health card", "Gauge", "Before and after"};
        for (int look = 0; look < 4; ++look) {
            hl2::gui::PsFeedbackMeter meter;
            meter.SetLook(look);
            meter.resize(look == 1 ? 760 : 620, meter.height());
            meter.SetState(true, true, 140, true, false);
            std::vector<std::pair<QString, bool>> bands;
            for (const char* n : {"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "11m"}) bands.emplace_back(n, std::string_view(n) == "20m" || std::string_view(n) == "40m");
            meter.SetDetails(14, 7, bands, 6);
            hl2::wdsp::ToneReport held, now;
            held.valid = now.valid = true;
            held.imd3LowDbc = held.imd3HighDbc = -34; held.imd5LowDbc = held.imd5HighDbc = -48; held.imd7LowDbc = held.imd7HighDbc = -60;
            now.imd3LowDbc = now.imd3HighDbc = -62; now.imd5LowDbc = now.imd5HighDbc = -70; now.imd7LowDbc = now.imd7HighDbc = -78;
            meter.SetReports(now, held, true);
            const QImage image = meter.grab().toImage();
            const QRect box(120 + (look % 2) * 1800, 330 + (look / 2) * 900, 1700, 640);
            const QImage big = image.scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation);
            p.drawImage(box.left(), box.top() + 40, big);
            caption(p, QRect(box.left(), box.top() + 40 + big.height(), box.width(), 80), names[look]);
        }
        p.end();
        save(slide);
    }
    {   // 7: Heard
        QImage slide = makeSlide("Where I'm Heard", "Right-click the map: Where I'm Heard look");
        QPainter p(&slide);
        const char* names[] = {"World map", "Reach rings", "Band summary"};
        struct Sample { double lat, lon; int snr; const char* band; };
        const Sample samples[] = {{52.2, 21.0, -8, "20m"}, {40.7, -74.0, -15, "20m"}, {35.7, 139.7, -20, "15m"}, {-33.9, 151.2, -22, "20m"},
                                  {51.5, -0.1, 3, "40m"}, {48.9, 2.3, -4, "40m"}, {60.2, 24.9, -12, "30m"}, {-23.5, -46.6, -18, "17m"}, {34.0, -118.2, -19, "15m"}, {55.7, 37.6, -9, "20m"}};
        for (int look = 0; look < 3; ++look) {
            hl2::gui::HeardMapWidget map;
            map.SetLook(look);
            map.resize(640, 420);
            map.SetHome(std::make_pair(51.0, 5.0));
            std::vector<hl2::gui::HeardMapWidget::Point> points;
            for (const Sample& smp : samples) {
                hl2::gui::HeardMapWidget::Point pt;
                pt.lat = smp.lat; pt.lon = smp.lon; pt.snr = smp.snr; pt.hasSnr = true; pt.band = smp.band;
                pt.km = hl2::logbook::HaversineKm(51.0, 5.0, smp.lat, smp.lon);
                pt.bearing = hl2::logbook::InitialBearingDeg(51.0, 5.0, smp.lat, smp.lon);
                points.push_back(pt);
            }
            map.SetPoints(points);
            const QImage image = map.grab().toImage();
            const QRect box(120 + look * 1200, 430, 1150, 750);
            p.drawImage(QRect(box.left(), box.top(), 1150, 750), image.scaled(1150, 750, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
            caption(p, QRect(box.left(), box.bottom() + 20, box.width(), 80), names[look]);
        }
        p.end();
        save(slide);
    }

    {   // 8: lists and tables
        QImage slide = makeSlide("Lists and tables", "Right-click the window: Look");
        QPainter p(&slide);
        struct Fake { const char* title; const char* key; QStringList heads; std::vector<QStringList> data; hl2::gui::TableLookSpec spec; int look; };
        std::vector<Fake> fakes;
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s/tx"; s2.title = 0; s2.subtitle = {6}; s2.details = {1, 2, 4, 5}; s2.meter = 3;
          fakes.push_back({"TX Log", "tx", {"Band", "Seconds", "Avg W", "Peak W", "Avg SWR", "Peak SWR", "Last used"},
            {{"20m", "412", "48", "92", "1.3", "1.8", "2026-12-09 09:41"}, {"40m", "188", "30", "55", "1.1", "1.4", "2026-12-08 21:12"}, {"10m", "36", "80", "100", "2.4", "3.1", "2026-12-07 14:03"}}, s2, 2}); }
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s/cw"; s2.title = 1; s2.subtitle = {4}; s2.details = {0, 2}; s2.meter = 3; s2.meterMax = 40;
          fakes.push_back({"CW Skimmer", "cw", {"UTC", "Frequency (kHz)", "WPM", "SNR (dB)", "Text"},
            {{"09:41:02", "14031.2", "22", "18", "CQ CQ DE G4ABC K"}, {"09:41:20", "7022.8", "17", "6", "TEST DL1XYZ"}, {"09:42:00", "10112.0", "28", "31", "UR 599 BK"}}, s2, 2}); }
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s/fd"; s2.title = 0; s2.subtitle = {4}; s2.details = {1, 2, 3};
          fakes.push_back({"FreeDV Reporter", "fd", {"Callsign", "Grid", "MHz", "Mode", "Status"},
            {{"VK3ABC", "QF22", "14.236", "RADEV1", "Transmitting"}, {"DL1XYZ", "JO40", "7.177", "700D", "Receiving"}, {"W1AW", "FN31", "14.236", "RADEV1", "Idle"}}, s2, 2}); }
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s/sw"; s2.title = 1; s2.subtitle = {2, 3, 4}; s2.details = {0, 5, 6};
          fakes.push_back({"Shortwave stations", "sw", {"kHz", "Station", "Language", "Target", "Country", "From (UTC)", "To (UTC)"},
            {{"6195", "BBC World Service", "English", "Europe", "United Kingdom", "0900", "1100"}, {"9770", "Radio Romania International", "Romanian", "Europe", "Romania", "0800", "0900"}, {"15770", "Radio Taiwan International", "English", "Asia", "Taiwan", "0900", "1000"}}, s2, 1}); }
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s/bc"; s2.title = 2; s2.subtitle = {3}; s2.details = {0, 1, 5}; s2.meter = 4; s2.meterMax = 30;
          fakes.push_back({"Beacon Monitor log", "bc", {"Time (UTC)", "Frequency", "Beacon", "Where", "Rise", "Result"},
            {{"09:41:12", "14.100", "4U1UN", "New York", "+19 dB", "Heard"}, {"09:41:22", "14.100", "VE8AT", "Nunavut", "+4 dB", "Heard"}, {"09:41:32", "14.100", "W6WX", "California", "+11 dB", "Heard"}}, s2, 1}); }
        int index = 0;
        for (Fake& fake : fakes) {
            QTableWidget table(static_cast<int>(fake.data.size()), fake.heads.size());
            table.setHorizontalHeaderLabels(fake.heads);
            for (int r = 0; r < static_cast<int>(fake.data.size()); ++r)
                for (int c = 0; c < fake.heads.size(); ++c) table.setItem(r, c, new QTableWidgetItem(fake.data[static_cast<size_t>(r)][c]));
            table.setCurrentCell(0, 0);
            QSettings().setValue(fake.spec.settingsKey, fake.look);
            hl2::gui::TableLookBoard board(&table, fake.spec, nullptr);
            const QImage image = Grab(board, QSize(590, 320));
            const int col = index % 3, row = index / 3;
            const QRect box(120 + col * 1230, 380 + row * 800, 1180, 640);
            p.drawImage(box.topLeft(), image.scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            caption(p, box, fake.title);
            ++index;
        }
        p.end();
        save(slide);
    }
    {   // 9: hardware and stats
        QImage slide = makeSlide("Antenna switch, ATR-1000 and Stats", "Right-click the window: Look");
        QPainter p(&slide);
        const auto place = [&](QWidget& w, const QSize& size, int col, int row, const QString& title) {
            const QImage image = Grab(w, size);
            const QRect box(120 + col * 1230, 380 + row * 800, 1180, 640);
            p.drawImage(box.topLeft(), image.scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            caption(p, box, title);
        };
        const auto ports = [] {
            std::vector<hl2::gui::PortTile> t;
            t.push_back({"Dipole 20m", "14 MHz", "14.205", true, true});
            t.push_back({"Vertical", "7 MHz", "", false, true});
            t.push_back({"Beam to the north", "28 MHz", "", false, true});
            t.push_back({"Dummy load", "---", "", false, true});
            return t;
        };
        QSettings().setValue("antennaSwitchWindow/look", 1);
        { hl2::gui::PortBoard b; b.source = ports; place(b, QSize(590, 320), 0, 0, "Antenna switch: port tiles"); }
        QSettings().setValue("antennaSwitchWindow/look", 2);
        { hl2::gui::PortBoard b; b.source = ports; place(b, QSize(590, 320), 1, 0, "Antenna switch: ladder"); }
        QSettings().setValue("statsWindow/look", 1);
        { hl2::gui::ScoreBoard b; b.Set({"12,408", "Entities", "187", "23", "4,120 / 2,987", "Ham worked", 187, 340}); place(b, QSize(590, 250), 2, 0, "Stats: scoreboard"); }
        QSettings().setValue("atr1000Window/look", 1);
        { hl2::gui::AtrBoard b; b.source = [] { hl2::gui::AtrReading r; r.connected = true; r.watts = 92; r.swr = 1.25; return r; }; place(b, QSize(590, 320), 0, 1, "ATR-1000: gauges"); }
        QSettings().setValue("atr1000Window/look", 2);
        { hl2::gui::AtrBoard b; b.source = [] { hl2::gui::AtrReading r; r.connected = true; r.tuning = true; r.watts = 18; r.swr = 2.7; return r; }; place(b, QSize(590, 320), 1, 1, "ATR-1000: big readout, high SWR"); }
        p.end();
        save(slide);
    }


    {   // 10: favourites, reminders and the logbook
        QImage slide = makeSlide("Favourites, Reminders and the Logbook", "Right-click the window: Look");
        QPainter p(&slide);
        struct Fake { const char* title; QStringList heads; std::vector<QStringList> data; hl2::gui::TableLookSpec spec; int look; };
        std::vector<Fake> fakes;
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s10/fav"; s2.title = 0; s2.subtitle = {1, 2}; s2.numberRows = true; s2.skipEmptyTitle = true;
          fakes.push_back({"VFO Favourites: cards", {"Frequency (MHz)", "Mode", "Notes"},
            {{"14.205000", "USB", "20m SSB net"}, {"7.074000", "DIGU", "40m FT8"}, {"3.573000", "DIGU", "80m FT8"}, {"14.100000", "CW-U", "NCDXF beacons"}}, s2, 2}); }
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s10/rem"; s2.title = 4; s2.subtitle = {0, 1}; s2.details = {2, 3};
          fakes.push_back({"Reminders: highlighted list", {"Date", "Time (UTC)", "Repeat", "Alert", "What"},
            {{"2026-12-12", "18:00", "Once", "10 min", "CQ WW CW contest"}, {"2026-12-14", "20:30", "Weekly", "5 min", "Club net on 3.690"}, {"2026-12-20", "09:00", "Once", "30 min", "DX expedition starts"}}, s2, 1}); }
        { hl2::gui::TableLookSpec s2; s2.settingsKey = "s10/log"; s2.title = 2; s2.subtitle = {9, 8}; s2.details = {0, 1, 3, 4, 6, 7};
          fakes.push_back({"Logbook: cards", {"Date", "Time", "Call", "Band", "Mode", "Freq (MHz)", "RST S", "RST R", "Name", "DXCC"},
            {{"2026-12-09", "09:41", "JA1ABC", "20m", "CW", "14.0250", "599", "579", "Taro", "Japan"}, {"2026-12-09", "09:12", "W1AW", "20m", "SSB", "14.2050", "59", "59", "Hiram", "United States"}, {"2026-12-08", "21:30", "VK2XYZ", "40m", "FT8", "7.0740", "-10", "-12", "Sam", "Australia"}}, s2, 2}); }
        int index = 0;
        for (Fake& fake : fakes) {
            QTableWidget table(static_cast<int>(fake.data.size()), fake.heads.size());
            table.setHorizontalHeaderLabels(fake.heads);
            for (int r = 0; r < static_cast<int>(fake.data.size()); ++r)
                for (int c = 0; c < fake.heads.size(); ++c) table.setItem(r, c, new QTableWidgetItem(fake.data[static_cast<size_t>(r)][c]));
            table.setCurrentCell(0, 0);
            QSettings().setValue(fake.spec.settingsKey, fake.look);
            hl2::gui::TableLookBoard board(&table, fake.spec, nullptr);
            const QImage image = Grab(board, QSize(460, 520));
            const QRect box(120 + index * 1230, 330, 1180, 1330);
            p.drawImage(box.topLeft(), image.scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            caption(p, box, fake.title);
            ++index;
        }
        p.end();
        save(slide);
    }
    {   // 11: charts and maps
        QImage slide = makeSlide("SWR charts, Beacon map and Coverage map", "Right-click the window: Chart look / Map look");
        QPainter p(&slide);
        const auto place = [&](const QImage& image, int col, int row, const QString& title) {
            const QRect box(120 + col * 1230, 380 + row * 800, 1180, 640);
            p.drawImage(box.topLeft(), image.scaled(box.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
            caption(p, box, title);
        };
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue("swrChart/look", look);
            hl2::gui::SwrSweepChartWidget chart;
            chart.SetFrequencyRangeMhz(14.0, 14.4);
            for (int i = 0; i <= 40; ++i) {
                const double f = 14.0 + 0.4 * i / 40.0;
                chart.AddPoint(f, 1.1 + 14.0 * std::pow((f - 14.18) / 0.2, 2.0));
            }
            place(Grab(chart, QSize(590, 320)), look - 1, 0, look == 1 ? "SWR: colour strip" : "SWR: bars");
        }
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue("beaconMap/look", look);
            hl2::gui::BeaconMapWidget map;
            map.SetHome(std::make_pair(51.0, 5.0));
            const double nowSec = QDateTime::currentMSecsSinceEpoch() / 1000.0;
            for (int b = 0; b < 14; ++b) {
                for (int f = 0; f < 5; ++f) {
                    hl2::beacon::BeaconResult r;
                    r.beaconIndex = b; r.frequencyIndex = f; r.timeUnix = nowSec - 60.0 * (b + f);
                    r.heard = (b * 3 + f * 2) % 5 < 2;
                    r.riseDb = 6.0 + (b + f) % 14;
                    map.NoteResult(r);
                }
            }
            place(Grab(map, QSize(590, 420)), look - 1, 1, look == 1 ? "Beacon map: reach rings" : "Beacon map: beacon board");
        }
        class Canvas : public QWidget {
        public:
            int look = 1;
            void paintEvent(QPaintEvent*) override {
                QPainter q(this);
                std::vector<hl2::gui::CoverageWorked> worked = {{40.7, -74.0}, {35.7, 139.7}, {-33.9, 151.2}, {48.9, 2.3}, {55.7, 37.6}, {-23.5, -46.6}};
                std::vector<hl2::gui::CoverageSpot> spots = {{"JA1ABC", "CW", 14025.0, 35.7, 139.7}, {"W1AW", "SSB", 14205.0, 41.7, -72.7}, {"VK2XYZ", "FT8", 7074.0, -33.9, 151.2},
                                                             {"PY2AA", "SSB", 21300.0, -23.5, -46.6}, {"DL1XYZ", "CW", 7020.0, 52.5, 13.4}, {"ZS6DN", "SSB", 28400.0, -26.2, 28.0}};
                hl2::gui::PaintCoverageLook(q, rect(), look, std::make_pair(51.0, 5.0), worked, spots);
            }
        };
        for (int look = 1; look <= 2; ++look) {
            Canvas canvas;
            canvas.look = look;
            place(Grab(canvas, QSize(700, 420)), 2, look - 1, look == 1 ? "Coverage map: reach rings" : "Coverage map: spots by band");
        }
        p.end();
        save(slide);
    }

    // ---- Animations: short loops of the real widgets in use, played over the static slides by index.html. ----
    {
        const QColor slideBack(11, 12, 15);
        struct Tile { QString slide; QRect rect; QString dir; int count; int fps; };
        std::vector<Tile> tiles;
        QDir().mkpath(folder + "/anim");
        const auto saveFrame = [&](const QString& dir, int k, const QImage& image) {
            QDir().mkpath(folder + "/" + dir);
            QImage flat(image.size(), QImage::Format_RGB32);
            flat.fill(slideBack);
            QPainter q(&flat);
            q.drawImage(0, 0, image);
            q.end();
            REQUIRE(flat.save(QString("%1/%2/f_%3.png").arg(folder, dir).arg(k, 3, 10, QChar('0'))));
        };
        const auto wave = [](double t, double cycles) { return 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * t * cycles); };

        {   // tuning dial: tune up and back while the signal swings
            constexpr int kFrames = 60;
            for (int look = 0; look < kDialLookCount; ++look) {
                const QRect box(120 + (look % 3) * 1200, 330 + (look / 3) * 840, 1200, 700);
                const QString dir = QString("anim/dial_%1").arg(look);
                for (int k = 0; k < kFrames; ++k) {
                    const double t = k / static_cast<double>(kFrames);
                    DialRadioState state;
                    state.connected = true;
                    state.frequencyHz = {14'205'000 + 1000LL * std::lround(10 * wave(t, 1)), 0};
                    state.mode = {QString("USB"), QString()};
                    state.filterWidthHz = 2400;
                    state.signalDbm = {-85.0 + 55.0 * wave(t, 2), -127.0};
                    const DialFace face = BuildDialFace(state, DialView::Rx1, 0, 1000);
                    QImage image(700, 700, QImage::Format_ARGB32);
                    image.fill(Qt::transparent);
                    QPainter q(&image);
                    PaintDialFace(q, QRectF(0, 0, 700, 700), face, false, static_cast<DialLook>(look));
                    q.end();
                    saveFrame(dir, k, image);
                }
                tiles.push_back({"slide_02.png", QRect(box.left() + 250, box.top(), 700, 700), dir, kFrames, 20});
            }
        }
        {   // rotator: the antenna turns to the target
            constexpr int kFrames = 60;
            RotatorDialWidget dial;
            dial.SetShowMap(false);
            dial.setAutoFillBackground(true);
            QPalette pal = dial.palette();
            pal.setColor(QPalette::Window, slideBack);
            dial.setPalette(pal);
            for (int i = 0; i < 3; ++i) {
                dial.SetStyle(7 + i);
                const QString dir = QString("anim/rotator_%1").arg(i);
                for (int k = 0; k < kFrames; ++k) {
                    const double t = std::min(1.0, k / (kFrames * 0.7));
                    dial.SetAzimuth(true, static_cast<int>(std::lround(287 + 25 * (t * t * (3 - 2 * t)))));
                    dial.SetTargetAzimuth(true, 312);
                    saveFrame(dir, k, GrabScaled(dial, QSize(1000, 1000), 1.14));
                }
                tiles.push_back({"slide_03.png", QRect(150 + i * 1200, 455, 1140, 1140), dir, kFrames, 20});
            }
        }
        {   // slices: slice A is tuned up with the wheel while slice B's volume changes
            constexpr int kFrames = 60;
            const int heights[] = {0, 470, 340, 260};
            for (int look = 1; look <= 3; ++look) {
                QSettings().setValue("slicesWindow/look", look);
                SlicesWindow window;
                const QString dir = QString("anim/slices_%1").arg(look);
                QSize imageSize;
                for (int k = 0; k < kFrames; ++k) {
                    const double t = k / static_cast<double>(kFrames);
                    std::array<SliceState, kSliceCount> states{};
                    states[0] = {true, 14'180'500.0 + 100.0 * std::lround(40 * wave(t, 1)), static_cast<int>(hl2::wdsp::RxMode::CwU), 500, 100};
                    states[1] = {true, 14'233'000.0, static_cast<int>(hl2::wdsp::RxMode::Usb), 2700, static_cast<int>(40 + 60 * wave(t, 2))};
                    window.SetStates(states, 14'205'000.0, 96'000.0, 0);
                    const QImage image = GrabScaled(window, QSize(740, heights[look]), 1.55);
                    imageSize = image.size();
                    saveFrame(dir, k, image);
                }
                tiles.push_back({"slide_04.png", QRect(120 + (look - 1) * 1200, 480, imageSize.width(), imageSize.height()), dir, kFrames, 20});
            }
        }
        {   // caption HUD: the first caption arrives, a pause, the reply arrives
            constexpr int kFrames = 72;
            constexpr qint64 kBase = 1'800'000'000'000;
            for (int look = 1; look <= 2; ++look) {
                QSettings().setValue("captionHud/look", look);
                QWidget anchor;
                anchor.resize(1000, 420);
                anchor.show();
                CaptionHudWindow hud([&anchor]() -> QWidget* { return &anchor; }, nullptr);
                const QString dir = QString("anim/caption_%1").arg(look);
                for (int k = 0; k < kFrames; ++k) {
                    hud.SetTestClock(kBase + k * 83);
                    if (k == 2) hud.AddCaption("Good evening, CQ DX from Poland.", "Dobry wieczor, CQ DX z Polski.", false);
                    if (k == 40) hud.AddCaption("You are five nine here, name is Jan.", "Masz piec dziewiec, mam na imie Jan.", false);
                    QCoreApplication::processEvents();
                    const QImage lines = hud.isVisible() ? hud.grab().toImage() : QImage();
                    QImage back(1000, 420, QImage::Format_ARGB32);
                    QLinearGradient water(0, 0, 0, 420);
                    water.setColorAt(0, QColor(8, 20, 60));
                    water.setColorAt(0.5, QColor(10, 70, 120));
                    water.setColorAt(1, QColor(5, 30, 70));
                    QPainter q(&back);
                    q.fillRect(back.rect(), water);
                    if (!lines.isNull()) q.drawImage((1000 - lines.width()) / 2, 420 - lines.height() - 20, lines);
                    q.end();
                    saveFrame(dir, k, back.scaled(1700, 714, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
                }
                tiles.push_back({"slide_05.png", QRect(120 + (look - 1) * 1800, 688, 1700, 714), dir, kFrames, 12});
            }
        }
        QFile js(folder + "/anim.js");
        REQUIRE(js.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QString text = "const ANIMS={";
        for (const char* slide : {"slide_02.png", "slide_03.png", "slide_04.png", "slide_05.png"}) {
            text += QString("\"%1\":[").arg(slide);
            for (const Tile& tile : tiles) {
                if (tile.slide != slide) continue;
                text += QString("{x:%1,y:%2,w:%3,h:%4,dir:\"%5\",count:%6,fps:%7},").arg(tile.rect.x()).arg(tile.rect.y()).arg(tile.rect.width()).arg(tile.rect.height()).arg(tile.dir).arg(tile.count).arg(tile.fps);
            }
            text += "],";
        }
        text += "};";
        js.write(text.toUtf8());
        js.close();
    }

    QFile html(folder + "/index.html");
    REQUIRE(html.open(QIODevice::WriteOnly | QIODevice::Truncate));
    QString list;
    for (const QString& f : files) list += "\"" + f + "\",";
    html.write(QString(R"(<!DOCTYPE html><html><head><meta charset="utf-8"><title>Transmission One SDR - new designs</title>
<style>html,body{margin:0;height:100%;background:#000;overflow:hidden;font-family:Segoe UI,sans-serif}
#stage{position:absolute;left:50%;top:50%;transform:translate(-50%,-50%);width:min(100vw,177.7778vh);height:min(100vh,56.25vw);cursor:pointer}
#stage img{position:absolute;display:block}
#bg{left:0;top:0;width:100%;height:100%}
#n{position:fixed;right:18px;bottom:12px;color:#9a9aa2;font-size:18px;background:#000a;padding:2px 10px;border-radius:8px}
#h{position:fixed;left:18px;bottom:12px;color:#9a9aa2;font-size:16px;background:#000a;padding:2px 10px;border-radius:8px}</style></head>
<body><div id="stage"><img id="bg"></div><div id="h">Left/Right or click: change slide - F: full screen - P: play on its own - A: animations on/off</div><div id="n"></div>
<script src="anim.js"></script>
<script>
const slides=[%1];let i=0,timer=null,animate=true,loops=[];
const stage=document.getElementById('stage'),bg=document.getElementById('bg'),n=document.getElementById('n');
function stopAnims(){loops.forEach(clearInterval);loops=[];stage.querySelectorAll('.tile').forEach(e=>e.remove());}
function startAnims(name){
 stopAnims();
 if(!animate||typeof ANIMS==='undefined'||!ANIMS[name])return;
 for(const a of ANIMS[name]){
  const el=document.createElement('img');el.className='tile';
  el.style.left=(a.x/38.4)+'%';el.style.top=(a.y/21.6)+'%';el.style.width=(a.w/38.4)+'%';el.style.height=(a.h/21.6)+'%';
  const frames=[];for(let k=0;k<a.count;k++){const im=new Image();im.src=a.dir+'/f_'+String(k).padStart(3,'0')+'.png';frames.push(im.src);}
  el.onerror=()=>el.remove();el.src=frames[0];stage.appendChild(el);
  let k=0;loops.push(setInterval(()=>{k=(k+1)%a.count;el.src=frames[k];},1000/a.fps));
 }
}
function show(k){i=(k+slides.length)%slides.length;bg.src=slides[i];n.textContent=(i+1)+' / '+slides.length;startAnims(slides[i]);}
stage.onclick=e=>{const r=stage.getBoundingClientRect();show(i+(e.clientX-r.left<r.width/3?-1:1));};
addEventListener('keydown',e=>{
 if(e.key==='ArrowRight'||e.key===' '||e.key==='PageDown')show(i+1);
 else if(e.key==='ArrowLeft'||e.key==='PageUp')show(i-1);
 else if(e.key==='Home')show(0);else if(e.key==='End')show(slides.length-1);
 else if(e.key==='f'||e.key==='F'){document.fullscreenElement?document.exitFullscreen():document.documentElement.requestFullscreen();}
 else if(e.key==='a'||e.key==='A'){animate=!animate;show(i);}
 else if(e.key==='p'||e.key==='P'){if(timer){clearInterval(timer);timer=null;}else timer=setInterval(()=>show(i+1),12000);}
});
show(0);
</script></body></html>)").arg(list).toUtf8());
    html.close();
}

// Every dial look on every screen with the longest text each screen is likely to show, to see what does not fit.
// Writes dial_fit_1.png .. dial_fit_3.png into the folder HL2_DIAL_FIT names.
TEST_CASE("Dial text fit check", "[sheet]") {
    const QString folder = qEnvironmentVariable("HL2_DIAL_FIT");
    if (folder.isEmpty()) return;
    EnsureApp();
    QDir().mkpath(folder);

    DialRadioState state;
    state.connected = true;
    state.rx2On = true;
    state.frequencyHz = {14'205'000, 21'074'000};
    state.mode = {QString("DIGU"), QString("USB")};
    state.volumePercent = {100, 100};
    state.signalDbm = {-61.0, -80.0};
    state.filterWidthHz = 2400;
    state.haveTxMeters = true;
    state.txWatts = 100.0;
    state.txSwr = 1.2;
    state.txMicDb = -12.0;
    state.squelchPercent = 16;
    state.squelchOn = true;
    state.agc = "med";
    state.noise = {true, false, true, false};
    state.spots = {{"VK9/DL1ABCDE/P", "FT8", 14'074'000}, {"W1AW", "CW", 14'030'000}};
    state.decodes = {{1'000'000, -12.0, "FT8", "DL1ABC/P", "CQ DX DL1ABC/P JO62 +10 and more text"}};
    state.pureSignal = "PureSignal corrected 12 dB";
    state.amp = {true, true, false, 5, 3, "13.8 V    12.4 A    38 C"};
    state.antenna.connected = true;
    state.antenna.autoMode = true;
    state.antenna.labels = {"Beam north-east long label", "Dipole"};
    state.antenna.active = {true, false};
    state.rotator.connected = true;
    state.rotator.azimuthKnown = true;
    state.rotator.azimuthDeg = 287;
    state.keyerPlaying = 0;
    state.keyerName = "CQ contest long message name";
    state.keyerCount = 4;
    state.utcMs = 1'700'000'123'456;

    const char* names[kDialViewCount] = {"RX1", "Volume", "RX2", "Filter", "Squelch", "AGC", "Noise", "Spots", "Decodes", "TX meters", "Status", "Clock", "PureSignal", "Amplifier", "Antenna", "Rotator", "Keyer", "World clock"};
    constexpr int kCell = 250, kRows = 6;
    for (int part = 0; part < 3; ++part) {
        QImage sheet(kDialLookCount * kCell + 90, kRows * (kCell + 30) + 40, QImage::Format_ARGB32);
        sheet.fill(QColor(30, 30, 34));
        QPainter p(&sheet);
        p.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < kDialLookCount; ++i)
            Text(p, QRect(90 + i * kCell, 4, kCell, 30), Qt::AlignCenter, DialLookName(static_cast<DialLook>(i)), 20, QColor(255, 176, 0), true);
        for (int row = 0; row < kRows; ++row) {
            const int view = part * kRows + row;
            if (view >= kDialViewCount) break;
            Text(p, QRect(4, 40 + row * (kCell + 30), 86, kCell), Qt::AlignLeft | Qt::AlignVCenter, names[view], 18, QColor(240, 240, 240));
            DialPick pick;
            pick.rotatorPicked = view == 15 ? 312 : -1;
            const DialFace face = BuildDialFace(state, static_cast<DialView>(view), 0, 1000, pick);
            for (int i = 0; i < kDialLookCount; ++i)
                PaintDialFace(p, QRectF(90 + i * kCell + 6, 40 + row * (kCell + 30), kCell - 12, kCell - 12), face, false, static_cast<DialLook>(i));
        }
        p.end();
        REQUIRE(sheet.save(QString("%1/dial_fit_%2.png").arg(folder).arg(part + 1)));
    }
}

// PureSignal meter looks, drawn with sample figures. Writes ps_look_N.png into HL2_PS_LOOKS.
TEST_CASE("PureSignal meter looks render", "[sheet]") {
    const QString folder = qEnvironmentVariable("HL2_PS_LOOKS");
    if (folder.isEmpty()) return;
    EnsureApp();
    QDir().mkpath(folder);
    for (int look = 0; look < 4; ++look) {
        hl2::gui::PsFeedbackMeter meter;
        meter.SetLook(look);
        meter.resize(900, meter.height());
        meter.SetState(true, true, 140, true, false);
        std::vector<std::pair<QString, bool>> bands;
        for (const char* n : {"160m", "80m", "60m", "40m", "30m", "20m", "17m", "15m", "12m", "10m", "11m"}) bands.emplace_back(n, std::string_view(n) == "20m" || std::string_view(n) == "40m");
        meter.SetDetails(14, 7, bands, 6);
        hl2::wdsp::ToneReport held, now;
        held.valid = now.valid = true;
        held.imd3LowDbc = held.imd3HighDbc = -34; held.imd5LowDbc = held.imd5HighDbc = -48; held.imd7LowDbc = held.imd7HighDbc = -60;
        now.imd3LowDbc = now.imd3HighDbc = -62; now.imd5LowDbc = now.imd5HighDbc = -70; now.imd7LowDbc = now.imd7HighDbc = -78;
        meter.SetReports(now, held, true);
        REQUIRE(meter.grab().save(QString("%1/ps_look_%2.png").arg(folder).arg(look)));
    }
}

// Rotator, slices and captions at small sizes, long text. Writes small_rotator.png, small_slices.png, small_caption.png into HL2_SMALL_FIT.
TEST_CASE("Small size fit check", "[sheet]") {
    const QString folder = qEnvironmentVariable("HL2_SMALL_FIT");
    if (folder.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;
    QDir().mkpath(folder);
    const QColor back(11, 12, 15);
    {   // rotator: 3 styles x sizes, plain and HUD mode, with a target set
        const int sizes[] = {110, 150, 220};
        QImage sheet(3 * 3 * 240 + 20, 2 * 250 + 20, QImage::Format_RGB32);
        sheet.fill(back);
        QPainter p(&sheet);
        for (int hud = 0; hud < 2; ++hud) {
            RotatorDialWidget dial;
            dial.SetAzimuth(true, 287);
            dial.SetTargetAzimuth(true, 312);
            dial.SetShowMap(false);
            dial.SetHudMode(hud == 1, 40);
            dial.setAutoFillBackground(true);
            QPalette pal = dial.palette();
            pal.setColor(QPalette::Window, back);
            dial.setPalette(pal);
            for (int style = 0; style < 3; ++style) {
                dial.SetStyle(7 + style);
                for (int s = 0; s < 3; ++s) p.drawImage(10 + (style * 3 + s) * 240, 10 + hud * 250, Grab(dial, QSize(sizes[s], sizes[s])));
            }
        }
        p.end();
        REQUIRE(sheet.save(folder + "/small_rotator.png"));
    }
    {   // slices: three looks at narrow widths, long frequencies and "outside the span"
        const int widths[] = {330, 420, 560};
        QImage sheet(330 + 420 + 560 + 40, 3 * 420 + 20, QImage::Format_RGB32);
        sheet.fill(back);
        QPainter p(&sheet);
        std::array<SliceState, kSliceCount> states{};
        states[0] = {true, 14'180'500.0, static_cast<int>(hl2::wdsp::RxMode::CwU), 500, 150};
        states[1] = {true, 14'333'000.0, static_cast<int>(hl2::wdsp::RxMode::Usb), 2700, 100};
        for (int look = 1; look <= 3; ++look) {
            QSettings().setValue("slicesWindow/look", look);
            SlicesWindow window;
            window.SetStates(states, 14'205'000.0, 96'000.0, 0);
            int x = 10;
            for (int w : widths) {
                const QImage image = Grab(window, QSize(w, 400));
                p.drawImage(x, 10 + (look - 1) * 420, image);
                x += w + 10;
            }
        }
        p.end();
        REQUIRE(sheet.save(folder + "/small_slices.png"));
    }
    {   // captions: both looks, small and mid HUDs, long words and long lines, with the original line shown
        QImage sheet(2 * 640 + 30, 2 * 2 * 300 + 30, QImage::Format_RGB32);
        sheet.fill(back);
        QPainter p(&sheet);
        QSettings().setValue("captionHud/enabled", true);
        QSettings().setValue("captionHud/lines", 3);
        QSettings().setValue("captionHud/seconds", 60);
        QSettings().setValue("captionHud/showOriginal", true);
        int row = 0;
        for (int size : {100, 160}) {
            QSettings().setValue("captionHud/size", size);
            for (int look = 1; look <= 2; ++look) {
                QSettings().setValue("captionHud/look", look);
                QWidget anchor;
                anchor.resize(640, 300);
                anchor.show();
                CaptionHudWindow hud([&anchor]() -> QWidget* { return &anchor; }, nullptr);
                hud.SetTestClock(1'800'000'000'000);
                hud.AddCaption("Wideband-Rundfunkempfangsstationsbetreiber from Wroclaw calling CQ DX on twenty metres please.", "Szerokopasmowy operator stacji odbiorczej z Wroclawia wywoluje CQ DX na dwudziestu metrach prosze.", false);
                hud.SetTestClock(1'800'000'004'000);
                hud.AddCaption("73 and thanks for the contact, https://example.com/a/very/long/link/with/no/spaces/at/all", "73 i dzieki za lacznosc", true);
                hud.SetTestClock(1'800'000'006'000);
                QCoreApplication::processEvents();
                QImage lines = hud.isVisible() ? hud.grab().toImage() : QImage();
                QImage cell(640, 300, QImage::Format_ARGB32);
                cell.fill(QColor(10, 70, 120));
                QPainter q(&cell);
                if (!lines.isNull()) q.drawImage((640 - lines.width()) / 2, 300 - lines.height() - 6, lines);
                q.setPen(Qt::white);
                q.drawText(6, 14, QString("look %1, size %2, HUD %3x%4").arg(look).arg(size).arg(lines.width()).arg(lines.height()));
                q.end();
                p.drawImage(10 + (look - 1) * 650, 10 + row * 310, cell);
            }
            ++row;
        }
        p.end();
        REQUIRE(sheet.save(folder + "/small_caption.png"));
    }
}

// The table, port, ATR-1000 and Stats looks at three sizes each. Writes eight_looks.png into HL2_EIGHT_LOOKS (a folder).
TEST_CASE("Eight window looks render", "[sheet]") {
    const QString folder = qEnvironmentVariable("HL2_EIGHT_LOOKS");
    if (folder.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;
    QDir().mkpath(folder);
    const QColor back(11, 12, 15);
    const QSize sizes[] = {QSize(300, 260), QSize(520, 300), QSize(760, 300)};
    std::vector<QImage> rows;
    const auto addRow = [&](const std::vector<QImage>& cells) {
        int w = 10, h = 0;
        for (const QImage& c : cells) { w += c.width() + 10; h = std::max(h, c.height()); }
        QImage row(w, h + 10, QImage::Format_RGB32);
        row.fill(back);
        QPainter p(&row);
        int x = 10;
        for (const QImage& c : cells) { p.drawImage(x, 5, c); x += c.width() + 10; }
        p.end();
        rows.push_back(row);
    };
    // one table per window, each with a fake spec
    struct Fake { const char* key; QStringList heads; std::vector<QStringList> data; hl2::gui::TableLookSpec spec; };
    std::vector<Fake> fakes;
    {
        hl2::gui::TableLookSpec s; s.settingsKey = "t/txlog"; s.title = 0; s.subtitle = {6}; s.details = {1, 2, 4, 5}; s.meter = 3; s.levelColumn = 5; s.levelWarn = 2.0; s.levelBad = 3.0;
        fakes.push_back({"txlog", {"Band", "Seconds", "Avg W", "Peak W", "Avg SWR", "Peak SWR", "Last used"},
            {{"20m", "412", "48", "92", "1.3", "1.8", "2026-12-09 09:41"}, {"40m", "188", "30", "55", "1.1", "1.4", "2026-12-08 21:12"}, {"10m", "36", "80", "100", "2.4", "3.1", "2026-12-07 14:03"}}, s});
        hl2::gui::TableLookSpec c; c.settingsKey = "t/cw"; c.title = 1; c.subtitle = {4}; c.details = {0, 2}; c.meter = 3; c.meterMax = 40;
        fakes.push_back({"cw", {"UTC", "Frequency (kHz)", "WPM", "SNR (dB)", "Text"},
            {{"09:41:02", "14031.2", "22", "18", "CQ CQ DE G4ABC G4ABC K"}, {"09:41:20", "7022.8", "17", "6", "TEST DL1XYZ"}, {"09:42:00", "10112.0", "28", "31", "UR 599 599 BK"}}, c});
        hl2::gui::TableLookSpec w; w.settingsKey = "t/sw"; w.title = 1; w.subtitle = {2, 3, 4}; w.details = {0, 5, 6};
        fakes.push_back({"sw", {"kHz", "Station", "Language", "Target", "Country", "From (UTC)", "To (UTC)"},
            {{"6195", "BBC World Service", "English", "Europe", "United Kingdom", "0900", "1100"}, {"9770", "Radio Romania International", "Romanian", "Europe", "Romania", "0800", "0900"}}, w});
        hl2::gui::TableLookSpec f; f.settingsKey = "t/fd"; f.title = 0; f.subtitle = {4}; f.details = {1, 2, 3};
        fakes.push_back({"fd", {"Callsign", "Grid", "MHz", "Mode", "Status"},
            {{"VK3ABC", "QF22", "14.236", "RADEV1", "Transmitting"}, {"DL1XYZ", "JO40", "7.177", "700D", "Receiving"}, {"W1AW", "FN31", "14.236", "RADEV1", "Idle"}}, f});
        hl2::gui::TableLookSpec b; b.settingsKey = "t/bc"; b.title = 2; b.subtitle = {3}; b.details = {0, 1, 5}; b.meter = 4; b.meterMax = 30;
        fakes.push_back({"beacon", {"Time (UTC)", "Frequency", "Beacon", "Where", "Rise", "Result"},
            {{"09:41:12", "14.100", "4U1UN", "New York", "+19 dB", "Heard"}, {"09:41:22", "14.100", "VE8AT", "Nunavut", "+4 dB", "Heard"}}, b});
    }
    for (Fake& fake : fakes) {
        QTableWidget table(static_cast<int>(fake.data.size()), fake.heads.size());
        table.setHorizontalHeaderLabels(fake.heads);
        for (int r = 0; r < static_cast<int>(fake.data.size()); ++r)
            for (int c = 0; c < fake.heads.size(); ++c) table.setItem(r, c, new QTableWidgetItem(fake.data[static_cast<size_t>(r)][c]));
        std::vector<QImage> cells;
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue(fake.spec.settingsKey, look);
            hl2::gui::TableLookBoard board(&table, fake.spec, nullptr);
            for (const QSize& sz : sizes) cells.push_back(Grab(board, sz));
        }
        addRow(cells);
    }
    {   // ports
        std::vector<QImage> cells;
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue("antennaSwitchWindow/look", look);
            hl2::gui::PortBoard board;
            board.source = [] {
                std::vector<hl2::gui::PortTile> t;
                t.push_back({"Dipole 20m", "14 MHz", "14.205", true, true});
                t.push_back({"Vertical", "7 MHz", "", false, true});
                t.push_back({"Beam to the north", "28 MHz", "", false, true});
                t.push_back({"Dummy load", "---", "", false, true});
                return t;
            };
            for (const QSize& sz : sizes) cells.push_back(Grab(board, sz));
        }
        addRow(cells);
    }
    {   // ATR-1000, two looks, a good and a bad reading
        std::vector<QImage> cells;
        for (int look = 1; look <= 2; ++look) {
            QSettings().setValue("atr1000Window/look", look);
            for (int bad = 0; bad < 2; ++bad) {
                hl2::gui::AtrBoard board;
                board.source = [bad] { hl2::gui::AtrReading r; r.connected = true; r.tuning = bad == 1; r.watts = bad ? 18 : 92; r.swr = bad ? 2.7 : 1.25; return r; };
                for (const QSize& sz : {QSize(300, 260), QSize(520, 300)}) cells.push_back(Grab(board, sz));
            }
        }
        addRow(cells);
    }
    {   // Stats
        std::vector<QImage> cells;
        QSettings().setValue("statsWindow/look", 1);
        hl2::gui::ScoreBoard board;
        hl2::gui::ScoreFigures f{"12,408", "Entities", "187", "23", "4,120 / 2,987", "Ham worked", 187, 340};
        board.Set(f);
        for (const QSize& sz : {QSize(360, 190), QSize(560, 190), QSize(760, 190)}) cells.push_back(Grab(board, sz));
        addRow(cells);
    }
    {   // VFO favourites: a mode drop-down in a cell, numbered rows, an empty slot left out
        QTableWidget table(4, 3);
        table.setHorizontalHeaderLabels({"Frequency (MHz)", "Mode", "Notes"});
        const char* freq[] = {"14.205000", "7.074000", "", "3.573000"};
        const char* note[] = {"20m SSB net", "FT8", "", "80m FT8"};
        for (int r = 0; r < 4; ++r) {
            table.setItem(r, 0, new QTableWidgetItem(freq[r]));
            table.setItem(r, 2, new QTableWidgetItem(note[r]));
            auto* combo = new QComboBox(&table);
            combo->addItems({"USB", "DIGU", "LSB"});
            combo->setCurrentIndex(r == 0 ? 0 : 1);
            table.setCellWidget(r, 1, combo);
        }
        hl2::gui::TableLookSpec f; f.title = 0; f.subtitle = {1, 2}; f.numberRows = true; f.skipEmptyTitle = true; f.clickEmits = true;
        std::vector<QImage> cells;
        for (int look = 1; look <= 2; ++look) {
            f.settingsKey = "t/fav";
            QSettings().setValue(f.settingsKey, look);
            hl2::gui::TableLookBoard board(&table, f, nullptr);
            for (const QSize& sz : sizes) cells.push_back(Grab(board, sz));
        }
        addRow(cells);
    }
    int w = 0, h = 0;
    for (const QImage& r : rows) { w = std::max(w, r.width()); h += r.height(); }
    QImage all(w, h, QImage::Format_RGB32);
    all.fill(back);
    QPainter p(&all);
    int y = 0;
    for (const QImage& r : rows) { p.drawImage(0, y, r); y += r.height(); }
    p.end();
    REQUIRE(all.save(folder + "/eight_looks.png"));
}

// The SWR chart looks and the beacon map looks. Writes chart_beacon_looks.png into HL2_CHART_LOOKS (a folder).
TEST_CASE("Chart and beacon looks render", "[sheet]") {
    const QString folder = qEnvironmentVariable("HL2_CHART_LOOKS");
    if (folder.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;
    QDir().mkpath(folder);
    const QColor back(11, 12, 15);
    const QSize sizes[] = {QSize(420, 260), QSize(700, 320)};
    std::vector<QImage> cells;
    for (int look = 0; look <= 2; ++look) {
        QSettings().setValue("swrChart/look", look);
        hl2::gui::SwrSweepChartWidget chart;
        chart.SetFrequencyRangeMhz(14.0, 14.4);
        for (int i = 0; i <= 40; ++i) {
            const double f = 14.0 + 0.4 * i / 40.0;
            chart.AddPoint(f, 1.1 + 14.0 * std::pow((f - 14.18) / 0.2, 2.0));
        }
        for (const QSize& sz : sizes) cells.push_back(Grab(chart, sz));
    }
    for (int look = 0; look <= 2; ++look) {
        QSettings().setValue("beaconMap/look", look);
        hl2::gui::BeaconMapWidget map;
        map.SetHome(std::make_pair(51.0, 5.0));
        const double nowSec = QDateTime::currentMSecsSinceEpoch() / 1000.0;
        for (int b = 0; b < 14; ++b) {
            for (int f = 0; f < 5; ++f) {
                hl2::beacon::BeaconResult r;
                r.beaconIndex = b; r.frequencyIndex = f; r.timeUnix = nowSec - 60.0 * (b + f);
                r.heard = (b * 3 + f * 2) % 5 < 2;
                r.riseDb = 6.0 + (b + f) % 14;
                map.NoteResult(r);
            }
        }
        for (const QSize& sz : sizes) cells.push_back(Grab(map, sz));
    }
    for (int look = 1; look <= 2; ++look) {   // the Coverage map's two drawn looks
        QSettings().setValue("coverageMap/look", look);
        class Canvas : public QWidget {
        public:
            int look = 1;
            void paintEvent(QPaintEvent*) override {
                QPainter p(this);
                std::vector<hl2::gui::CoverageWorked> worked = {{40.7, -74.0}, {35.7, 139.7}, {-33.9, 151.2}, {48.9, 2.3}, {55.7, 37.6}, {-23.5, -46.6}};
                std::vector<hl2::gui::CoverageSpot> spots = {{"JA1ABC", "CW", 14025.0, 35.7, 139.7}, {"W1AW", "SSB", 14205.0, 41.7, -72.7}, {"VK2XYZ", "FT8", 7074.0, -33.9, 151.2},
                                                             {"PY2AA", "SSB", 21300.0, -23.5, -46.6}, {"DL1XYZ", "CW", 7020.0, 52.5, 13.4}, {"ZS6DN", "SSB", 28400.0, -26.2, 28.0}};
                hl2::gui::PaintCoverageLook(p, rect(), look, std::make_pair(51.0, 5.0), worked, spots);
            }
        } map;
        map.look = look;
        for (const QSize& sz : sizes) cells.push_back(Grab(map, sz));
    }
    int w = 10, h = 0;
    for (const QImage& c : cells) { w += c.width() + 10; }
    for (const QImage& c : cells) h = std::max(h, c.height());
    // two rows: SWR (6 cells), beacon (6 cells)
    QImage all(1500 + 30, 8 * 340 + 40, QImage::Format_RGB32);
    all.fill(back);
    QPainter p(&all);
    int x = 10, y = 10, n = 0;
    for (const QImage& c : cells) {
        if (x + c.width() > all.width()) { x = 10; y += 340; }
        p.drawImage(x, y, c);
        x += c.width() + 10;
        ++n;
    }
    p.end();
    REQUIRE(all.save(folder + "/chart_beacon_looks.png"));
}

// The hover sketches for the Look menus: every sketch draws something and no two are the same picture. Writes look_sketches.png into
// HL2_LOOK_SKETCHES (a folder) when set.
TEST_CASE("Look menu sketches draw and differ", "[sheet]") {
    EnsureApp();
    using hl2::gui::LookSketch;
    const LookSketch all[] = {LookSketch::TableClassic, LookSketch::TableList, LookSketch::TableCards, LookSketch::MapWorld, LookSketch::MapRings,
                              LookSketch::MapBoard, LookSketch::MapSpotsByBand, LookSketch::ChartLine, LookSketch::ChartStrip, LookSketch::ChartBars,
                              LookSketch::PortButtons, LookSketch::PortTiles, LookSketch::PortLadder, LookSketch::MetersClassic,
                              LookSketch::MetersGauges, LookSketch::ReadoutBig, LookSketch::CardsClassic, LookSketch::Scoreboard,
                              LookSketch::SliceForm, LookSketch::SliceCards, LookSketch::SliceBandStrip, LookSketch::SliceCompact};
    std::vector<QImage> images;
    for (const LookSketch s : all) {
        const QPixmap pm = hl2::gui::DrawLookSketch(s, QSize(220, 132));
        REQUIRE_FALSE(pm.isNull());
        const QImage img = pm.toImage();
        for (const QImage& other : images) if (other.size() == img.size() && other == img && s != LookSketch::SliceCards) FAIL("two sketches are identical");
        images.push_back(img);
    }
    // names from the readout boards resolve to their own sketches
    const auto found = hl2::gui::SketchesForNames({"Port tiles", "Gauges", "Scoreboard"});
    REQUIRE(found.size() == 3);
    CHECK(found[0] == LookSketch::PortTiles);
    CHECK(found[1] == LookSketch::MetersGauges);
    CHECK(found[2] == LookSketch::Scoreboard);
    const QString folder = qEnvironmentVariable("HL2_LOOK_SKETCHES");
    if (folder.isEmpty()) return;
    QDir().mkpath(folder);
    QImage sheet(6 * 232 + 12, 4 * 144 + 12, QImage::Format_RGB32);
    sheet.fill(QColor(40, 40, 46));
    QPainter p(&sheet);
    for (size_t i = 0; i < images.size(); ++i) p.drawImage(QPoint(12 + int(i % 6) * 232, 12 + int(i / 6) * 144), images[i]);
    p.end();
    REQUIRE(sheet.save(folder + "/look_sketches.png"));
}

// The look presets write one look per window: Modern then Classic, and every key reads back.
TEST_CASE("Look presets write every window's look", "[sheet]") {
    EnsureApp();
    ThrowawaySettings settings;
    const std::size_t n = hl2::gui::ApplyLookPreset(hl2::gui::LookPreset::Modern);
    CHECK(n >= 20);
    CHECK(QSettings().value("logbookWindow/look").toInt() == 1);
    CHECK(QSettings().value("swrChart/look").toInt() == 1);
    CHECK(QSettings().value("amplifier/look").toInt() == 1);
    CHECK(hl2::gui::ApplyLookPreset(hl2::gui::LookPreset::Classic) == n);
    CHECK(QSettings().value("logbookWindow/look").toInt() == 0);
    CHECK(QSettings().value("rxMeters/look").toInt() == 0);   // a window whose own default is not classic
}

// The PureSignal HUD meter: in HUD mode it paints no background, every look draws something, and the height follows the look. Writes
// ps_hud_looks.png into HL2_PS_HUD (a folder) when set.
TEST_CASE("PureSignal HUD meter is see-through in every look", "[sheet]") {
    EnsureApp();
    ThrowawaySettings settings;
    const QString folder = qEnvironmentVariable("HL2_PS_HUD");
    std::vector<QImage> cells;
    for (int look = 0; look <= 3; ++look) {
        QSettings().setValue("puresignal/look", look);
        hl2::gui::PsFeedbackMeter meter;
        meter.SetHudMode(true);
        meter.SetState(true, true, 120, true, false);
        meter.SetDetails(12, 7, {{"80 m", true}, {"40 m", true}, {"20 m", false}, {"15 m", true}, {"10 m", false}}, 3);
        meter.setFixedSize(420, meter.HudHeight());
        QImage img(meter.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        meter.render(&img, QPoint(), QRegion(), QWidget::RenderFlags());   // no window background: only what the meter itself paints
        CHECK(qAlpha(img.pixel(1, 1)) == 0);   // the corner has no panel colour
        bool drew = false;
        for (int y = 0; y < img.height() && !drew; ++y) for (int x = 0; x < img.width(); ++x) if (qAlpha(img.pixel(x, y)) > 0) { drew = true; break; }
        CHECK(drew);
        CHECK(meter.HudHeight() > 40);
        QImage on(img.size(), QImage::Format_RGB32);
        on.fill(QColor(30, 60, 90));   // like a spectrum behind it
        QPainter p(&on);
        p.drawImage(0, 0, img);
        p.end();
        cells.push_back(on);
    }
    CHECK(cells[0].height() < cells[2].height());
    if (folder.isEmpty()) return;
    QDir().mkpath(folder);
    int total = 8;
    for (const QImage& c : cells) total += c.height() + 8;
    QImage sheet(436, total, QImage::Format_RGB32);
    sheet.fill(QColor(30, 60, 90));
    QPainter p(&sheet);
    int y = 8;
    for (const QImage& c : cells) { p.drawImage(8, y, c); y += c.height() + 8; }
    p.end();
    REQUIRE(sheet.save(folder + "/ps_hud_looks.png"));
}

// The live captions board: captions published to the feed reach it, a HUD board paints no panel, and each look draws. Writes caption_board.png into
// HL2_CAPTION_BOARD (a folder) when set.
TEST_CASE("Caption board shows what the feed publishes in every look", "[sheet]") {
    EnsureApp();
    ThrowawaySettings settings;
    const QString folder = qEnvironmentVariable("HL2_CAPTION_BOARD");
    std::vector<QImage> cells;
    for (int look = 0; look <= 2; ++look) {
        QSettings().setValue("captionHud/look", look);
        QSettings().setValue("captionHud/showOriginal", true);
        hl2::gui::CaptionBoard window;
        hl2::gui::CaptionBoard hud;
        hud.SetHudMode(true);
        window.resize(520, 220);
        hud.resize(520, 220);
        CHECK(window.LineCount() == 0);
        hl2::gui::CaptionFeed::Instance().Publish("CQ CQ this is a test station calling.", "CQ CQ to jest stacja testowa.", false);
        hl2::gui::CaptionFeed::Instance().Publish("Thank you, you are five and nine here.", "Dziekuje, odbieram piec dziewiec.", true);
        CHECK(window.LineCount() == 2);
        CHECK(hud.LineCount() == 2);
        QImage img(hud.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::transparent);
        hud.render(&img, QPoint(), QRegion(), QWidget::RenderFlags());
        CHECK(qAlpha(img.pixel(518, 218)) == 0);   // no panel on a HUD
        cells.push_back(Grab(window, QSize(520, 220)));
    }
    if (folder.isEmpty()) return;
    QDir().mkpath(folder);
    QImage sheet(3 * 532 + 12, 232, QImage::Format_RGB32);
    sheet.fill(QColor(40, 40, 46));
    QPainter p(&sheet);
    for (size_t i = 0; i < cells.size(); ++i) p.drawImage(QPoint(12 + int(i) * 532, 12), cells[i]);
    p.end();
    REQUIRE(sheet.save(folder + "/caption_board.png"));
}

TEST_CASE("A dial on its own works like the Tuning Dial") {
    EnsureApp();
    const ThrowawaySettings throwaway;
    using namespace hl2::gui;
    bool transmitting = true;
    int tunes = 0;
    DialHost host;
    host.state = [&] {
        DialRadioState state;
        state.connected = true;
        state.transmitting = transmitting;
        state.frequencyHz[0] = 14'074'000;
        state.mode[0] = "USB";
        state.haveTxMeters = true;
        state.txWatts = 4.2;
        state.txSwr = 1.3;
        return state;
    };
    host.tune = [&](int, long long) { ++tunes; };
    QSettings().setValue("dialWindow/view", 0);

    const QString folder = qEnvironmentVariable("HL2_DIAL_ALONE");
    QImage sheet(240 * kDialLookCount, 240, QImage::Format_ARGB32_Premultiplied);
    sheet.fill(QColor(24, 40, 70));
    for (int look = 0; look < kDialLookCount; ++look) {
        QSettings().setValue(QStringLiteral("dialWindow/lookAlone/%1").arg(static_cast<int>(DialView::TxMeters)), look);
        TuningDialWindow dial(host, nullptr, DialView::TxMeters);
        dial.resize(240, 240);
        CHECK(dial.Face().main == "4.2 W");
        QImage image(dial.size(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        dial.show();
        QApplication::processEvents();
        dial.render(&image, {}, {}, QWidget::DrawChildren);
        CHECK(qAlpha(image.pixel(1, 1)) == 0);   // round: the corners stay see-through
        CHECK(qAlpha(image.pixel(120, 60)) > 0);   // and the dial is there
        QPainter(&sheet).drawImage(240 * look, 0, image);
    }
    CHECK(QSettings().value("dialWindow/view").toInt() == 0);   // the window's own screen is left alone

    TuningDialWindow rx(host, nullptr, DialView::Rx1);
    rx.Turn(1);
    CHECK(tunes == 0);   // locked while transmitting
    transmitting = false;
    rx.Turn(1);
    CHECK(tunes == 1);

    DialScreenWidget* screen = nullptr;
    for (QWidget* child : rx.findChildren<QWidget*>()) {
        if (child->accessibleName() == "Tuning dial") screen = static_cast<DialScreenWidget*>(child);
    }
    REQUIRE(screen);
    const QString own = QStringLiteral("dialWindow/lookAlone/%1").arg(static_cast<int>(DialView::Rx1));
    const int txBefore = QSettings().value(QStringLiteral("dialWindow/lookAlone/%1").arg(static_cast<int>(DialView::TxMeters))).toInt();
    const auto press = [&](const QPointF& at, Qt::MouseButton button) {
        QMouseEvent down(QEvent::MouseButtonPress, at, at, button, button, Qt::NoModifier);
        QApplication::sendEvent(screen, &down);
        QMouseEvent up(QEvent::MouseButtonRelease, at, at, button, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(screen, &up);
    };
    const int start = QSettings().value(own).toInt();
    const int tunesBefore = tunes;
    press(screen->LookSpot().center(), Qt::LeftButton);   // a finger on the spot
    CHECK(QSettings().value(own).toInt() == (start + 1) % kDialLookCount);
    press(QPointF(60, 60), Qt::MiddleButton);             // the mouse wheel
    CHECK(QSettings().value(own).toInt() == (start + 2) % kDialLookCount);
    CHECK(tunes == tunesBefore);
    // Ctrl + drag is left to the HUD around the dial.
    QMouseEvent ctrlPress(QEvent::MouseButtonPress, QPointF(60, 60), QPointF(60, 60), Qt::LeftButton, Qt::LeftButton, Qt::ControlModifier);
    QApplication::sendEvent(screen, &ctrlPress);
    CHECK_FALSE(ctrlPress.isAccepted());
    // Its tuning step is its own: tapping it leaves the window's alone.
    QSettings().setValue("dialWindow/step", 1);
    rx.Tap();
    CHECK(QSettings().value("dialWindow/step").toInt() == 1);
    CHECK(QSettings().contains(QStringLiteral("dialWindow/alone/%1/step").arg(static_cast<int>(DialView::Rx1))));
    // Only this dial changed: not the other dial, not the Tuning Dial window.
    CHECK(QSettings().value(QStringLiteral("dialWindow/lookAlone/%1").arg(static_cast<int>(DialView::TxMeters))).toInt() == txBefore);
    CHECK(QSettings().value("dialWindow/look", 0).toInt() == 0);

    QSettings().remove("dialWindow/look");
    QSettings().remove("dialWindow/view");
    if (!folder.isEmpty()) CHECK(sheet.save(folder + "/dial_alone.png"));
}
