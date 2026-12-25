// The Wide Spectrum window: it asks for the wide view while open, and a click tunes to that frequency.
#include <cstdlib>

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPixmap>

#include "../../app/hl2_gui/spectrum_widget.hpp"
#include "../../app/hl2_gui/theme.hpp"
#include "../../app/hl2_gui/wide_view_window.hpp"

TEST_CASE("The wide view asks for frames while open and tunes where it is clicked", "[wideview]") {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);

    int asked = -1, sent = 0;
    double tuned = 0.0;
    hl2::gui::WideViewLink link;
    link.want = [&](bool on) {
        asked = on ? 1 : 0;
        return true;
    };
    link.take = [&](double& centreHz, double& spanHz, std::vector<float>& db) {
        centreHz = 96.25e6;
        spanHz = 5e6;
        db.assign(3333, -70.0f);
        for (std::size_t i = 0; i < db.size(); ++i) db[i] += static_cast<float>((i * 7919u) % 100u) / 25.0f;
        for (const int at : {700, 1500, 2420}) {   // three stations
            for (int k = -40; k <= 40; ++k) db[static_cast<std::size_t>(at + k)] = -30.0f - static_cast<float>(k * k) / 60.0f;
        }
        ++sent;
        return true;
    };
    link.listeningMhz = [] { return 96.0; };
    link.tune = [&](double mhz) { tuned = mhz; };

    qApp->setStyleSheet(hl2::gui::BuildFluentStyleSheet());
    hl2::gui::WideViewWindow window(nullptr, link);
    window.resize(1100, 620);
    window.show();
    QElapsedTimer waited;
    waited.start();
    while (sent < 90 && waited.elapsed() < 9000) QApplication::processEvents(QEventLoop::WaitForMoreEvents, 20);
    CHECK(asked == 1);
    REQUIRE(sent >= 12);   // more when there is time, so the picture has a waterfall

    auto* board = window.findChild<hl2::gui::SpectrumWidget*>();
    REQUIRE(board);
    const QPointF middle(board->width() / 2.0, board->height() / 2.0);
    for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
        QMouseEvent click(type, middle, board->mapToGlobal(middle), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(board, &click);
    }
    CHECK(std::abs(tuned - 96.25) < 0.11);   // FM snaps to 100 kHz

    char* to = nullptr;   // set HL2_WIDGET_PICTURES to a folder to keep a picture of the window
    std::size_t length = 0;
    if (_dupenv_s(&to, &length, "HL2_WIDGET_PICTURES") == 0 && to) window.grab().save(QString::fromLocal8Bit(to) + "/wide_view.png");
    std::free(to);

    window.hide();
    CHECK(asked == 0);
    qApp->setStyleSheet({});
}
