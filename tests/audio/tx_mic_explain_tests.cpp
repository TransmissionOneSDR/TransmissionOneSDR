#include <catch2/catch_test_macros.hpp>

#include "hl2/audio/tx_mic_explain.hpp"

using namespace hl2::audio;

TEST_CASE("Mic wizard explanations say which way to move the mic gain", "[audio][micwizard]") {
    TxMicAnalysisResult rec;
    rec.peakDbfs = -20.0;
    rec.crestFactorDb = 14.0;
    TxMicCurrentSettings cur;
    cur.micGainDb = 5.0;
    TxMicSuggestedSettings sug;
    sug.micGainDb = 12.0;
    auto e = ExplainMicWizardResult(rec, cur, sug);
    CHECK(e.micGain.find("up by 7.0 dB") != std::string::npos);
    CHECK(e.micGain.find("-20 dBFS") != std::string::npos);

    sug.micGainDb = 1.0;
    e = ExplainMicWizardResult(rec, cur, sug);
    CHECK(e.micGain.find("down by 4.0 dB") != std::string::npos);

    sug.micGainDb = 5.2;
    e = ExplainMicWizardResult(rec, cur, sug);
    CHECK(e.micGain.find("already about right") != std::string::npos);
}

TEST_CASE("Mic wizard explanations cover each stage on and off", "[audio][micwizard]") {
    TxMicAnalysisResult rec;
    TxMicCurrentSettings cur;
    cur.eqBandGainsDb.assign(10, 0.0);
    TxMicSuggestedSettings sug;
    sug.eqBandGainsDb.assign(10, 0.0);

    sug.suggestLevelerEnabled = true;
    sug.suggestCfcEnabled = true;
    sug.suggestCompressorEnabled = true;
    sug.suggestDexpEnabled = true;
    sug.eqBandGainsDb[3] = 4.0;
    sug.rawNoiseRmsDbfs = -50.0;
    auto on = ExplainMicWizardResult(rec, cur, sug);
    CHECK(on.leveler.find("suggested: on") != std::string::npos);
    CHECK(on.cfc.find("Suggested: on") != std::string::npos);
    CHECK(on.compressor.find("Suggested: on") != std::string::npos);
    CHECK(on.dexp.find("gate is suggested") != std::string::npos);
    CHECK(on.eq.find("biggest change is 4.0 dB") != std::string::npos);

    sug.suggestLevelerEnabled = false;
    sug.suggestCfcEnabled = false;
    sug.suggestCompressorEnabled = false;
    sug.suggestDexpEnabled = false;
    sug.eqBandGainsDb[3] = 0.0;
    auto off = ExplainMicWizardResult(rec, cur, sug);
    CHECK(off.leveler.find("not needed") != std::string::npos);
    CHECK(off.cfc.find("Suggested: off") != std::string::npos);
    CHECK(off.compressor.find("suggested: off") != std::string::npos);
    CHECK(off.dexp.find("quiet enough") != std::string::npos);
    CHECK(off.eq.find("well balanced") != std::string::npos);
    CHECK(off.overall.empty());   // no preview was made
}

TEST_CASE("Mic wizard explanations give the before and after levels when a preview exists", "[audio][micwizard]") {
    TxMicAnalysisResult rec;
    TxMicCurrentSettings cur;
    TxMicSuggestedSettings sug;
    sug.hasPreview = true;
    sug.rawPeakDbfs = -22.0;
    sug.rawRmsDbfs = -40.0;
    sug.rawNoiseRmsDbfs = -55.0;
    sug.previewPeakDbfs = -3.0;
    sug.previewRmsDbfs = -18.0;
    sug.previewNoiseRmsDbfs = -80.0;
    const auto e = ExplainMicWizardResult(rec, cur, sug);
    CHECK(e.overall.find("-3 dBFS (they reached -22 dBFS)") != std::string::npos);
    CHECK(e.overall.find("-18 dBFS (it was -40 dBFS)") != std::string::npos);
    CHECK(e.overall.find("from -55 to -80 dBFS") != std::string::npos);
}
