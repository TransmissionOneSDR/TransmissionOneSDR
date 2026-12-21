#pragma once

// The touch console's panels and where they sit (no widgets here, so the rules can be tested).
//
// A custom layout is one cell (column, row, spans) per panel on a 12-column grid; landscape and portrait have their own row counts.
// The Classic look has the first nine panels. RX2, transmit and spectrum are Modern panels that start switched off.
// The Classic look has the first nine panels. The Modern look (2026-12-11) drops the combined Hardware panel and has the tuning
// dial, volume, antenna switch and amplifier as panels of their own, so each can be placed or removed separately.
#include <array>

namespace hl2::gui {

enum class TcPanel { Freq, Signal, Mode, Band, Fav, Tune, Audio, Hw, Ptt, Dial, Volume, Antenna, Amp, Rx2, Tx, Spectrum, Count };
constexpr int kTcPanelCount = static_cast<int>(TcPanel::Count);
constexpr int kTcClassicPanelCount = 9;   // also how many cells a saved Classic layout holds
constexpr int kTcCols = 12;
constexpr int kTcLandscapeRows = 18;
constexpr int kTcPortraitRows = 43;

struct TcLayoutCell {
    int col = 0, row = 0, colSpan = 0, rowSpan = 0;   // no size = the panel is not part of this look
    bool operator==(const TcLayoutCell&) const = default;
};
using TcCells = std::array<TcLayoutCell, kTcPanelCount>;
constexpr int kTcFirstModernCount = 13;   // a Modern layout saved before RX2, transmit and spectrum existed

[[nodiscard]] constexpr unsigned TcBit(TcPanel panel) { return 1u << static_cast<int>(panel); }
// Panels that are switched off until asked for.
[[nodiscard]] constexpr unsigned TcDefaultHidden(bool modern) {
    return modern ? TcBit(TcPanel::Rx2) | TcBit(TcPanel::Tx) | TcBit(TcPanel::Spectrum) : 0u;
}

[[nodiscard]] constexpr bool TcPanelUsed(TcPanel panel, bool modern) {
    return modern ? panel != TcPanel::Hw && panel != TcPanel::Count : static_cast<int>(panel) < kTcClassicPanelCount;
}

[[nodiscard]] inline TcCells TcDefaultCells(bool portrait, bool modern) {
    TcCells cells{};
    auto put = [&cells](TcPanel panel, int col, int row, int colSpan, int rowSpan) {
        cells[static_cast<int>(panel)] = {col, row, colSpan, rowSpan};
    };
    int row = 0;
    auto stack = [&](TcPanel panel, int rowSpan) {
        put(panel, 0, row, kTcCols, rowSpan);
        row += rowSpan;
    };
    using P = TcPanel;
    if (!modern && !portrait) {
        put(P::Freq, 0, 0, 5, 4);
        put(P::Signal, 5, 0, 3, 4);
        put(P::Mode, 8, 0, 4, 4);
        put(P::Band, 0, 4, 12, 3);
        put(P::Fav, 0, 7, 6, 4);
        put(P::Tune, 6, 7, 6, 4);
        put(P::Audio, 0, 11, 12, 3);
        put(P::Hw, 0, 14, 8, 4);
        put(P::Ptt, 8, 14, 4, 4);
    } else if (!modern) {
        stack(P::Freq, 4);
        stack(P::Mode, 5);
        stack(P::Band, 5);
        stack(P::Fav, 4);
        stack(P::Tune, 5);
        stack(P::Audio, 6);
        stack(P::Hw, 5);
        stack(P::Signal, 5);
        stack(P::Ptt, 4);
    } else if (!portrait) {
        put(P::Freq, 0, 0, 7, 4);
        put(P::Signal, 7, 0, 5, 4);
        put(P::Mode, 0, 4, 4, 4);
        put(P::Band, 0, 8, 4, 5);
        put(P::Dial, 4, 4, 4, 6);
        put(P::Tune, 4, 10, 4, 3);
        put(P::Audio, 8, 4, 4, 6);
        put(P::Volume, 8, 10, 4, 3);
        put(P::Fav, 0, 13, 12, 2);
        put(P::Antenna, 0, 15, 4, 3);
        put(P::Amp, 4, 15, 4, 3);
        put(P::Ptt, 8, 15, 4, 3);
    } else {
        stack(P::Freq, 5);   // the signal meter sits in it
        stack(P::Signal, 3);
        stack(P::Dial, 7);
        stack(P::Tune, 4);
        stack(P::Mode, 4);
        stack(P::Band, 3);
        stack(P::Audio, 4);
        stack(P::Volume, 3);
        stack(P::Fav, 3);
        put(P::Antenna, 0, row, 6, 3);
        put(P::Amp, 6, row, 6, 3);
        row += 3;
        stack(P::Ptt, 4);
    }
    if (modern) {   // switched off at first; placed properly when switched on
        put(P::Rx2, 0, 0, 4, 6);
        put(P::Tx, 0, 0, 4, 6);
        put(P::Spectrum, 0, 0, 12, 6);
    }
    return cells;
}

// Ready-made Modern layouts. `hidden` receives the panels each one leaves off.
enum class TcPreset { Standard, Spectrum, Voice, TwoReceivers, Count };
[[nodiscard]] constexpr const char* TcPresetName(TcPreset preset) {
    return preset == TcPreset::Spectrum ? "Spectrum" : preset == TcPreset::Voice ? "Voice operating"
           : preset == TcPreset::TwoReceivers ? "Two receivers" : "Standard";
}
[[nodiscard]] inline TcCells TcPresetCells(TcPreset preset, bool portrait, unsigned& hidden) {
    TcCells cells = TcDefaultCells(portrait, true);
    hidden = TcDefaultHidden(true);
    if (preset == TcPreset::Standard) return cells;
    unsigned shown = 0;
    int row = 0;
    using P = TcPanel;
    auto put = [&](P panel, int col, int atRow, int colSpan, int rowSpan) {
        cells[static_cast<int>(panel)] = {col, atRow, colSpan, rowSpan};
        shown |= TcBit(panel);
    };
    auto stack = [&](P panel, int rowSpan) {
        put(panel, 0, row, kTcCols, rowSpan);
        row += rowSpan;
    };
    if (preset == TcPreset::Spectrum && !portrait) {
        put(P::Freq, 0, 0, 7, 3), put(P::Signal, 7, 0, 5, 3), put(P::Spectrum, 0, 3, 12, 7), put(P::Mode, 0, 10, 4, 5);
        put(P::Band, 4, 10, 4, 5), put(P::Tune, 8, 10, 4, 3), put(P::Volume, 8, 13, 4, 2), put(P::Fav, 0, 15, 8, 3), put(P::Ptt, 8, 15, 4, 3);
    } else if (preset == TcPreset::Spectrum) {
        stack(P::Freq, 5), stack(P::Signal, 3), stack(P::Spectrum, 14), stack(P::Tune, 4), stack(P::Mode, 4), stack(P::Band, 3);
        stack(P::Volume, 3), stack(P::Fav, 3), stack(P::Ptt, 4);
    } else if (preset == TcPreset::Voice && !portrait) {
        put(P::Freq, 0, 0, 7, 4), put(P::Signal, 7, 0, 5, 4), put(P::Tx, 0, 4, 4, 6), put(P::Antenna, 0, 10, 4, 4), put(P::Amp, 0, 14, 4, 4);
        put(P::Mode, 4, 4, 4, 4), put(P::Band, 4, 8, 4, 5), put(P::Volume, 4, 13, 4, 5);
        put(P::Audio, 8, 4, 4, 5), put(P::Fav, 8, 9, 4, 4), put(P::Ptt, 8, 13, 4, 5);
    } else if (preset == TcPreset::Voice) {
        stack(P::Freq, 5), stack(P::Signal, 3), stack(P::Tx, 8), stack(P::Mode, 4), stack(P::Band, 4), stack(P::Audio, 5);
        stack(P::Volume, 3), stack(P::Antenna, 3), stack(P::Amp, 3), stack(P::Ptt, 5);
    } else if (!portrait) {
        put(P::Freq, 0, 0, 6, 4), put(P::Signal, 0, 4, 6, 4), put(P::Rx2, 6, 0, 6, 8), put(P::Spectrum, 0, 8, 12, 5);
        put(P::Mode, 0, 13, 3, 5), put(P::Band, 3, 13, 3, 5), put(P::Volume, 6, 13, 3, 5), put(P::Ptt, 9, 13, 3, 5);
    } else {
        stack(P::Freq, 5), stack(P::Signal, 3), stack(P::Rx2, 10), stack(P::Spectrum, 10), stack(P::Mode, 4), stack(P::Band, 3);
        stack(P::Volume, 3), stack(P::Ptt, 5);
    }
    hidden = 0;
    for (int i = 0; i < kTcPanelCount; ++i)
        if (TcPanelUsed(static_cast<P>(i), true) && !(shown >> i & 1u)) hidden |= 1u << i;
    return cells;
}

[[nodiscard]] constexpr bool TcOverlaps(const TcLayoutCell& a, const TcLayoutCell& b) {
    return a.col < b.col + b.colSpan && b.col < a.col + a.colSpan && a.row < b.row + b.rowSpan && b.row < a.row + a.rowSpan;
}

// Whether every panel a saved layout shows has a size and lies on the grid (panels switched off are not looked at).
[[nodiscard]] inline bool TcFits(const TcCells& cells, unsigned hidden, int rows) {
    for (int i = 0; i < kTcPanelCount; ++i) {
        const TcLayoutCell& c = cells[i];
        if ((hidden >> i & 1u) || (c.colSpan == 0 && c.rowSpan == 0)) continue;
        if (c.col < 0 || c.row < 0 || c.colSpan < 1 || c.rowSpan < 1 || c.colSpan > kTcCols - c.col || c.rowSpan > rows - c.row) return false;
    }
    return true;
}

// What dropping `wanted` for `panel` does, with `shown` (a bit per panel) saying which are on screen. Panels never land on top of
// each other: a panel dragged so that its middle is over another swaps places with it; a move or resize that would only partly
// cover a panel is refused. Overlaps a saved layout already has are left alone. Returns false when nothing changed.
inline bool TcDrop(TcCells& cells, unsigned shown, TcPanel panel, const TcLayoutCell& wanted, bool resizing) {
    const int self = static_cast<int>(panel);
    const TcLayoutCell from = cells[self];
    if (wanted == from) return false;
    auto onScreen = [shown, self](int i) { return i != self && (shown >> i & 1u); };
    if (!resizing) {
        const int middleCol = wanted.col * 2 + wanted.colSpan;   // doubled, to stay in whole numbers
        const int middleRow = wanted.row * 2 + wanted.rowSpan;
        for (int i = 0; i < kTcPanelCount; ++i) {
            const TcLayoutCell& other = cells[i];
            if (!onScreen(i) || TcOverlaps(from, other)) continue;
            if (middleCol >= other.col * 2 && middleCol < (other.col + other.colSpan) * 2 && middleRow >= other.row * 2 &&
                middleRow < (other.row + other.rowSpan) * 2) {
                cells[self] = other;
                cells[i] = from;
                return true;
            }
        }
    }
    for (int i = 0; i < kTcPanelCount; ++i) {
        if (onScreen(i) && TcOverlaps(wanted, cells[i]) && !TcOverlaps(from, cells[i])) return false;
    }
    cells[self] = wanted;
    return true;
}

// A panel being put back whose old place is now taken moves to the largest free space up to its own size. When there is no room
// worth having, the largest panel on screen is halved and the new one takes the other half.
inline void TcPlaceShownPanel(TcCells& cells, unsigned shown, TcPanel panel, int rows) {
    const int self = static_cast<int>(panel);
    auto free = [&](const TcLayoutCell& cell) {
        for (int i = 0; i < kTcPanelCount; ++i)
            if (i != self && (shown >> i & 1u) && TcOverlaps(cell, cells[i])) return false;
        return true;
    };
    const TcLayoutCell old = cells[self];
    if (free(old)) return;
    TcLayoutCell best{};
    for (int w = 1; w <= old.colSpan; ++w)
        for (int h = 1; h <= old.rowSpan; ++h) {
            if (w * h <= best.colSpan * best.rowSpan) continue;
            for (int r = 0; r + h <= rows; ++r)
                for (int c = 0; c + w <= kTcCols; ++c)
                    if (const TcLayoutCell cell{c, r, w, h}; free(cell) && w * h > best.colSpan * best.rowSpan) best = cell;
        }
    if (best.colSpan * best.rowSpan >= 6) {
        cells[self] = best;
        return;
    }
    int largest = -1;
    for (int i = 0; i < kTcPanelCount; ++i)
        if (i != self && (shown >> i & 1u) && (largest < 0 || cells[i].colSpan * cells[i].rowSpan > cells[largest].colSpan * cells[largest].rowSpan))
            largest = i;
    if (largest < 0) return;
    TcLayoutCell& host = cells[largest];
    TcLayoutCell half = host;
    if (host.rowSpan >= 4 && (host.rowSpan * 2 >= host.colSpan * 3 || host.colSpan < 4)) {   // rows are about two thirds as tall as columns are wide
        half.rowSpan = host.rowSpan / 2;
        host.rowSpan -= half.rowSpan;
        half.row = host.row + host.rowSpan;
    } else if (host.colSpan >= 2) {
        half.colSpan = host.colSpan / 2;
        host.colSpan -= half.colSpan;
        half.col = host.col + host.colSpan;
    } else {
        return;
    }
    cells[self] = half;
}

} // namespace hl2::gui
