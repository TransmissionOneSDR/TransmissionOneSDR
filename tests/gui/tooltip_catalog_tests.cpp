#include <catch2/catch_test_macros.hpp>

#include <QHash>
#include <QString>

#include "tooltip_catalog.hpp"

namespace hl2::gui {
const QHash<QString, QString>& TooltipCatalogTable();
}

using namespace hl2::gui;

TEST_CASE("NormalizeTooltipKey ignores accelerators, trailing colons, spacing and case", "[gui][tooltips]") {
    REQUIRE(NormalizeTooltipKey("&Filter Width:") == "filter width");
    REQUIRE(NormalizeTooltipKey("  TX   Power :") == "tx power");
    REQUIRE(NormalizeTooltipKey("PTT && VOX") == "ptt vox");
    REQUIRE(NormalizeTooltipKey("Log QSO") == "log qso");
}

TEST_CASE("The tooltip catalogue describes the main controls", "[gui][tooltips]") {
    for (const char* key : {"Connect", "PTT", "TUNE", "TX Power", "Mic Gain", "Filter Width", "AGC Mode", "NR2", "NNR",
                            "Home location (Best DX, maps, globe, weather)", "Maidenhead locator", "Show Noise Floor",
                            "tab/PureSignal", "@SpectrumWidget", "@TxSpectrum"}) {
        INFO(key);
        REQUIRE_FALSE(CatalogTooltipForKey(key).isEmpty());
    }
    REQUIRE(CatalogTooltipForKey("no such control anywhere").isEmpty());
}

TEST_CASE("Every catalogue entry has a real sentence and no personal or leftover text", "[gui][tooltips]") {
    const auto& table = TooltipCatalogTable();
    REQUIRE(table.size() > 400);
    for (auto it = table.constBegin(); it != table.constEnd(); ++it) {
        INFO(it.key().toStdString());
        REQUIRE(it.key() == NormalizeTooltipKey(it.key())); // stored in normalised form
        REQUIRE(it.value().size() >= 12);
        REQUIRE(it.value().trimmed() == it.value());
        REQUIRE_FALSE(it.value().contains("NN-SDR", Qt::CaseInsensitive));
        REQUIRE_FALSE(it.value().contains("TODO", Qt::CaseInsensitive));
    }
}
