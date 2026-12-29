#pragma once

#include <chrono>
#include <string>
#include <vector>

#include <QDateTime>
#include <QString>
#include <QStringList>

#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/swl/eibi.hpp"

// One source of truth for the tables the program shows twice: the normal panel/window and its HUD list (2026-10-24, user: a HUD version of a
// table should have the same functions as the normal one automatically). The columns, the way each value is written (time, frequency, age),
// the filters and the "can this be tuned" checks all live here and are used by BOTH, so the two can never drift apart. Pure logic: no widgets.
namespace hl2::gui {

struct DigitalDecodeRow;
struct VfoFavoriteSlot;

namespace tabledata {

struct Column {
    QString id;      // stable key saved with a HUD list's column choice
    QString title;   // the column heading, the same in the panel and on the HUD
    bool alignRight = false;
    bool numeric = false;   // sorts by number rather than by text
};

// ---- DX spots ------------------------------------------------------------------------------------------------------------------------

struct DxFilter {
    QString band = "ALL";   // "ALL" or a band name as the cluster reports it ("20m")
    QString mode = "ALL";   // "ALL" or a mode name ("CW", "SSB"...)
    QString call;           // empty, or text that must occur in the DX call or the spotter (any case)
};

[[nodiscard]] const std::vector<Column>& DxSpotColumns();   // time, age, call, freq, band, mode, spotter, comment
[[nodiscard]] QString FormatSpotTime(const std::string& hhmm);            // "HH:MM", or a dash when the cluster gave none
[[nodiscard]] QString FormatSpotFrequency(double freqKhz);                // "14.074 MHz"
[[nodiscard]] QString FormatSpotAge(std::chrono::seconds age);            // "45s", "12m", "2h05m"
[[nodiscard]] QStringList DxSpotCells(const hl2::dxcluster::Spot& spot, std::chrono::system_clock::time_point now);   // one text per DxSpotColumns()
[[nodiscard]] bool DxSpotMatches(const hl2::dxcluster::Spot& spot, const DxFilter& filter);
/// The filters that are narrowing a list, in words ("40M, CW, call contains G4"), or empty when none are.
[[nodiscard]] QString DxFilterSummary(const DxFilter& filter);
/// Whether the spot's frequency is one the receiver can really be tuned to (the same limits the panel applies before it retunes).
[[nodiscard]] bool SpotTunable(const hl2::dxcluster::Spot& spot);

// ---- Digital decodes -----------------------------------------------------------------------------------------------------------------

struct DecodeFilter {
    bool ft8 = true, ft4 = true, wspr = true, jtty = true, cw = true, jt9 = true, jt65 = true, rtty = true, psk31 = true;
};

[[nodiscard]] const std::vector<Column>& DecodeColumns();   // utc, mode, snr, freq, message
[[nodiscard]] QString FormatDecodeTime(const QDateTime& utc, const QString& mode);   // "hh:mm:ss", "hh:mm" for WSPR
[[nodiscard]] QString FormatDecodeFrequency(double freqHz);                          // MHz with 6 decimals, "-" when unknown
[[nodiscard]] QStringList DecodeCells(const DigitalDecodeRow& row);
[[nodiscard]] bool DecodeMatches(const QString& mode, const DecodeFilter& filter);

// ---- VFO Favorites -------------------------------------------------------------------------------------------------------------------

[[nodiscard]] const std::vector<Column>& FavoriteColumns();   // slot, freq, mode, notes
[[nodiscard]] QString FormatFavoriteFrequency(double mhz);    // MHz with 6 decimals (3 for 11 m / CB on a whole kHz), empty for an unused slot
[[nodiscard]] QString FavoriteFrequencyText(const VfoFavoriteSlot& favorite);   // "from - to" for a scan range
[[nodiscard]] QStringList FavoriteCells(int slot, const VfoFavoriteSlot& favorite, const QString& modeName);

// ---- Shortwave stations (EiBi schedule) --------------------------------------------------------------------------------------------------

[[nodiscard]] const std::vector<Column>& SwlColumns();   // freq, station, lang, target, country, from, to
[[nodiscard]] QStringList SwlCells(const hl2::swl::EibiEntry& entry);   // one text per SwlColumns()
/// True when the entry's station, language (code or name), target area or country contains `text` (any case); empty text matches all.
[[nodiscard]] bool SwlMatchesText(const hl2::swl::EibiEntry& entry, const QString& text);

// ---- Column choice for a HUD list ---------------------------------------------------------------------------------------------------

/// The columns a HUD list shows when the user has not chosen (kind 6 decodes, 7 favourites, 8 DX spots, 14 shortwave stations).
[[nodiscard]] QStringList DefaultColumnIds(int kind);
[[nodiscard]] const std::vector<Column>& ColumnsForKind(int kind);
/// Indexes into ColumnsForKind(kind) for the wanted ids, in the order wanted; unknown ids are dropped, and an empty or all-unknown choice gives the defaults.
[[nodiscard]] std::vector<int> ResolveColumns(int kind, const QStringList& wantedIds);

// ---- HUD item kinds and on/off buttons ---------------------------------------------------------------------------------------------

// Kinds: 0 meter, 1 band buttons, 2 mode buttons, 3-5 graphic EQs, 6-8 and 14 lists, 9 on/off buttons, 10 TX spectrum, 11 rotator, 12 antenna switch, 13 amplifier, 14 shortwave station list, 15 live map, 16 beacon monitor, 17 FreeDV Reporter stations list, 18 voice keyer. Named so a new kind cannot be taken for a list or an EQ.
[[nodiscard]] bool IsKnownKind(int kind);   // 0-46; a saved item of any other kind is left out on load
[[nodiscard]] bool IsEqKind(int kind);
[[nodiscard]] bool IsListKind(int kind);
[[nodiscard]] bool IsViewKind(int kind);    // 29 camera, 30 YouTube chat, 31 PSK Reporter map, 32 Loupedeck CT layout, 33 TX meter board, 34 RX meter board, 35 digital decode board, 36 DX spot board, 37 PureSignal board, 38 live captions board, 39 round dial, 40 world clocks, 41 effect meters, 42 audio interface panel, 43 the Solo-style one, 47 DAB Radio
[[nodiscard]] QString WindowKindName(int kind);   // the name of a HUD that stands in for a window (kinds 22-31), else empty
[[nodiscard]] bool IsToggleKind(int kind);
[[nodiscard]] bool IsSpectrumKind(int kind);   // 10: the TX spectrum
[[nodiscard]] bool IsRotatorKind(int kind);   // 11: the rotator
[[nodiscard]] bool IsAntennaKind(int kind);   // 12: the antenna switch
[[nodiscard]] bool IsAmplifierKind(int kind);   // 13: the amplifier
[[nodiscard]] bool IsMapKind(int kind);   // 15: the live map
[[nodiscard]] bool IsBeaconKind(int kind);   // 16: the beacon monitor
[[nodiscard]] bool IsVoiceKeyerKind(int kind);   // 18: the voice keyer
[[nodiscard]] bool IsQslKind(int kind);   // 19: the QSL card slide show
[[nodiscard]] bool IsSstvKind(int kind);   // 20: the SSTV picture
[[nodiscard]] bool IsPureSignalKind(int kind);   // 21: the PureSignal state badge

struct Toggle {
    QString id;       // saved in the layout
    QString title;    // the button text
    bool rx1Only;     // the receiver panel has this box for RX1 only
};
[[nodiscard]] const std::vector<Toggle>& Toggles();
/// Indexes into Toggles() for the wanted ids, in the order wanted, for receiver rx (1 or 2): unknown ids and RX1-only ones on RX2 are dropped; an empty choice gives every toggle.
[[nodiscard]] std::vector<int> ResolveToggles(int rx, const QStringList& wantedIds);

} // namespace tabledata
} // namespace hl2::gui
