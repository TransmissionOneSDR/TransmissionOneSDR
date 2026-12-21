// View > Loupedeck CT Layout (2026-11-30). The profile below is made up, in the shape the Loupedeck software saves.
#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <catch2/catch_test_macros.hpp>

#include "loupedeck_layout_window.hpp"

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

struct ThrowawaySettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawaySettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("ct-layout");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawaySettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};

const char* const kProfile = R"json({
 "displayName": "Radio", "deviceType": "Loupedeck20",
 "macroCommands": [
   {"name": "B160", "displayName": "160 METERS", "actions": ["$@Generic___@MidiCCToggle___0_3_127_127"]},
   {"name": "MUTE", "displayName": "MUTE", "actions": ["$@Generic___@MidiNoteToggle___0_9_127_127"]},
   {"name": "TX",   "displayName": "TX",   "actions": ["x___a___1", "x___b___2"]}
 ],
 "macroAdjustments": [
   {"name": "VOL", "displayName": "VFO VOLUME A", "actionsLeft": ["$@Generic___@MidiCCDecrement___1_14_127"], "actionsRight": ["$@Generic___@MidiCCIncrement___1_14_127"]}
 ],
 "profileActions": {"name": "$@Generic___@ProfileAction___ABC", "displayName": "VFO"},
 "layout": {
   "layoutModes": [{
     "homeWorkspaceName": "W1",
     "workspaces": [{"name": "W1", "touchPageNames": ["T1", "T2"], "encoderPageNames": ["E1"], "wheelPageNames": ["H2", "H1"]}],
     "touchPages": [
       {"name": "T2", "displayName": "Modes", "controls": [{"pressAction": "$@Generic___@Paste___my secret text"}, {"pressAction": "$@Generic___@ExecuteApplication___https://example.com/?key=abc123"}]},
       {"name": "T1", "displayName": "Bands", "controls": [{"pressAction": "$@Generic___@Macro___B160"}, {"pressAction": null}, {"pressAction": ""}, {"pressAction": "$@Generic___@Macro___GONE"}]}
     ],
     "encoderPages": [{"name": "E1", "displayName": "Knobs 1", "controls": [{"rotateAction": "$@Generic___@MacroAdjustment___VOL", "pressAction": "$@Generic___@Macro___MUTE"}]}],
     "wheelPages": [
       {"name": "H1", "displayName": "T1 Rotator", "templateName": "T1Dial___RotatorWheelTool", "parameters": {}},
       {"name": "H2", "displayName": "Clock", "templateName": "WheelToolAnalogClock", "parameters": {"adjustment": "$@Generic___@ProfileAction___ABC", "actions": "$@Generic___@None"}}
     ]
   }],
   "roundPage": {"controls": [{"pressAction": "$@Generic___@ChangeTouchPage___System|W1|T1"}, {"pressAction": "$@Generic___@ChangeTouchPage___System|W1|T2"}]},
   "squarePage": {"controls": [{},{},{},{},{},{},{},{},{},{},{"pressAction": ""},{"pressAction": "$@Generic___@Macro___TX"}]}
 }
})json";

QString WriteProfile(const QString& folder, const QByteArray& text) {
    const QString where = folder + "/@_defaultwin/Profiles/AAAA";
    QDir().mkpath(where);
    QFile file(where + "/ProfileInfo.json");
    if (file.open(QIODevice::WriteOnly)) file.write(text);
    return file.fileName();
}
}  // namespace

TEST_CASE("A Loupedeck CT profile is read control by control", "[ctlayout]") {
    const auto parsed = ParseCtProfile(QByteArray("\xEF\xBB\xBF") + kProfile);
    REQUIRE(parsed);
    CHECK(parsed->profileName == "Radio");
    REQUIRE(parsed->touchPages.size() == 2);
    CHECK(parsed->touchPages[0].name == "Bands");   // the workspace's order, not the file's
    CHECK(parsed->touchPages[0].buttons[0].name == "160 METERS");
    CHECK(parsed->touchPages[0].buttons[0].detail == "MIDI CC 3");
    CHECK_FALSE(parsed->touchPages[0].buttons[1].Assigned());
    CHECK_FALSE(parsed->touchPages[0].buttons[2].Assigned());
    CHECK(parsed->touchPages[0].buttons[3].name == "Macro");   // a macro the file no longer describes
    REQUIRE(parsed->knobPages.size() == 1);
    CHECK(parsed->knobPages[0].knobs[0].turn.name == "VFO VOLUME A");
    CHECK(parsed->knobPages[0].knobs[0].turn.detail == "MIDI CC 14");
    CHECK(parsed->knobPages[0].knobs[0].press.detail == "MIDI note 9");
    REQUIRE(parsed->wheelPages.size() == 2);
    CHECK(parsed->wheelPages[0].name == "Clock");
    CHECK(parsed->wheelPages[0].turn.name == "VFO");
    CHECK_FALSE(parsed->wheelPages[0].press.Assigned());
    CHECK(parsed->wheelPages[1].screen == "T1 rotator screen");
    CHECK(parsed->roundButtons[1].name == "Modes");
    CHECK(parsed->roundButtons[1].touchPage == 1);
    CHECK_FALSE(parsed->roundButtons[2].Assigned());
    CHECK(parsed->squareButtons[11].name == "TX");
    CHECK(parsed->squareButtons[11].detail == "macro of 2 steps");
}

TEST_CASE("What other actions contain is never shown", "[ctlayout]") {
    const auto parsed = ParseCtProfile(kProfile);
    REQUIRE(parsed);
    const auto& modes = parsed->touchPages[1].buttons;
    CHECK(modes[0].name == "Paste");
    CHECK(modes[0].detail.isEmpty());
    CHECK(modes[1].name == "Open a program or web page");
    for (const auto& button : modes) {
        CHECK_FALSE((button.name + button.detail).contains("secret"));
        CHECK_FALSE((button.name + button.detail).contains("abc123"));
    }
}

TEST_CASE("Files that are not CT profiles are refused", "[ctlayout]") {
    CHECK_FALSE(ParseCtProfile(""));
    CHECK_FALSE(ParseCtProfile("not json"));
    CHECK_FALSE(ParseCtProfile("[1,2]"));
    CHECK_FALSE(ParseCtProfile(R"({"deviceType":"Loupedeck60","layout":{"layoutModes":[{}]}})"));
    CHECK_FALSE(ParseCtProfile(R"({"deviceType":"Loupedeck20"})"));
    CHECK(ParseCtProfile(R"({"deviceType":"Loupedeck20","layout":{"layoutModes":[{"touchPages":5}]}})"));   // odd but harmless
}

TEST_CASE("The layout window draws the profile, changes page and follows saves", "[ctlayout]") {
    EnsureApp();
    ThrowawaySettings settings;
    QTemporaryDir folder;
    const QString path = WriteProfile(folder.path(), kProfile);
    REQUIRE(FindCtProfiles(folder.path()).size() == 1);
    LoupedeckLayoutWindow window(folder.path());
    const auto texts = [&] {
        QStringList all;
        for (const auto& spot : window.Drawing()->Spots()) all << spot.text;
        return all.join('|');
    };
    CHECK(window.Drawing()->Spots().size() == 6 + 12 + 8 + 12 + 1);
    CHECK(texts().contains("160 METERS"));
    CHECK(texts().contains("VFO VOLUME A\npress: MUTE"));
    CHECK(texts().contains("turn: VFO"));
    window.Drawing()->touchPageClicked(1);   // what clicking round button 2 does
    CHECK(window.Drawing()->TouchPage() == 1);
    CHECK_FALSE(texts().contains("160 METERS"));

    QByteArray changed(kProfile);
    changed.replace("VFO VOLUME A", "SPEAKER");
    WriteProfile(folder.path(), changed);
    QFile file(path);
    REQUIRE(file.open(QIODevice::ReadWrite));
    file.setFileTime(QDateTime::currentDateTime().addSecs(5), QFileDevice::FileModificationTime);
    file.close();
    window.CheckForChanges();
    CHECK(texts().contains("SPEAKER"));
    CHECK(window.Drawing()->TouchPage() == 1);   // stays on the page that was chosen
}

TEST_CASE("A MIDI message is matched to its control by channel, kind and number", "[ctlayout]") {
    const auto layout = ParseCtProfile(kProfile);
    REQUIRE(layout);
    const auto band = FindCtMidi(*layout, {0, false, 3}, 0, 0, 0);
    REQUIRE(band);
    CHECK(band->area == CtUse::Area::Touch);
    CHECK(band->page == 0);
    CHECK(band->index == 0);
    CHECK(band->name == "160 METERS");
    CHECK(FindCtMidi(*layout, {0, false, 3}, 1, 0, 0)->page == 0);   // found though another page is shown
    const auto turn = FindCtMidi(*layout, {1, false, 14}, 0, 0, 0);
    REQUIRE(turn);
    CHECK(turn->where == "Left knob 1 turn");
    CHECK_FALSE(turn->press);
    const auto press = FindCtMidi(*layout, {0, true, 9}, 0, 0, 0);
    REQUIRE(press);
    CHECK(press->where == "Left knob 1 press");
    CHECK_FALSE(FindCtMidi(*layout, {1, false, 3}, 0, 0, 0));   // wrong channel
    CHECK_FALSE(FindCtMidi(*layout, {0, true, 3}, 0, 0, 0));    // a note is not a control change
    CHECK_FALSE(FindCtMidi(*layout, {0, false, 99}, 0, 0, 0));
}

TEST_CASE("The layout window lights the control that is used and turns to its page", "[ctlayout]") {
    EnsureApp();
    ThrowawaySettings settings;
    QTemporaryDir folder;
    WriteProfile(folder.path(), kProfile);
    LoupedeckLayoutWindow window(folder.path());
    CHECK(window.LastUsedText().contains("Nothing heard"));
    window.Drawing()->touchPageClicked(1);
    REQUIRE(window.Drawing()->TouchPage() == 1);
    window.MidiHeard(0xB0, 3, 127);   // 160 METERS, on the other touch page
    CHECK(window.Drawing()->TouchPage() == 0);
    CHECK(window.Drawing()->IsLit(6));
    CHECK(window.LastUsedText().contains("160 METERS"));
    window.MidiHeard(0xB1, 14, 1);    // the first knob
    CHECK(window.Drawing()->IsLit(0));
    CHECK(window.Drawing()->IsLit(6));
    const QString before = window.LastUsedText();
    window.MidiHeard(0x80, 9, 0);     // a button being let go
    window.MidiHeard(0x90, 9, 0);
    window.MidiHeard(0xE0, 1, 2);     // pitch bend: not matched
    CHECK(window.LastUsedText() == before);
    window.MidiHeard(0xB5, 77, 127);
    CHECK(window.LastUsedText().contains("channel 6"));
    CHECK(window.LastUsedText().contains("nothing in this profile"));
    window.Drawing()->Light(3, 0);    // a light that has run out
    CHECK_FALSE(window.Drawing()->IsLit(3));
}

TEST_CASE("The layout window shows the CT's live dial screen and follows it", "[ctlayout]") {
    EnsureApp();
    ThrowawaySettings settings;
    QTemporaryDir folder;
    WriteProfile(folder.path(), kProfile);
    LoupedeckLayoutWindow window(folder.path());
    CtLayoutWidget* drawing = window.Drawing();
    REQUIRE(drawing->WheelPage() == 0);   // the clock
    CHECK_FALSE(drawing->ShowingLiveDial());
    DialFace face;
    face.header = "ROTATOR DEMO";
    face.main = "225";
    face.compass = true;
    face.azimuthDeg = 225;
    window.LiveDial("T1 rotator screen", face);
    CHECK(drawing->WheelPage() == 1);
    CHECK(drawing->ShowingLiveDial());
    CHECK(drawing->LiveDialFace() == face);
    CHECK_FALSE(window.grab().isNull());
    QComboBox* dialBox = nullptr;
    for (QComboBox* box : window.findChildren<QComboBox*>()) {
        if (box->accessibleName() == "Dial") dialBox = box;
    }
    REQUIRE(dialBox);
    dialBox->setCurrentIndex(0);         // the operator looks at another page...
    face.azimuthDeg = 230;
    window.LiveDial("T1 rotator screen", face);
    CHECK(drawing->WheelPage() == 0);    // ...and is not pulled back while the CT stays where it is
    CHECK_FALSE(drawing->ShowingLiveDial());
    window.LiveDial({}, {});
    window.LiveDial("T1 rotator screen", face);
    CHECK(drawing->WheelPage() == 1);
    window.LiveDial({}, {});
    CHECK_FALSE(drawing->ShowingLiveDial());
    window.LiveDial("a screen that is not in the profile", face);
    CHECK(drawing->WheelPage() == 1);
}

TEST_CASE("The HUD copy follows the layout window: pages, lights and the live dial, without a filled body", "[ctlayout]") {
    EnsureApp();
    ThrowawaySettings settings;
    QTemporaryDir folder;
    WriteProfile(folder.path(), kProfile);
    LoupedeckLayoutWindow window(folder.path());
    CtLayoutWidget hud;
    hud.SetSeeThrough(true);
    hud.resize(640, 640);
    hud.Mirror(*window.Drawing());
    CHECK(hud.Spots().size() == window.Drawing()->Spots().size());
    const auto cornerAlpha = [&] {
        QImage image(640, 640, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        hud.render(&image, {}, {}, QWidget::DrawChildren);
        return qAlpha(image.pixel(320, 305));   // inside the body, between the screen and the round buttons
    };
    CHECK(cornerAlpha() == 0);

    window.SelectTouchPage(1);
    window.MidiHeard(0xB0, 3, 127);   // 160 METERS: back to touch page 1, and lit
    hud.Mirror(*window.Drawing());
    CHECK(hud.TouchPage() == 0);
    CHECK(hud.IsLit(6));
    DialFace face;
    face.header = "RX1";
    face.main = "14.074.000";
    window.LiveDial("T1 rotator screen", face);
    hud.Mirror(*window.Drawing());
    CHECK(hud.WheelPage() == 1);
    CHECK(hud.ShowingLiveDial());
    CHECK(hud.LiveDialFace() == face);
    window.SelectTouchPage(99);       // out of range: nothing happens
    CHECK(window.Drawing()->TouchPage() == 0);
}
TEST_CASE("The CT's own button colours and labels are read from the icon files and drawn", "[ctlayout]") {
    CtControl control;
    ApplyCtIcon(R"({"backgroundColor":4278255360,"items":[
        {"itemType":"Image","isVisible":false,"text":"no"},
        {"itemType":"Text","isVisible":false,"text":"hidden","textColor":1},
        {"itemType":"Text","isVisible":true,"text":"160","textColor":4278190335}]})", control);
    CHECK(control.backColor == 0xFF00FF00u);
    CHECK(control.textColor == 0xFF0000FFu);
    CHECK(control.iconText == "160");
    CtControl untouched;
    ApplyCtIcon("not json", untouched);
    ApplyCtIcon(R"({"items":[]})", untouched);
    ApplyCtIcon(R"({"backgroundColor":-5})", untouched);
    CHECK(untouched.backColor == 0u);

    EnsureApp();
    ThrowawaySettings settings;
    QTemporaryDir folder;
    const QString profile = WriteProfile(folder.path(), kProfile);
    const QString icons = QFileInfo(profile).path() + "/ActionIcons";
    QDir().mkpath(icons);
    const auto write = [&](const QString& name, const char* text) {
        QFile file(icons + "/" + name);
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write(text);
    };
    write("$@Generic___@Macro___B160.ict", R"({"backgroundColor":4278255360,"items":[{"itemType":"Text","text":"160","textColor":4278190335}]})");
    write("$@Generic___@ChangeTouchPage___System%7CW1%7CT2.ict", R"({"backgroundColor":4294901760,"items":[]})");
    LoupedeckLayoutWindow window(folder.path());
    const auto spots = window.Drawing()->Spots();
    CHECK(spots[6].iconText == "160");
    CHECK(spots[6].backColor == 0xFF00FF00u);
    CHECK(spots[19].backColor == 0xFFFF0000u);   // round button 2

    CtLayoutWidget copy;   // on its own, so it stays exactly the size of the drawing
    copy.Mirror(*window.Drawing());
    copy.resize(640, 640);
    QImage image(640, 640, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::black);
    copy.render(&image);
    CHECK(image.pixelColor(176, 40) == QColor(0, 255, 0));   // inside the first touch button, clear of its label
}
TEST_CASE("The layout window copes with there being no profile", "[ctlayout]") {
    EnsureApp();
    ThrowawaySettings settings;
    QTemporaryDir empty;
    LoupedeckLayoutWindow window(empty.path());
    CHECK(window.Drawing()->Spots().empty());
    window.CheckForChanges();
    window.Rescan();
    window.MidiHeard(0xB0, 3, 127);
}

// Draws the profile in the folder named by HL2_CT_PROFILES into HL2_CT_PREVIEW, to check the look without opening the program.
TEST_CASE("Loupedeck layout preview picture", "[ctlayout]") {
    const QString from = qEnvironmentVariable("HL2_CT_PROFILES");
    const QString to = qEnvironmentVariable("HL2_CT_PREVIEW");
    if (from.isEmpty() || to.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;
    LoupedeckLayoutWindow window(from);
    window.resize(800, 920);
    CHECK(window.grab().save(to + "/ct_layout.png"));
}
