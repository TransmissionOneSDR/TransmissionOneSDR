#include "hl2/wdsp/puresignal_control.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace hl2::wdsp {

FeedbackZone ClassifyFeedback(int level) {
    if (level <= 0) return FeedbackZone::None;
    if (level < kFeedbackLowBelow) return FeedbackZone::Low;
    if (level > kFeedbackHotAbove) return FeedbackZone::Hot;
    return FeedbackZone::Good;
}

const char* FeedbackZoneName(FeedbackZone zone) {
    switch (zone) {
    case FeedbackZone::None: return "no reading";
    case FeedbackZone::Low: return "low";
    case FeedbackZone::Good: return "good";
    case FeedbackZone::Hot: return "too high";
    }
    return "";
}

bool PureSignalAllowedInMode(const std::string& mode) {
    std::string m;
    for (char c : mode) m += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return !(m == "DIGU" || m == "DIGL" || m == "DRM" || m == "CWL" || m == "CWU" || m == "FM");
}

ArmBlock CheckArm(const ArmRequest& r) {
    if (!r.feedbackPathAvailable) return ArmBlock::FeedbackPathMissing;
    if (!r.radioConnected) return ArmBlock::NotConnected;
    if (!PureSignalAllowedInMode(r.mode)) return ArmBlock::DigitalMode;
    if (!r.dummyLoadConfirmed) return ArmBlock::DummyLoadNotConfirmed;
    if (r.transmitting) return ArmBlock::Transmitting;
    return ArmBlock::None;
}

const char* ArmBlockText(ArmBlock block) {
    switch (block) {
    case ArmBlock::None: return "PureSignal can be armed.";
    case ArmBlock::FeedbackPathMissing:
        return "PureSignal is not available yet: this program does not yet receive the transmitter's feedback signal, so a correction cannot be worked out.";
    case ArmBlock::NotConnected: return "Connect to the radio first.";
    case ArmBlock::DigitalMode: return "PureSignal stays off in DIGU, DIGL, DRM, CWL, CWU and FM. It can be armed again in another mode.";
    case ArmBlock::DummyLoadNotConfirmed: return "Tick \"dummy load connected\" first: the first calibration should be done into a dummy load.";
    case ArmBlock::Transmitting: return "Arm PureSignal while not transmitting.";
    }
    return "";
}

namespace {
bool ValidBand(int band) { return band >= 0 && band < PsAutoAttenuator::kBands; }

/// dB of extra attenuation that would bring this reading to the middle of the good zone.
int StepFor(int level) {
    if (level <= 0) return -PsAutoAttenuator::kMaxStepDb;
    if (level > 256) return PsAutoAttenuator::kMaxStepDb;
    const double middle = std::sqrt(static_cast<double>(kFeedbackLowBelow - 1) * kFeedbackHotAbove);
    const int db = static_cast<int>(std::lround(20.0 * std::log10(level / middle)));
    return std::clamp(db, -PsAutoAttenuator::kMaxStepDb, PsAutoAttenuator::kMaxStepDb);
}
}

int PsAutoAttenuator::Attenuation(int band) const { return ValidBand(band) ? _db[static_cast<size_t>(band)] : kMaxDb; }

void PsAutoAttenuator::SetAttenuation(int band, int db) {
    if (ValidBand(band)) _db[static_cast<size_t>(band)] = std::clamp(db, kMinDb, kMaxDb);
}

std::optional<int> PsAutoAttenuator::Update(int band, int feedbackLevel) {
    if (!ValidBand(band) || ClassifyFeedback(feedbackLevel) == FeedbackZone::Good) return std::nullopt;
    int& db = _db[static_cast<size_t>(band)];
    const int next = std::clamp(db + StepFor(feedbackLevel), kMinDb, kMaxDb);
    if (next == db) return std::nullopt;                       // already at the end of its range
    db = next;
    return db;
}

std::string PsAutoAttenuator::Serialize() const {
    std::ostringstream out;
    bool first = true;
    for (int band = 1; band < kBands; ++band) {
        if (_db[static_cast<size_t>(band)] == kMaxDb) continue;
        if (!first) out << ',';
        first = false;
        out << band << ':' << _db[static_cast<size_t>(band)];
    }
    return out.str();
}

void PsAutoAttenuator::Deserialize(const std::string& text) {
    _db.fill(kMaxDb);
    std::istringstream in(text);
    std::string item;
    while (std::getline(in, item, ',')) {
        const auto colon = item.find(':');
        if (colon == std::string::npos) continue;
        char* end = nullptr;
        const long band = std::strtol(item.c_str(), &end, 10);
        if (end != item.c_str() + colon) continue;
        const long db = std::strtol(item.c_str() + colon + 1, &end, 10);
        if (end == item.c_str() + colon + 1 || *end != '\0') continue;
        if (band > 0 && band < kBands && db >= kMinDb && db <= kMaxDb) _db[static_cast<size_t>(band)] = static_cast<int>(db);
    }
}

PsIndicator ClassifyIndicator(const PsIndicatorInput& in) {
    if (!in.armed) return PsIndicator::Off;
    if (in.paused) return PsIndicator::Paused;
    if (!in.transmitting) return PsIndicator::Ready;
    if (in.severeOverdrive) return PsIndicator::Overdrive;
    if (!in.correctionApplied) return PsIndicator::Learning;
    return ClassifyFeedback(in.feedbackLevel) == FeedbackZone::Good ? PsIndicator::Working : PsIndicator::NeedsAdjust;
}

const char* IndicatorText(PsIndicator state) {
    switch (state) {
        case PsIndicator::Off: return "PureSignal off";
        case PsIndicator::Ready: return "PureSignal ready";
        case PsIndicator::Learning: return "PureSignal learning";
        case PsIndicator::Working: return "PureSignal corrected";
        case PsIndicator::NeedsAdjust: return "PureSignal adjusting";
        case PsIndicator::Overdrive: return "PureSignal OVER-DRIVE";
        case PsIndicator::Paused: return "PureSignal paused";
    }
    return "";
}

const char* IndicatorExplanation(PsIndicator state) {
    switch (state) {
        case PsIndicator::Off: return "PureSignal is switched off (open the PureSignal panel from the View menu).";
        case PsIndicator::Ready: return "PureSignal is on and waiting for you to transmit.";
        case PsIndicator::Learning: return "Transmitting: PureSignal is measuring your signal and has not yet learned the correction.";
        case PsIndicator::Working: return "The correction is applied and the feedback level is in the good zone: PureSignal is working.";
        case PsIndicator::NeedsAdjust: return "The correction is applied but the feedback level is outside the good zone; the automatic level adjustment is moving it back.";
        case PsIndicator::Overdrive: return "WARNING: PureSignal reports probable severe over-drive. Lower your drive level.";
        case PsIndicator::Paused: return "The correction is paused for the spectrum comparison (PureSignal panel).";
    }
    return "";
}

} // namespace hl2::wdsp
