// Neon and Tron meter colours, 2026-12-16: new colours, changing at the same readings as the everyday ones.
#include <catch2/catch_test_macros.hpp>

#include "meter_gradients.hpp"
#include "meter_widget.hpp"

#include <cstdlib>
#include <map>

#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QString>

using namespace hl2::gui;

namespace {

void NeedApp() {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
}

// Puts the choices back however the test ends.
struct KeepChoices {
    std::map<MeterKind, QString> before;
    KeepChoices() {
        for (int k = 1; k <= static_cast<int>(MeterKind::Agc); ++k) before[static_cast<MeterKind>(k)] = MeterGradientChoice(static_cast<MeterKind>(k));
    }
    ~KeepChoices() {
        for (const auto& [kind, choice] : before) SetMeterGradientChoice(kind, choice);
    }
};

int Apart(const QColor& a, const QColor& b) { return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue()); }

const char* const kSets[] = {"neon", "neon-pink", "neon-lime", "tron"};

} // namespace

TEST_CASE("Neon and Tron meter colours recolour each reading", "[meter_colours]") {
    const KeepChoices keep;
    for (const char* set : kSets) {
        INFO(set);
        for (const auto& [kind, unused] : keep.before) {
            SetMeterGradientChoice(kind, QString());
            const QColor usualLow = MeterColorAt(kind, 0, 100, 0.0), usualHigh = MeterColorAt(kind, 0, 100, 1.0);
            SetMeterGradientChoice(kind, set);
            CHECK((MeterColorAt(kind, 0, 100, 0.0) != usualLow || MeterColorAt(kind, 0, 100, 1.0) != usualHigh));
        }
        // Good, caution and danger must stay easy to tell apart.
        SetMeterGradientChoice(MeterKind::Swr, set);
        const auto at = [](double swr) { return MeterColorAt(MeterKind::Swr, 1.0, 3.0, (swr - 1.0) / 2.0); };
        CHECK(Apart(at(1.2), at(1.9)) > 100);
        CHECK(Apart(at(1.9), at(2.5)) > 100);
    }
}

TEST_CASE("The Meter colours menu offers the neon and Tron sets", "[meter_colours]") {
    NeedApp();
    const KeepChoices keep;
    const auto find = [](QMenu* menu, const QString& text) -> QAction* {
        for (QAction* a : menu->actions())
            if (a->text() == text) return a;
        return nullptr;
    };
    const auto build = [&](QMenu& menu) {
        AddMeterColourMenu(menu, {MeterKind::Power, MeterKind::Swr});
        return menu.actions().front()->menu();
    };
    QMenu menu;
    QMenu* colours = build(menu);
    QAction* all = find(colours, "All Tron");
    REQUIRE(all);
    all->trigger();
    CHECK(MeterGradientChoice(MeterKind::Power) == "tron");
    CHECK(MeterGradientChoice(MeterKind::Swr) == "tron");

    QMenu again;
    QAction* swr = find(build(again), "SWR");
    REQUIRE(swr);
    QAction* ticked = find(swr->menu(), "Tron");
    REQUIRE(ticked);
    CHECK(ticked->isChecked());
    QAction* lime = find(swr->menu(), "Neon lime and orange");
    REQUIRE(lime);
    lime->trigger();
    CHECK(MeterGradientChoice(MeterKind::Swr) == "neon-lime");
    CHECK(MeterGradientChoice(MeterKind::Power) == "tron");
}

TEST_CASE("Neon and Tron work as the shared meters gradient", "[meter_colours]") {
    NeedApp();
    const QVariant preset = qApp->property("MeterGradientPreset"), id = qApp->property("MeterGradientSelectedId");
    qApp->setProperty("MeterGradientSelectedId", QString());
    const auto ends = [](const char* name) {
        qApp->setProperty("MeterGradientPreset", name);
        const QGradientStops stops = MeterWidget::CurrentMeterGradient(1).stops();
        return std::pair{stops.front().second, stops.back().second};
    };
    CHECK(ends("Neon") == std::pair{QColor("#39ff14"), QColor("#ff1744")});
    CHECK(ends("Tron") == std::pair{QColor("#18e7ff"), QColor("#ff2a1a")});
    qApp->setProperty("MeterGradientPreset", preset);
    qApp->setProperty("MeterGradientSelectedId", id);
}

TEST_CASE("Tron colours bring the glow and grid, and only Tron does", "[meter_colours]") {
    NeedApp();
    const KeepChoices keep;
    const QVariant preset = qApp->property("MeterGradientPreset"), id = qApp->property("MeterGradientSelectedId");
    qApp->setProperty("MeterGradientSelectedId", QString());
    qApp->setProperty("MeterGradientPreset", "Tron");

    for (const char* other : {"", "neon", "neon-pink", "neon-lime"}) {
        SetMeterGradientChoice(MeterKind::Swr, other);
        CHECK_FALSE(TronLook(MeterKind::Swr));
    }
    SetMeterGradientChoice(MeterKind::Swr, "tron");
    CHECK(TronLook(MeterKind::Swr));
    SetMeterGradientChoice(MeterKind::Swr, "shared");
    CHECK(TronLook(MeterKind::Swr));
    CHECK(TronLook(MeterKind::None));   // a meter with no kind always follows the shared gradient
    qApp->setProperty("MeterGradientPreset", "Neon");
    CHECK_FALSE(TronLook(MeterKind::Swr));
    CHECK_FALSE(TronLook(MeterKind::None));

    qApp->setProperty("MeterGradientPreset", preset);
    qApp->setProperty("MeterGradientSelectedId", id);
}
