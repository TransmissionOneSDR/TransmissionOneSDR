// The drawn decode layouts, used by the Digital Decodes window and its HUD (2026-12-13).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QImage>
#include <QPainter>

#include "decode_board.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {   // drawing text needs one
    static int argc = 1;
    static char name[] = "decode_board_tests";
    static char* argv[] = {name, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
}
}

TEST_CASE("Every drawn decode layout shows where each station was heard", "[decodeboard]") {
    EnsureApp();
    DecodeEntry entry;
    entry.epochSeconds = 1000;
    entry.time = "21:42:15";
    entry.mode = "FT8";
    entry.snrDb = -12;
    entry.message = "CQ EA8ABC IL18";
    entry.call = "EA8ABC";
    entry.cq = true;

    const auto paint = [](const DecodeEntry& e, DecodeLook look) {
        QImage image(420, 120, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::black);
        QPainter painter(&image);
        PaintDecodeBoard(painter, image.size(), look, {e}, 0);
        return image;
    };
    for (const DecodeLook look : {DecodeLook::Highlighted, DecodeLook::Important, DecodeLook::Cards}) {
        DecodeEntry heard = entry;
        heard.freqHz = 14'074'923.0;
        DecodeEntry elsewhere = entry;
        elsewhere.freqHz = 7'074'500.0;
        CHECK(paint(heard, look) != paint(entry, look));
        CHECK(paint(heard, look) != paint(elsewhere, look));
        if (const QByteArray to = qgetenv("T1_DECODE_SHOT"); !to.isEmpty())
            paint(heard, look).save(QString::fromLocal8Bit(to) + QString::number(static_cast<int>(look)) + ".png");
    }
}
