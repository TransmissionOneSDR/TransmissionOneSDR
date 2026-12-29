// The receiver's control rows on its spectrum (2026-11-26): below the frequency readout, centred, and see-through to the mouse in the gaps.
#include <QApplication>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <catch2/catch_test_macros.hpp>

#include "spectrum_rows_overlay.hpp"
#include "spectrum_spot.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}
void Settle() {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 80) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}
}  // namespace

TEST_CASE("Rows on the spectrum sit below the readout, leave the gaps free and go back when released", "[spectrumrows]") {
    EnsureApp();
    QWidget host;
    host.resize(800, 500);
    QWidget area(&host);
    area.setGeometry(0, 0, 800, 500);
    QWidget spectrum(&area);
    QWidget readout(&host);
    readout.setGeometry(300, 20, 200, 74);

    const auto makeRow = [](QPushButton*& first, QPushButton*& second) {
        auto* row = new QWidget;
        auto* layout = new QHBoxLayout(row);
        layout->setContentsMargins(0, 0, 0, 0);
        first = new QPushButton("20m", row);
        second = new QPushButton("USB", row);
        layout->addWidget(first);
        layout->addSpacing(60);
        layout->addWidget(second);
        return row;
    };
    QPushButton *a = nullptr, *b = nullptr, *c = nullptr, *d = nullptr;
    QWidget* upper = makeRow(a, b);
    QWidget* lower = makeRow(c, d);

    PlaceRowsOnSpectrum(&host, &area, {upper, lower}, {&readout});
    host.show();
    Settle();
    CHECK(upper->parentWidget() == &host);
    CHECK(upper->y() >= readout.geometry().bottom() - 4);
    CHECK(lower->y() >= upper->geometry().bottom());
    CHECK(std::abs((upper->x() + upper->width() / 2) - 400) <= 2);   // centred
    CHECK(upper->mask().contains(a->geometry().center()));
    CHECK_FALSE(upper->mask().contains(QPoint((a->geometry().right() + b->geometry().left()) / 2, a->geometry().center().y())));
    CHECK(spectrum.property("dxLabelKeepClear").toList().size() == 2);
    CHECK_FALSE(spectrum.property("dxKeepClear").isValid());   // the trace is not held down by the rows

    upper->hide();   // as display mode or a HUD that shows the buttons does
    Settle();
    CHECK(lower->y() == readout.geometry().bottom() - 4);
    CHECK(spectrum.property("dxLabelKeepClear").toList().size() == 1);

    ReleaseRowsFromSpectrum(&host);
    CHECK_FALSE(spectrum.property("dxLabelKeepClear").isValid());
    CHECK(lower->mask().isEmpty());
    CHECK(host.minimumWidth() == 0);
    ReleaseRowsFromSpectrum(&host);   // nothing placed: nothing happens
}

TEST_CASE("Dragging the grip moves the group onto the spectrum or above it, and a plain click moves nothing", "[spectrumrows]") {
    EnsureApp();
    QWidget window;
    window.resize(600, 500);
    QWidget area(&window);
    area.setGeometry(0, 100, 600, 400);
    bool onSpectrum = true;
    int moves = 0;
    QWidget* handle = MakeRowsMoveHandle("RX1", [&area]() -> QWidget* { return &area; }, [&onSpectrum] { return onSpectrum; },
                                         [&](bool on) { onSpectrum = on; ++moves; }, &window);
    handle->setGeometry(10, 200, 60, 20);
    window.show();
    Settle();
    const auto drag = [handle, &window](const QPoint& toInWindow) {
        const QPoint from = handle->mapToGlobal(QPoint(5, 5));
        const QPoint to = window.mapToGlobal(toInWindow);
        const auto send = [handle](QEvent::Type type, const QPoint& global, Qt::MouseButton button, Qt::MouseButtons held) {
            QMouseEvent event(type, handle->mapFromGlobal(global), global, button, held, Qt::NoModifier);
            QCoreApplication::sendEvent(handle, &event);
        };
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        Settle();
    };
    drag(QPoint(15, 205));   // not moved at all
    CHECK(moves == 0);
    drag(QPoint(100, 40));   // above the spectrum
    CHECK(moves == 1);
    CHECK_FALSE(onSpectrum);
    drag(QPoint(100, 20));   // already above
    CHECK(moves == 1);
    drag(QPoint(300, 300));   // back onto it
    CHECK(moves == 2);
    CHECK(onSpectrum);
}

TEST_CASE("Spot labels start below the button rows, and the grid and bandwidth bar start below the labels", "[spectrumrows]") {
    EnsureApp();
    QWidget spectrum;
    spectrum.resize(800, 500);
    const QFontMetrics fm(spectrum.font());
    const std::vector<SpectrumSpot> spots{{14'050'000.0, "G4ABC"}, {14'050'100.0, "G4XYZ"}, {14'090'000.0, "DL1AA"}};
    const int usual = fm.height() + 20;

    // No rows: the labels stay where they were, and what lies under them still starts below them.
    CHECK(SpotFirstBaselinePx(&spectrum, fm, usual) == usual);
    CHECK(SpotsBottomPx(&spectrum, {}, 14'000'000.0, 14'100'000.0, 800, fm, usual) == 0);
    CHECK(SpotsBottomPx(&spectrum, spots, 14'000'000.0, 14'100'000.0, 800, fm, usual) > usual);
    CHECK(SpotsBottomPx(&spectrum, spots, 7'000'000.0, 7'100'000.0, 800, fm, usual) == 0);   // none in view

    // Rows over the left half only: a label to the right of them goes below them too.
    spectrum.setProperty("dxLabelKeepClear", QVariantList{QRect(0, 60, 300, 90)});
    const int rowsBottom = QRect(0, 60, 300, 90).bottom() + 1;
    const int base = SpotFirstBaselinePx(&spectrum, fm, usual);
    for (const auto& p : ComputeDxSpotLabelLayout(spots, 14'000'000.0, 14'100'000.0, 800, fm, DxLabelKeepClearRects(&spectrum), base)) {
        CHECK(base + p.row * (fm.height() + 2) - fm.ascent() >= rowsBottom + kBelowRowsGapPx);
    }
    const int spotsBottom = SpotsBottomPx(&spectrum, spots, 14'000'000.0, 14'100'000.0, 800, fm, base);
    CHECK(spotsBottom >= base + (fm.height() + 2) + fm.descent() + kBelowRowsGapPx);   // two of them are stacked

    // A painter shifted down (the CPU spectrum, under its ruler) gives the same place on the widget.
    CHECK(SpotFirstBaselinePx(&spectrum, fm, fm.height() + 2, 31) + 31 == base);

    const auto bar = SplitBarAroundReadout(&spectrum, 500, 520, spotsBottom);
    REQUIRE(bar.size() == 1);
    CHECK(bar.front().topPx == spotsBottom);
    CHECK(TuneLineTopPx(&spectrum, 700, spotsBottom) == spotsBottom);
    CHECK(TuneLineTopPx(&spectrum, 700) == rowsBottom + kBelowRowsGapPx);
}

TEST_CASE("DX spot names move down the spectrum by the chosen amount", "[spots]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QWidget spectrum;
    spectrum.resize(800, 400);
    const QFontMetrics fm{QFont()};
    qApp->setProperty("SpotDropPercent", 0);
    CHECK(hl2::gui::SpotFirstBaselinePx(&spectrum, fm, 20) == 20);
    qApp->setProperty("SpotDropPercent", 25);
    CHECK(hl2::gui::SpotFirstBaselinePx(&spectrum, fm, 20) == 120);
    spectrum.resize(800, 40);   // too short to move anything down
    CHECK(hl2::gui::SpotFirstBaselinePx(&spectrum, fm, 20) == 20);
    qApp->setProperty("SpotDropPercent", 0);
}

TEST_CASE("DX spot names follow the signal: above it, clear of each other, and slow to come down", "[spots]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    using namespace hl2::gui;
    const QFontMetrics fm{QFont()};
    const int width = 800, height = 400, top = 20;
    std::vector<float> trace(width, -120.0f), peaks(width, -120.0f);
    const std::vector<SpectrumSpot> spots{{200.0, "G4ABC"}, {205.0, "M0XYZ"}};
    const auto labels = ComputeDxSpotLabelLayout(spots, 0.0, 800.0, width, fm, {}, top);
    REQUIRE(labels.size() == 2);
    SpotFollower follower;
    const auto place = [&](qint64 ms, const std::vector<float>* held) {
        follower.BeginFrame(ms);
        return follower.Place(labels, fm, top, height, {}, SpotSignalY(trace, held, width, height, -120.0f, -20.0f));
    };

    // Quiet: just above the foot, one name above the other.
    auto placed = place(0, nullptr);
    REQUIRE(placed.size() == 2);
    CHECK(placed[0].baselineY == height - fm.descent() - SpotFollower::kGapPx);
    CHECK(std::abs(placed[0].baselineY - placed[1].baselineY) >= fm.height() + 2);

    // A signal half way up: both names clear it at once.
    for (int x = 190; x < 220; ++x) trace[x] = -70.0f;
    placed = place(100, nullptr);
    for (const auto& s : placed) CHECK(s.baselineY + fm.descent() < 200);
    CHECK(follower.HitTest(QPoint(placed[0].textX + 2, placed[0].baselineY - 2), fm) == placed[0].freqHz);

    // The signal goes: the names stay up for a moment, then come down.
    const int up = placed[0].baselineY;
    std::fill(trace.begin(), trace.end(), -120.0f);
    CHECK(place(600, nullptr)[0].baselineY == up);
    for (qint64 ms = 2000; ms <= 12000; ms += 500) placed = place(ms, nullptr);
    CHECK(placed[0].baselineY == height - fm.descent() - SpotFollower::kGapPx);

    // The peak-hold line counts when it is on.
    for (int x = 190; x < 220; ++x) peaks[x] = -45.0f;
    placed = place(12100, &peaks);
    for (const auto& s : placed) CHECK(s.baselineY + fm.descent() < 100);

    // A signal up to the top leaves the names on the top rows, still apart.
    std::fill(trace.begin(), trace.end(), -20.0f);
    placed = place(12200, nullptr);
    REQUIRE(placed.size() == 2);
    CHECK(std::min(placed[0].baselineY, placed[1].baselineY) == top);
    CHECK(std::abs(placed[0].baselineY - placed[1].baselineY) >= fm.height() + 2);
}

TEST_CASE("DX spot lines are coloured dashes that run down towards the signal", "[spots]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    using namespace hl2::gui;
    const auto draw = [](qint64 ms) {
        QImage image(4, 100, QImage::Format_ARGB32);
        image.fill(Qt::black);
        QPainter painter(&image);
        PaintSpotLine(painter, 1, 10, 90, ms);
        return image;
    };
    const QImage at = draw(0);
    CHECK(at.pixelColor(1, 5) == QColor(Qt::black));    // nothing above the line's top
    CHECK(at.pixelColor(1, 95) == QColor(Qt::black));   // or below its foot
    CHECK(at.pixelColor(1, 11) != at.pixelColor(1, 18));   // one dash after another, in different colours
    CHECK(at.pixelColor(1, 15) == QColor(Qt::black));   // the gap between them
    // A tenth of a second later the dashes are 2 px lower.
    const QImage later = draw(100);
    CHECK(later.pixelColor(1, 15) != QColor(Qt::black));
    // A dash keeps its colour as it falls.
    CHECK(SpotDashColour(3, 0).rgb() == SpotDashColour(3, 5000).rgb());
    CHECK(SpotDashColour(-1, 0).rgb() == SpotDashColour(5, 0).rgb());
}
