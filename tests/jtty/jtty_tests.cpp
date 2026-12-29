#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <random>

#include "hl2/jtty/jtty_fec.hpp"
#include "hl2/jtty/jtty_modulator.hpp"
#include "hl2/jtty/jtty_rx.hpp"
#include "hl2/jtty/jtty_source.hpp"

using namespace hl2::jtty;

namespace {

// The 34 bits as one number, for comparing against the representative vectors published with the protocol.
unsigned long long PayloadValue(const Payload& payload) {
    unsigned long long value = 0;
    for (auto bit : payload) value = (value << 1) | bit;
    return value;
}

unsigned long long EomVector(const Atom& atom) {
    const auto word = PackAtom(atom);
    REQUIRE(word.has_value());
    return PayloadValue(MakePayload(*word, true));
}

Atom CallAtom(CallAction action, const std::string& call) {
    Atom a;
    a.kind = AtomKind::Call;
    a.subtype = action;
    a.text = call;
    return a;
}

std::vector<float> Noise(size_t count, double sigma, unsigned seed) {
    std::vector<float> out(count);
    if (!(sigma > 0.0)) return out;   // silence: a zero sigma is invalid for normal_distribution (the debug runtime asserts)
    std::mt19937 rng(seed);
    std::normal_distribution<double> dist(0.0, sigma);
    for (auto& v : out) v = static_cast<float>(dist(rng));
    return out;
}

} // namespace

TEST_CASE("JTTY source words match the protocol's representative vectors", "[jtty]") {
    CHECK(EomVector(CallAtom(kCq, "K1ABC")) == 0x026F78D41ull);

    Atom text;
    text.kind = AtomKind::Text5;
    text.text = "HELLO";
    CHECK(EomVector(text) == 0x11395558Dull);

    Atom serial;
    serial.kind = AtomKind::ExchNum;
    serial.subtype = kSerial;
    serial.role = 1;
    serial.value = 123;
    CHECK(EomVector(serial) == 0x20007B009ull);

    Atom state;
    state.kind = AtomKind::ExchLoc;
    state.subtype = kStateProvince;
    state.role = 1;
    state.text = "CA";
    CHECK(EomVector(state) == 0x2001BA019ull);

    Atom zone;
    zone.kind = AtomKind::ExchPair;
    zone.subtype = kZoneLoc3;
    zone.value = 5;
    zone.text = "NWT";
    CHECK(EomVector(zone) == 0x00B790D29ull);

    Atom control;
    control.kind = AtomKind::Control;
    control.subtype = 0; // AGN?
    CHECK(EomVector(control) == 0x000000049ull);

    Atom grid;
    grid.kind = AtomKind::Grid4;
    grid.text = "FN42";
    CHECK(EomVector(grid) == 0x04A198049ull);

    Atom clock;
    clock.kind = AtomKind::ExchNumTime;
    clock.role = 1;
    clock.value = 156;
    clock.value2 = 17 * 60 + 49;
    CHECK(EomVector(clock) == 0x204E42D39ull);

    // Not the last frame: the end-of-message bit is clear and the value is one less.
    const auto word = PackAtom(serial);
    REQUIRE(word.has_value());
    CHECK(PayloadValue(MakePayload(*word, false)) == 0x20007B008ull);
}

TEST_CASE("JTTY source words round trip and render", "[jtty]") {
    const std::vector<std::pair<Atom, std::string>> cases = {
        {CallAtom(kCq, "K1ABC"), "CQ K1ABC CQ"},     {CallAtom(kCall, "W9XYZ"), "W9XYZ"},
        {CallAtom(kTuCq, "KA1ABC"), "TU KA1ABC CQ"}, {CallAtom(kCallTu, "WB9XYZ"), "WB9XYZ TU"},
        {CallAtom(kCallAgn, "K1ABC"), "K1ABC AGN?"}, {CallAtom(kTuNow, "JA6DEF"), "TU NOW JA6DEF"},
    };
    for (const auto& [atom, text] : cases) {
        const auto word = PackAtom(atom);
        REQUIRE(word.has_value());
        const auto back = UnpackAtom(*word);
        REQUIRE(back.has_value());
        CHECK(RenderAtom(*back).value() == text);
    }
    CHECK_FALSE(UnpackAtom(0).has_value());                  // the all-zero word is never valid
    CHECK_FALSE(PackAtom(CallAtom(kCq, "PJ4/K1ABC")).has_value()); // only plain standard calls
}

TEST_CASE("JTTY text packing uses structured atoms when it can", "[jtty]") {
    CHECK(PackText("CQ K1ABC CQ").size() == 1);
    CHECK(PackText("599 123").size() == 1);
    CHECK(PackText("599 MA").size() == 1);
    CHECK(PackText("599 FN42").size() == 1);
    CHECK(PackText("AGN?").size() == 1);
    CHECK(PackText("599 BRUCE").size() == 2);
    CHECK(PackText("HELLO").size() == 1);
    CHECK(PackText("HELLO WORLD").size() == 3);
    CHECK(PackText("").empty());
    CHECK(PackText(std::string(200, 'A')).size() == 16);  // cut at 80 characters = 16 frames of five

    for (const std::string text : {"CQ K1ABC CQ", "W9XYZ 599 123", "THE QUICK BROWN FOX", "TU NOW JA6DEF 599 123", "hello   there"}) {
        const auto atoms = PackText(text);
        REQUIRE_FALSE(atoms.empty());
        const auto payloads = AtomsToPayloads(atoms);
        REQUIRE(payloads.size() == atoms.size());
        std::vector<Atom> received;
        for (size_t i = 0; i < payloads.size(); ++i) {
            uint32_t word = 0;
            bool eom = false;
            REQUIRE(SplitPayload(payloads[i], word, eom));
            CHECK(eom == (i + 1 == payloads.size()));
            const auto atom = UnpackAtom(word);
            REQUIRE(atom.has_value());
            received.push_back(*atom);
        }
        std::string expected;
        bool lastSpace = true;
        for (char c : text) {
            const char u = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            if (u == ' ' && lastSpace) continue;
            expected += u;
            lastSpace = u == ' ';
        }
        CHECK(ComposeMessageText(received) == expected);
    }
}

TEST_CASE("JTTY frame encoder: 59 tones, sync first, tail-biting code decodes back", "[jtty]") {
    const auto word = PackAtom(CallAtom(kCq, "K1ABC"));
    REQUIRE(word.has_value());
    const Payload payload = MakePayload(*word, true);

    const auto frame = EncodeFrame(payload);
    for (int i = 0; i < kSyncSymbols; ++i) CHECK(frame[static_cast<size_t>(i)] == kSyncPattern[static_cast<size_t>(i)]);

    // Ideal energies: the sent tone loud, the others quiet.
    const auto data = EncodePayload(payload);
    std::array<std::array<float, 4>, kDataSymbols> energies{};
    for (int t = 0; t < kDataSymbols; ++t) {
        for (int k = 0; k < 4; ++k) energies[static_cast<size_t>(t)][static_cast<size_t>(k)] = (k == data[static_cast<size_t>(t)]) ? 1.0f : 0.05f;
    }
    const auto decoded = DecodeFrameEnergies(energies);
    REQUIRE_FALSE(decoded.empty());
    CHECK(decoded.front().payload == payload);

    // A few wrong symbols are corrected.
    auto damaged = energies;
    for (int t : {3, 11, 25, 40}) {
        const int wrong = (data[static_cast<size_t>(t)] + 1) % 4;
        damaged[static_cast<size_t>(t)][static_cast<size_t>(wrong)] = 1.5f;
    }
    const auto repaired = DecodeFrameEnergies(damaged);
    REQUIRE_FALSE(repaired.empty());
    CHECK(repaired.front().payload == payload);

    // Pure noise does not pass the check.
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> uniform(0.0f, 1.0f);
    int falseAlarms = 0;
    for (int trial = 0; trial < 200; ++trial) {
        std::array<std::array<float, 4>, kDataSymbols> junk{};
        for (auto& row : junk) for (auto& e : row) e = uniform(rng);
        if (!DecodeFrameEnergies(junk).empty()) ++falseAlarms;
    }
    CHECK(falseAlarms == 0);
}

TEST_CASE("JTTY modulator makes a frame-long, band-limited signal", "[jtty]") {
    const auto word = PackAtom(CallAtom(kCq, "K1ABC"));
    const auto tones = MessageTones({MakePayload(*word, true)});
    REQUIRE(tones.size() == static_cast<size_t>(kFrameSymbols));
    const auto audio = GenerateJttyAudio(tones, 1000.0, 12000.0);
    CHECK(audio.size() == static_cast<size_t>(kFrameSymbols) * 384);
    float peak = 0.0f;
    for (float v : audio) peak = std::max(peak, std::abs(v));
    CHECK(peak > 0.9f);
    CHECK(peak <= 1.0f);
    CHECK(audio.front() == 0.0f);
}

TEST_CASE("JTTY decoder finds a frame in silence and in noise", "[jtty]") {
    const auto word = PackAtom(CallAtom(kCq, "K1ABC"));
    const auto tones = MessageTones({MakePayload(*word, true)});
    const auto tx = GenerateJttyAudio(tones, 1234.0, 12000.0);

    auto build = [&](double noiseSigma, size_t leadSamples) {
        std::vector<float> audio = Noise(60000, noiseSigma, 11);
        for (size_t i = 0; i < tx.size(); ++i) audio[leadSamples + i] += 0.5f * tx[i];
        return audio;
    };

    {
        const auto audio = build(0.0, 7777);
        const auto found = DecodeFrames(audio);
        REQUIRE(found.size() == 1);
        CHECK(RenderAtom(found[0].atom).value() == "CQ K1ABC CQ");
        CHECK(found[0].endOfMessage);
        CHECK(std::abs(found[0].frequencyHz - 1234.0) < 2.0);
        CHECK(std::abs(found[0].startSeconds - 7777.0 / 12000.0) < 0.004);
    }
    {
        // Noise 10 dB stronger than the signal in the full audio band; in a 2500 Hz bandwidth the signal is still well above it.
        const auto audio = build(0.5, 20000);
        const auto found = DecodeFrames(audio);
        REQUIRE(found.size() == 1);
        CHECK(RenderAtom(found[0].atom).value() == "CQ K1ABC CQ");
    }
    {
        // Nothing but noise.
        const auto found = DecodeFrames(Noise(60000, 0.5, 5));
        CHECK(found.empty());
    }
}

TEST_CASE("JTTY receiver joins the frames of a message from 48 kHz audio", "[jtty]") {
    const auto atoms = PackText("HELLO WORLD");
    REQUIRE(atoms.size() == 3);
    const auto payloads = AtomsToPayloads(atoms);
    const auto tx = GenerateJttyAudio(MessageTones(payloads), 1500.0, 48000.0);

    std::vector<float> audio(48000 * 2, 0.0f);          // two seconds of lead-in
    audio.insert(audio.end(), tx.begin(), tx.end());
    audio.resize(audio.size() + 48000 * 12, 0.0f);      // long enough for the end to be processed
    const auto noise = Noise(audio.size(), 0.05, 3);
    for (size_t i = 0; i < audio.size(); ++i) audio[i] = 0.3f * audio[i] + noise[i];

    std::vector<MessageEvent> messages;
    JttyReceiver receiver([&](const MessageEvent& m) { messages.push_back(m); });
    double now = 0.0;
    for (size_t pos = 0; pos < audio.size(); pos += 4800) {
        const size_t count = std::min<size_t>(4800, audio.size() - pos);
        receiver.PushAudio48k(std::span<const float>(audio.data() + pos, count), now);
        now += 0.1;
    }
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text == "HELLO WORLD");
    CHECK(messages[0].complete);
    CHECK(messages[0].frames == 3);
    CHECK(std::abs(messages[0].frequencyHz - 1500.0) < 2.0);
}

// Developer check against a real recording made by WSJT-X: set HL2_JTTY_SAMPLE to the path of a 12 kHz mono JTTY WAV file (WSJT-X ships
// one under samples/JTTY). Without the variable this test does nothing. It prints what was decoded.
#include <cstdlib>
#include <filesystem>
#include <iostream>

#include "hl2/audio/replay_buffer.hpp"

TEST_CASE("JTTY decoder on a recording from WSJT-X (only when HL2_JTTY_SAMPLE is set)", "[jtty][sample]") {
    const char* path = std::getenv("HL2_JTTY_SAMPLE");
    if (!path) return;
    const auto wav = hl2::audio::ReadWav16(std::filesystem::path(path));
    REQUIRE(wav.has_value());
    std::cout << "sample rate " << wav->sampleRateHz << " Hz, " << wav->samples.size() << " samples\n";
    REQUIRE(wav->sampleRateHz == 12000);

    // Search in windows like the live receiver does (5.5 s, stepping a quarter frame), keeping each frame once.
    std::vector<FrameDecode> all;
    const size_t window = 66000, step = 5664;
    for (size_t start = 0; start + 28000 < wav->samples.size(); start += step) {
        const size_t count = std::min(window, wav->samples.size() - start);
        auto found = DecodeFrames(std::span<const float>(wav->samples.data() + start, count));
        for (auto& f : found) {
            f.startSeconds += static_cast<double>(start) / 12000.0;
            bool seen = false;
            for (const auto& g : all) seen = seen || (std::abs(g.frequencyHz - f.frequencyHz) < 12.0 && std::abs(g.startSeconds - f.startSeconds) < 0.05);
            if (!seen) all.push_back(f);
        }
    }
    std::sort(all.begin(), all.end(), [](const FrameDecode& a, const FrameDecode& b) { return a.startSeconds < b.startSeconds; });
    for (const auto& f : all) {
        std::cout << "t=" << f.startSeconds << " s  f=" << f.frequencyHz << " Hz  snr~" << f.snrDb << "  eom=" << f.endOfMessage << "  \""
                  << RenderAtom(f.atom).value_or("?") << "\"\n";
    }
    std::cout << all.size() << " frames decoded\n";
    CHECK_FALSE(all.empty());
}

// How closely our transmit waveform matches the one WSJT-X made: rebuild the first decoded frame of the recording ourselves and measure
// the normalised correlation with the recording at the decoded time and frequency (searching a little in time and frequency). A
// waveform of the wrong shape, tone order or timing would correlate much less than the right one.
TEST_CASE("JTTY transmit waveform correlates with a recording from WSJT-X (only when HL2_JTTY_SAMPLE is set)", "[jtty][sample]") {
    const char* path = std::getenv("HL2_JTTY_SAMPLE");
    if (!path) return;
    const auto wav = hl2::audio::ReadWav16(std::filesystem::path(path));
    REQUIRE(wav.has_value());
    const auto frames = DecodeFrames(std::span<const float>(wav->samples.data(), 66000));
    REQUIRE_FALSE(frames.empty());
    const auto& first = frames.front();
    const auto word = PackAtom(first.atom);
    REQUIRE(word.has_value());
    const auto tones = EncodeFrame(MakePayload(*word, first.endOfMessage));
    const std::vector<uint8_t> toneVec(tones.begin(), tones.end());

    auto bestCorrelation = [&](const std::vector<uint8_t>& toneSequence) {
        double best = 0.0;
        for (int df = -3; df <= 3; ++df) {
            const auto ref = GenerateJttyAudio(toneSequence, first.frequencyHz + df * 0.5, 12000.0);
            for (int dt = -24; dt <= 24; dt += 2) {
                const long long start = static_cast<long long>(std::llround(first.startSeconds * 12000.0)) + dt;
                if (start < 0 || start + static_cast<long long>(ref.size()) > static_cast<long long>(wav->samples.size())) continue;
                // Complex correlation: the recording's carrier phase is unknown, so correlate with both quadratures via a Hilbert-free trick -
                // use the reference and its 90-degree-shifted twin (a quarter-cycle delay at the carrier).
                const int quarter = static_cast<int>(std::lround(12000.0 / (first.frequencyHz + df * 0.5) / 4.0));
                double ci = 0, cq = 0, xx = 0, rr = 0;
                for (size_t n = static_cast<size_t>(quarter); n < ref.size(); ++n) {
                    const double x = wav->samples[static_cast<size_t>(start) + n];
                    ci += x * ref[n];
                    cq += x * ref[n - static_cast<size_t>(quarter)];
                    xx += x * x;
                    rr += static_cast<double>(ref[n]) * ref[n];
                }
                // |ci + j cq| is only approximately the quadrature magnitude; good enough to compare a right and a wrong waveform.
                const double corr = std::sqrt(ci * ci + cq * cq) / std::sqrt(xx * rr + 1e-30);
                best = std::max(best, corr);
            }
        }
        return best;
    };

    const double right = bestCorrelation(toneVec);
    auto wrong = toneVec;
    for (size_t i = hl2::jtty::kSyncSymbols; i < wrong.size(); ++i) wrong[i] = static_cast<uint8_t>(3 - wrong[i]); // tone order reversed
    const double reversed = bestCorrelation(wrong);
    std::cout << "correlation with the recording: ours " << right << ", with the tone order reversed " << reversed << "\n";
    CHECK(right > 1.5 * reversed);
    CHECK(right > 0.2);
}

TEST_CASE("JTTY Field Day class and section exchange packs, renders and parses", "[jtty]") {
    Atom atom;
    atom.kind = AtomKind::ExchPair;
    atom.subtype = kClassSection;
    atom.value = 1;
    atom.value2 = 11;   // EMA
    atom.text = "D";
    const auto word = PackAtom(atom);
    REQUIRE(word.has_value());
    const auto back = UnpackAtom(*word);
    REQUIRE(back.has_value());
    CHECK(RenderAtom(*back).value() == "1D EMA");

    // Typed text becomes the one-frame exchange, for the first, a middle and the last section of the table.
    for (const std::string text : {"1D EMA", "32F AB", "7A WWA", "3B NB", "12C DX"}) {
        const auto atoms = PackText(text);
        INFO(text);
        REQUIRE(atoms.size() == 1);
        CHECK(atoms[0].kind == AtomKind::ExchPair);
        CHECK(ComposeMessageText(atoms) == text);
        const auto payloads = AtomsToPayloads(atoms);
        REQUIRE(payloads.size() == 1);
    }
    // Inside a longer message, as it would be sent.
    const auto atoms = PackText("W1AW K1ABC 2A ENY");
    REQUIRE(!atoms.empty());
    CHECK(ComposeMessageText(atoms) == "W1AW K1ABC 2A ENY");
    CHECK(atoms.back().kind == AtomKind::ExchPair);

    // Not a Field Day exchange: unknown section, count out of range, class out of range - plain text instead, still sent faithfully.
    for (const std::string text : {"1D ZZZ", "33A EMA", "0A EMA", "1G EMA"}) {
        const auto sent = PackText(text);
        INFO(text);
        REQUIRE(!sent.empty());
        for (const auto& a : sent) CHECK(a.kind != AtomKind::ExchPair);
        CHECK(ComposeMessageText(sent) == text);
    }
}

// Measures how weak a signal the receiver still decodes (hidden: run with "[.sweep]"). Not a pass/fail test.
TEST_CASE("JTTY receiver sensitivity sweep", "[.sweep]") {
    const auto word = PackAtom(CallAtom(kCq, "K1ABC"));
    const auto tones = MessageTones({MakePayload(*word, true)});
    const auto tx = GenerateJttyAudio(tones, 1234.0, 12000.0);
    for (const double snr : {-4.0, -6.0, -8.0, -10.0, -12.0, -14.0, -16.0}) {
        // Signal power with amplitude 0.5 is 0.125; noise power in 2500 Hz is sigma^2 * 2500 / 6000.
        const double sigma = std::sqrt(0.125 / std::pow(10.0, snr / 10.0) / (2500.0 / 6000.0));
        int ok = 0;
        for (unsigned seed = 1; seed <= 20; ++seed) {
            std::vector<float> audio = Noise(60000, sigma, seed);
            for (size_t i = 0; i < tx.size(); ++i) audio[9000 + i] += 0.5f * tx[i];
            const auto found = DecodeFrames(audio);
            if (found.size() == 1 && RenderAtom(found[0].atom).value_or("") == "CQ K1ABC CQ") ++ok;
        }
        std::cout << "SNR " << snr << " dB (2500 Hz): " << ok << "/20 decoded\n";
    }
}

TEST_CASE("JTTY live-typing filler is not shown", "[jtty]") {
    CHECK(StripFillerText("HELLO<<<<<WORLD") == "HELLO WORLD");
    CHECK(StripFillerText("HELLO <<<<< <<<<<<<<<<  WORLD") == "HELLO WORLD");
    CHECK(StripFillerText("<<<<<CQ K1ABC CQ <<<<<") == "CQ K1ABC CQ");
    CHECK(StripFillerText("<<<<<<<<<<").empty());
    // Fewer than five is ordinary text; a sixth is left over after the block.
    CHECK(StripFillerText("A <<<< B") == "A <<<< B");
    CHECK(StripFillerText("A<<<<<<B") == "A <B");
    CHECK(StripFillerText("  PLAIN   TEXT ... MORE ") == "PLAIN TEXT ... MORE");
}

TEST_CASE("JTTY receiver drops filler frames from a message, and shows nothing for filler alone", "[jtty]") {
    auto text5 = [](const char* five) {
        Atom a;
        a.kind = AtomKind::Text5;
        a.text = five;
        return a;
    };
    auto receive = [](const std::vector<Atom>& atoms) {
        const auto tx = GenerateJttyAudio(MessageTones(AtomsToPayloads(atoms)), 1500.0, 48000.0);
        std::vector<float> audio(48000 * 2, 0.0f);
        audio.insert(audio.end(), tx.begin(), tx.end());
        audio.resize(audio.size() + 48000 * 12, 0.0f);
        const auto noise = Noise(audio.size(), 0.05, 3);
        for (size_t i = 0; i < audio.size(); ++i) audio[i] = 0.3f * audio[i] + noise[i];
        std::vector<MessageEvent> messages;
        JttyReceiver receiver([&](const MessageEvent& m) { messages.push_back(m); });
        double now = 0.0;
        for (size_t pos = 0; pos < audio.size(); pos += 4800) {
            const size_t count = std::min<size_t>(4800, audio.size() - pos);
            receiver.PushAudio48k(std::span<const float>(audio.data() + pos, count), now);
            now += 0.1;
        }
        return messages;
    };

    const std::vector<Atom> typed{text5("HELLO"), text5("<<<<<"), text5("WORLD")};
    CHECK(ComposeMessageText(typed) == "HELLO WORLD");
    const auto messages = receive(typed);
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].text == "HELLO WORLD");
    CHECK(messages[0].frames == 3);
    CHECK(messages[0].complete);

    CHECK(receive({text5("<<<<<"), text5("<<<<<")}).empty());
}
