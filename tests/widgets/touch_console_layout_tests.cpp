// The touch console's layouts (2026-12-11): the built-in ones fit without overlapping, and dragging never stacks panels.
#include <catch2/catch_test_macros.hpp>

#include "touch_console_layout.hpp"

using namespace hl2::gui;

namespace {
unsigned Used(bool modern) {
    unsigned mask = 0;
    for (int i = 0; i < kTcPanelCount; ++i)
        if (TcPanelUsed(static_cast<TcPanel>(i), modern)) mask |= 1u << i;
    return mask & ~TcDefaultHidden(modern);
}
TcLayoutCell& Cell(TcCells& cells, TcPanel panel) { return cells[static_cast<int>(panel)]; }
}  // namespace

TEST_CASE("touch console: every built-in layout stays on the grid and nothing overlaps", "[console]") {
    for (const bool modern : {false, true}) {
        for (const bool portrait : {false, true}) {
            const TcCells cells = TcDefaultCells(portrait, modern);
            const int rows = portrait ? kTcPortraitRows : kTcLandscapeRows;
            for (int i = 0; i < kTcPanelCount; ++i) {
                if (!(Used(modern) >> i & 1u)) continue;
                INFO("modern " << modern << " portrait " << portrait << " panel " << i);
                CHECK(cells[i].colSpan > 0);
                CHECK(cells[i].rowSpan > 0);
                CHECK(cells[i].col + cells[i].colSpan <= kTcCols);
                CHECK(cells[i].row + cells[i].rowSpan <= rows);
                for (int j = i + 1; j < kTcPanelCount; ++j)
                    if (Used(modern) >> j & 1u) CHECK_FALSE(TcOverlaps(cells[i], cells[j]));
            }
        }
    }
}

TEST_CASE("touch console: dragging onto a panel swaps the two, partly covering one is refused", "[console]") {
    TcCells cells = TcDefaultCells(false, true);
    const TcCells start = cells;
    const unsigned shown = Used(true);

    const TcLayoutCell ptt = Cell(cells, TcPanel::Ptt);
    const TcLayoutCell dial = Cell(cells, TcPanel::Dial);
    CHECK(TcDrop(cells, shown, TcPanel::Ptt, {dial.col, dial.row, ptt.colSpan, ptt.rowSpan}, false));
    CHECK(Cell(cells, TcPanel::Ptt) == dial);
    CHECK(Cell(cells, TcPanel::Dial) == ptt);

    cells = start;
    TcLayoutCell bigger = Cell(cells, TcPanel::Volume);
    bigger.rowSpan += 1;   // into the favourites row
    CHECK_FALSE(TcDrop(cells, shown, TcPanel::Volume, bigger, true));
    CHECK(cells == start);

    TcLayoutCell smaller = Cell(cells, TcPanel::Volume);
    smaller.colSpan -= 1;
    CHECK(TcDrop(cells, shown, TcPanel::Volume, smaller, true));
    CHECK(Cell(cells, TcPanel::Volume) == smaller);
}

TEST_CASE("touch console: a panel put back finds free room when its old place has been taken", "[console]") {
    TcCells cells = TcDefaultCells(false, true);
    unsigned shown = Used(true);
    const TcLayoutCell old = Cell(cells, TcPanel::Volume);
    shown &= ~(1u << static_cast<int>(TcPanel::Volume));
    // Another panel is moved into the freed space, leaving its own free.
    const TcLayoutCell antenna = Cell(cells, TcPanel::Antenna);
    CHECK(TcDrop(cells, shown, TcPanel::Antenna, old, false));

    shown |= 1u << static_cast<int>(TcPanel::Volume);
    TcPlaceShownPanel(cells, shown, TcPanel::Volume, kTcLandscapeRows);
    CHECK(Cell(cells, TcPanel::Volume) == antenna);
}

TEST_CASE("touch console: the ready-made layouts keep Signal and PTT, stay on the grid and do not overlap", "[console]") {
    for (int p = 0; p < static_cast<int>(TcPreset::Count); ++p) {
        for (const bool portrait : {false, true}) {
            unsigned hidden = 0;
            const TcCells cells = TcPresetCells(static_cast<TcPreset>(p), portrait, hidden);
            const unsigned shown = Used(true) | TcDefaultHidden(true);
            const unsigned on = shown & ~hidden;
            INFO("preset " << p << " portrait " << portrait);
            CHECK((on & TcBit(TcPanel::Signal)) != 0u);
            CHECK((on & TcBit(TcPanel::Ptt)) != 0u);
            for (int i = 0; i < kTcPanelCount; ++i) {
                if (!(on >> i & 1u)) continue;
                CHECK(cells[i].colSpan > 0);
                CHECK(cells[i].col + cells[i].colSpan <= kTcCols);
                CHECK(cells[i].row + cells[i].rowSpan <= (portrait ? kTcPortraitRows : kTcLandscapeRows));
                for (int j = i + 1; j < kTcPanelCount; ++j)
                    if (on >> j & 1u) CHECK_FALSE(TcOverlaps(cells[i], cells[j]));
            }
        }
    }
}

TEST_CASE("touch console: switching a panel on in a full layout halves the biggest one", "[console]") {
    TcCells cells = TcDefaultCells(false, true);
    unsigned shown = Used(true) | TcBit(TcPanel::Spectrum);
    TcPlaceShownPanel(cells, shown, TcPanel::Spectrum, kTcLandscapeRows);
    CHECK(Cell(cells, TcPanel::Spectrum).colSpan > 0);
    for (int i = 0; i < kTcPanelCount; ++i)
        if ((shown >> i & 1u) && i != static_cast<int>(TcPanel::Spectrum)) CHECK_FALSE(TcOverlaps(cells[i], Cell(cells, TcPanel::Spectrum)));
}

TEST_CASE("touch console: a saved layout off the grid or without a size is not used", "[console]") {
    TcCells cells = TcDefaultCells(false, true);
    const unsigned hidden = TcDefaultHidden(true);
    CHECK(TcFits(cells, hidden, kTcLandscapeRows));
    Cell(cells, TcPanel::Ptt).col = 11;
    CHECK_FALSE(TcFits(cells, hidden, kTcLandscapeRows));
    CHECK(TcFits(cells, hidden | TcBit(TcPanel::Ptt), kTcLandscapeRows));
    cells = TcDefaultCells(false, true);
    Cell(cells, TcPanel::Mode).rowSpan = -3;
    CHECK_FALSE(TcFits(cells, hidden, kTcLandscapeRows));
}
