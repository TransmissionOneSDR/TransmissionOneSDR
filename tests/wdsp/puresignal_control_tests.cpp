#include <catch2/catch_test_macros.hpp>

#include "hl2/wdsp/puresignal_control.hpp"

using namespace hl2::wdsp;

TEST_CASE("Feedback levels fall into low, good and hot zones", "[puresignal]") {
    CHECK(ClassifyFeedback(0) == FeedbackZone::None);
    CHECK(ClassifyFeedback(-5) == FeedbackZone::None);
    CHECK(ClassifyFeedback(1) == FeedbackZone::Low);
    CHECK(ClassifyFeedback(128) == FeedbackZone::Low);
    CHECK(ClassifyFeedback(129) == FeedbackZone::Good);
    CHECK(ClassifyFeedback(181) == FeedbackZone::Good);
    CHECK(ClassifyFeedback(182) == FeedbackZone::Hot);
    CHECK(ClassifyFeedback(256) == FeedbackZone::Hot);
}

TEST_CASE("PureSignal is held off in digital, DRM, CW and FM modes only", "[puresignal]") {
    for (const char* m : {"DIGU", "digl", "Drm", "CWL", "cwu", "FM"}) CHECK_FALSE(PureSignalAllowedInMode(m));
    for (const char* m : {"USB", "lsb", "AM", "SAM", "DSB", ""}) CHECK(PureSignalAllowedInMode(m));
}

TEST_CASE("Arming is refused, in order, until everything is in place", "[puresignal]") {
    ArmRequest r;
    CHECK(CheckArm(r) == ArmBlock::FeedbackPathMissing);   // this app has no feedback path yet: it can never arm today
    r.feedbackPathAvailable = true;
    CHECK(CheckArm(r) == ArmBlock::NotConnected);
    r.radioConnected = true;
    r.mode = "DIGU";
    CHECK(CheckArm(r) == ArmBlock::DigitalMode);
    r.mode = "USB";
    CHECK(CheckArm(r) == ArmBlock::DummyLoadNotConfirmed);
    r.dummyLoadConfirmed = true;
    r.transmitting = true;
    CHECK(CheckArm(r) == ArmBlock::Transmitting);
    r.transmitting = false;
    CHECK(CheckArm(r) == ArmBlock::None);
    for (auto b : {ArmBlock::None, ArmBlock::FeedbackPathMissing, ArmBlock::NotConnected, ArmBlock::DigitalMode, ArmBlock::DummyLoadNotConfirmed, ArmBlock::Transmitting})
        CHECK(std::string(ArmBlockText(b)).size() > 10);
}

TEST_CASE("Auto attenuation jumps towards the good zone from one reading, per band", "[puresignal]") {
    PsAutoAttenuator a;
    CHECK(a.Attenuation(5) == 31);          // nothing remembered: full attenuation
    CHECK(a.Update(5, 0) == 21);            // nothing measurable: the biggest step
    CHECK(a.Update(5, 76) == 15);           // half of what is wanted: 6 dB
    CHECK_FALSE(a.Update(5, 150));          // good: held
    CHECK_FALSE(a.Update(5, 129));
    CHECK_FALSE(a.Update(5, 181));
    CHECK(a.Update(5, 128) == 13);
    CHECK(a.Update(5, 182) == 15);
    CHECK(a.Update(5, 300) == 25);
    CHECK(a.Attenuation(6) == 31);          // another band is untouched
    CHECK_FALSE(a.Update(99, 200));
    CHECK(a.Update(0, 1) == 21);            // an unknown band still adjusts
    CHECK(a.Serialize() == "5:25");         // but is not saved
}

TEST_CASE("Auto attenuation never leaves the radio's range", "[puresignal]") {
    PsAutoAttenuator a;
    a.SetAttenuation(2, 31);
    CHECK_FALSE(a.Update(2, 250));          // already at the top: stays
    CHECK(a.Attenuation(2) == 31);
    a.SetAttenuation(2, -28);
    CHECK_FALSE(a.Update(2, 10));
    CHECK(a.Attenuation(2) == -28);
    a.SetAttenuation(2, 500);
    CHECK(a.Attenuation(2) == 31);
    a.SetAttenuation(2, -500);
    CHECK(a.Attenuation(2) == -28);
}

TEST_CASE("Attenuations are saved and read back, and bad text is ignored", "[puresignal]") {
    PsAutoAttenuator a;
    a.SetAttenuation(1, 4);
    a.SetAttenuation(7, -12);
    const std::string text = a.Serialize();
    PsAutoAttenuator b;
    b.SetAttenuation(3, 9);   // replaced by the load
    b.Deserialize(text);
    CHECK(b.Attenuation(1) == 4);
    CHECK(b.Attenuation(7) == -12);
    CHECK(b.Attenuation(3) == 31);
    b.Deserialize("garbage,1:x,99:3,2:40,:5,4:7,5:-3junk");
    CHECK(b.Attenuation(4) == 7);          // the one good item
    CHECK(b.Attenuation(1) == 31);
    CHECK(b.Serialize() == "4:7");
    b.Deserialize("");
    CHECK(b.Serialize().empty());
}

TEST_CASE("Only solution-check value 2 counts as severe over-drive", "[puresignal]") {
    CHECK(IsSevereOverdrive(2));
    for (int v : {0, 1, 3, -1, 15}) CHECK_FALSE(IsSevereOverdrive(v));
    CHECK(std::string(kOverdriveWarning).find("OVER-DRIVE") != std::string::npos);
}

TEST_CASE("PureSignal indicator: one state for each situation", "[puresignal][indicator]") {
    using namespace hl2::wdsp;
    PsIndicatorInput in;
    CHECK(ClassifyIndicator(in) == PsIndicator::Off);
    in.armed = true;
    CHECK(ClassifyIndicator(in) == PsIndicator::Ready);
    in.transmitting = true;
    CHECK(ClassifyIndicator(in) == PsIndicator::Learning);
    in.correctionApplied = true;
    in.feedbackLevel = 150;
    CHECK(ClassifyIndicator(in) == PsIndicator::Working);
    in.feedbackLevel = 300;
    CHECK(ClassifyIndicator(in) == PsIndicator::NeedsAdjust);
    in.feedbackLevel = 100;
    CHECK(ClassifyIndicator(in) == PsIndicator::NeedsAdjust);
    in.feedbackLevel = 150;
    in.severeOverdrive = true;
    CHECK(ClassifyIndicator(in) == PsIndicator::Overdrive);
    in.severeOverdrive = false;
    in.paused = true;
    CHECK(ClassifyIndicator(in) == PsIndicator::Paused);   // a pause wins while transmitting
    in.armed = false;
    CHECK(ClassifyIndicator(in) == PsIndicator::Off);      // and nothing shows when PureSignal is off
    CHECK(std::string(IndicatorText(PsIndicator::Working)) == "PureSignal corrected");
}
