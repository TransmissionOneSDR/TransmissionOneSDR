#include "hl2/audio/tx_mic_explain.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

namespace hl2::audio {

namespace {

std::string Fmt(const char* pattern, ...) {
    char buf[640];
    va_list args;
    va_start(args, pattern);
    std::vsnprintf(buf, sizeof buf, pattern, args);
    va_end(args);
    return buf;
}

} // namespace

MicWizardExplanations ExplainMicWizardResult(const TxMicAnalysisResult& recording, const TxMicCurrentSettings& current,
                                             const TxMicSuggestedSettings& suggested) {
    MicWizardExplanations out;

    // Mic gain: how loud your voice goes into the radio.
    const double gainDelta = suggested.micGainDb - current.micGainDb;
    if (std::fabs(gainDelta) < 0.5) {
        out.micGain = "Mic gain is how loud your voice goes into the radio. Yours is already about right: your loudest words sit just below "
                      "the point where the sound would distort.";
    } else {
        out.micGain = Fmt("Mic gain is how loud your voice goes into the radio. In your recording the loudest words reached %.0f dBFS "
                          "(0 is where the sound distorts), so the wizard suggests turning it %s by %.1f dB to put them just below that point.",
                          recording.peakDbfs, gainDelta > 0 ? "up" : "down", std::fabs(gainDelta));
    }

    // Leveler.
    if (suggested.suggestLevelerEnabled) {
        out.leveler = Fmt("The leveler quietly evens out loud and soft words, so you stay steady when you lean toward or away from the "
                          "microphone. Your level varied by about %.0f dB between loud and soft words, so it is suggested: on, with up to %.1f dB of lift.",
                          suggested.speechLevelSpreadDb, suggested.levelerTopDb);
    } else if (suggested.speechLevelSpreadDb > 0.0) {
        out.leveler = Fmt("The leveler evens out loud and soft words. Your level only varied by about %.0f dB, which is already steady, so it is not needed.",
                          suggested.speechLevelSpreadDb);
    } else {
        out.leveler = "The leveler evens out loud and soft words. Your recording was already steady, so it is not needed.";
    }

    // CFC.
    if (suggested.suggestCfcEnabled) {
        out.cfc = Fmt("CFC (continuous frequency compressor) tightens the loudness of different parts of your voice separately, which "
                      "makes speech punchier and easier to copy in noise. Suggested: on. Your recording's peaks are %.0f dB above its "
                      "average, and the strength is scaled to match.",
                      recording.crestFactorDb);
    } else {
        out.cfc = suggested.postLevelerCrestDb > 0.0
                      ? Fmt("CFC (continuous frequency compressor) tightens the loudness of different parts of your voice. Suggested: off: your peaks are "
                            "only %.0f dB above the average, so it would add little.",
                            suggested.postLevelerCrestDb)
                      : std::string("CFC (continuous frequency compressor) tightens the loudness of different parts of your voice. Suggested: off, because "
                                    "it would not help much with your voice.");
    }

    // De-esser.
    if (suggested.suggestDeEsser) {
        out.deEsser = Fmt("The de-esser softens harsh 's' and 'sh' sounds. Suggested: on. Your 's' sounds stand out strongly in the top of your voice (%.0f dB above the rest), which can sound sharp on the air; it starts working at %.0f dB.",
                          suggested.sibilanceExcessDb, suggested.deEsserThresholdDb);
    } else {
        out.deEsser = "The de-esser softens harsh 's' and 'sh' sounds. Suggested: off - your 's' sounds are not harsh.";
    }

    // Compressor + ALC.
    if (suggested.suggestCompressorEnabled) {
        out.compressor = Fmt("The compressor raises your average (talk) power without raising the peaks, so you sound stronger on the "
                             "air. Suggested: on, %.1f dB. The ALC maximum gain (%.1f dB) lifts quiet peaks and stops the radio overloading.",
                             suggested.compressorGainDb, suggested.alcMaxGainDb);
    } else {
        out.compressor = Fmt("The compressor raises your average (talk) power. Your peaks and average are already close together, so "
                             "it would add little; suggested: off. The ALC maximum gain (%.1f dB) lifts quiet peaks and stops the radio overloading.",
                             suggested.alcMaxGainDb);
    }

    // Noise gate.
    if (suggested.suggestDexpEnabled) {
        if (suggested.rawNoiseRmsDbfs > -99.0) {
            out.dexp = Fmt("The noise gate closes the microphone between words. Your room noise measured about %.0f dBFS, enough to "
                           "hear between words, so a gate is suggested (it opens above a level of %.3f).",
                           suggested.rawNoiseRmsDbfs, suggested.dexpAttackThreshold);
        } else {
            out.dexp = Fmt("The noise gate closes the microphone between words. The wizard suggests it (opening above a level of "
                           "%.3f) because your room noise is audible between words.",
                           suggested.dexpAttackThreshold);
        }
    } else {
        out.dexp = "The noise gate closes the microphone between words. Your room is quiet enough that you do not need one.";
    }

    // Noise reduction.
    if (suggested.suggestNoiseReduction) {
        out.noiseReduction = Fmt("Noise reduction takes the room noise out of your voice itself, not just between words, using the noise the wizard "
                                 "just listened to. Suggested: on, turning the noise down by up to %.0f dB. It adds about 5 ms of delay.",
                                 suggested.noiseReductionDepthDb);
    } else if (!suggested.noiseProfilePower.empty()) {
        out.noiseReduction = "Noise reduction takes room noise out of your voice. Your room is quiet enough that it is not needed.";
    } else {
        out.noiseReduction = "Noise reduction needs the background-noise step. It was not available this time, so nothing is suggested.";
    }

    // Equaliser.
    double biggest = 0.0;
    for (size_t i = 0; i < suggested.eqBandGainsDb.size() && i < current.eqBandGainsDb.size(); ++i) {
        biggest = std::max(biggest, std::fabs(suggested.eqBandGainsDb[i] - current.eqBandGainsDb[i]));
    }
    if (biggest < 0.5) {
        out.eq = "The equaliser balances bass, middle and treble. Your voice is already well balanced, so no change is suggested.";
    } else {
        out.eq = Fmt("The equaliser balances bass, middle and treble. The curve below nudges the bands where your voice was too strong "
                     "or too weak toward an even sound; the biggest change is %.1f dB.",
                     biggest);
    }

    if (suggested.rumbleDetected) {
        out.eq += " Your recording has a lot of rumble below 100 Hz (desk thumps, hum or breath), which only wastes transmit power, so the lowest bands are cut hard.";
    } else if (!suggested.eqBandGainsDb.empty()) {
        out.eq += " The very lowest bands are trimmed a little, because there is nothing useful for speech down there.";
    }
    if (!suggested.tone.IsFlat()) {
        out.eq += Fmt(" Your tone choice is included: bass %+.0f dB, middle %+.0f dB, treble %+.0f dB.", suggested.tone.lowDb, suggested.tone.midDb,
                      suggested.tone.highDb);
    }

    // What to expect.
    if (suggested.hasPreview) {
        out.overall = Fmt("With these settings your loudest words would reach %.0f dBFS (they reached %.0f dBFS), and your average "
                          "level would be %.0f dBFS (it was %.0f dBFS).",
                          suggested.previewPeakDbfs, suggested.rawPeakDbfs, suggested.previewRmsDbfs, suggested.rawRmsDbfs);
        if (suggested.rawNoiseRmsDbfs > -99.0) {
            out.overall += Fmt(" Room noise between words would go from %.0f to %.0f dBFS.", suggested.rawNoiseRmsDbfs,
                               suggested.previewNoiseRmsDbfs);
        }
    }
    return out;
}

} // namespace hl2::audio
