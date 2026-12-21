#include <catch2/catch_test_macros.hpp>

#include <QApplication>

#include "rx_offset_buttons.hpp"

#include <memory>

namespace {
QApplication& App() {
    static int argc = 1;
    static char name[] = "t";
    static char* argv[] = {name, nullptr};
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance())) return *app;
    static QApplication app(argc, argv);
    return app;
}

QPushButton* Button(QWidget* box, const char* name) {
    for (auto* button : box->findChildren<QPushButton*>())
        if (button->accessibleName() == QLatin1String(name)) return button;
    return nullptr;
}
} // namespace

TEST_CASE("the RIT and IF Shift buttons drive the real controls and light while in use", "[widgets][offset]") {
    App();
    QCheckBox rit;
    QSlider ritOffset, shift;
    ritOffset.setRange(-9999, 9999);
    shift.setRange(-2000, 2000);
    std::unique_ptr<QWidget> box(hl2::gui::MakeRxOffsetButtons(nullptr, &rit, &ritOffset, &shift));
    QPushButton* ritButton = Button(box.get(), "RIT");
    QPushButton* shiftButton = Button(box.get(), "IF Shift");
    REQUIRE(ritButton);
    REQUIRE(shiftButton);
    CHECK_FALSE(ritButton->isChecked());
    CHECK_FALSE(shiftButton->isChecked());

    QWidget* shiftPanel = shiftButton->menu();
    shiftPanel->findChild<QSlider*>("offsetSlider")->setValue(-150);
    CHECK(shift.value() == -150);
    CHECK(shiftButton->isChecked());
    shiftPanel->findChild<QPushButton*>("offsetZero")->click();
    CHECK(shift.value() == 0);
    CHECK_FALSE(shiftButton->isChecked());

    QWidget* ritPanel = ritButton->menu();
    CHECK_FALSE(ritPanel->findChild<QSlider*>("offsetSlider")->isEnabled()); // nothing to set until RIT is on
    ritPanel->findChild<QCheckBox*>("offsetOn")->setChecked(true);
    CHECK(rit.isChecked());
    CHECK(ritButton->isChecked());
    ritPanel->findChild<QSlider*>("offsetSlider")->setValue(120);
    CHECK(ritOffset.value() == 120);
    rit.setChecked(false); // switched off somewhere else (Settings, MIDI)
    CHECK_FALSE(ritButton->isChecked());
    CHECK_FALSE(ritPanel->findChild<QCheckBox*>("offsetOn")->isChecked());
}

TEST_CASE("the RIT button stays off when the program refuses RIT", "[widgets][offset]") {
    App();
    QCheckBox rit;
    QSlider ritOffset, shift;
    // What MainWindow does while Split is on: untick again without a signal.
    QObject::connect(&rit, &QCheckBox::toggled, &rit, [&rit] {
        const QSignalBlocker block(&rit);
        rit.setChecked(false);
    });
    std::unique_ptr<QWidget> box(hl2::gui::MakeRxOffsetButtons(nullptr, &rit, &ritOffset, &shift));
    QPushButton* button = Button(box.get(), "RIT");
    auto* on = button->menu()->findChild<QCheckBox*>("offsetOn");
    on->setChecked(true);
    CHECK_FALSE(on->isChecked());
    CHECK_FALSE(button->isChecked());
}
