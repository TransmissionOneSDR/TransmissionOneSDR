// The second NR3 / DFN tick boxes in Settings (2026-12-14) stay in step with the ones in the NR Group menu.
#include <QApplication>
#include <catch2/catch_test_macros.hpp>

#include "mirror_check.hpp"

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
}  // namespace

TEST_CASE("A mirrored tick box follows the original both ways", "[mirrorcheck]") {
    EnsureApp();
    QCheckBox source;
    source.setChecked(true);
    source.setEnabled(false);
    MirrorCheck mirror(&source, "NR3", nullptr);
    CHECK(mirror.isChecked());
    CHECK_FALSE(mirror.isEnabled());

    source.setEnabled(true);
    CHECK(mirror.isEnabled());
    source.setChecked(false);
    CHECK_FALSE(mirror.isChecked());
    mirror.click();
    CHECK(source.isChecked());
    source.setEnabled(false);
    CHECK_FALSE(mirror.isEnabled());
}

TEST_CASE("A mirrored tick box stays off when the original unticks itself", "[mirrorcheck]") {
    EnsureApp();
    QCheckBox source;
    // As DFN does when its file will not load. Connected before the mirror, as in the app.
    QObject::connect(&source, &QCheckBox::toggled, &source, [&source](bool on) {
        if (!on) return;
        source.setToolTip("Could not be started");
        source.setChecked(false);
    });
    MirrorCheck mirror(&source, "DFN", nullptr);
    mirror.click();
    CHECK_FALSE(source.isChecked());
    CHECK_FALSE(mirror.isChecked());
    CHECK(mirror.toolTip() == "Could not be started");
}
