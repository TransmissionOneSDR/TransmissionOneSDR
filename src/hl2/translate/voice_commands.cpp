#include "hl2/translate/voice_commands.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <unordered_map>

namespace hl2::translate {

namespace {

using Words = std::vector<std::string>;

// ---- tokenising ------------------------------------------------------------------------------------------------------------

Words Tokenize(std::string_view text) {
    Words words;
    std::string current;
    auto flush = [&] {
        if (!current.empty()) words.push_back(std::move(current));
        current.clear();
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (std::isalnum(c)) {
            current.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == '.' && !current.empty() && std::isdigit(static_cast<unsigned char>(current.back())) && i + 1 < text.size() &&
                   std::isdigit(static_cast<unsigned char>(text[i + 1]))) {
            current.push_back('.'); // a decimal point inside a number: 7.195
        } else if (c == '\'' && !current.empty()) {
            continue;               // what's -> whats
        } else {
            flush();
        }
    }
    flush();
    // Filler words carry no meaning for a command.
    static const char* fillers[] = {"please", "the", "radio", "now", "just", "kindly", "hey", "okay", "ok", "um", "uh", "thanks", "thank", "you"};
    Words kept;
    for (auto& w : words) {
        if (std::find_if(std::begin(fillers), std::end(fillers), [&](const char* f) { return w == f; }) == std::end(fillers)) kept.push_back(std::move(w));
    }
    return kept;
}

bool Has(const Words& words, std::string_view w) { return std::find(words.begin(), words.end(), w) != words.end(); }
bool HasAny(const Words& words, std::initializer_list<const char*> list) {
    for (const char* w : list) if (Has(words, w)) return true;
    return false;
}
// The words appear one after another ("noise reduction", "upper sideband").
bool HasPhrase(const Words& words, std::initializer_list<const char*> phrase) {
    const std::size_t n = phrase.size();
    if (words.size() < n) return false;
    for (std::size_t start = 0; start + n <= words.size(); ++start) {
        std::size_t k = 0;
        bool ok = true;
        for (const char* p : phrase) {
            if (words[start + k] != p) { ok = false; break; }
            ++k;
        }
        if (ok) return true;
    }
    return false;
}

// ---- numbers -----------------------------------------------------------------------------------------------------------------

std::optional<int> DigitWord(const std::string& w) {
    static const std::unordered_map<std::string, int> digits = {
        {"zero", 0}, {"oh", 0}, {"o", 0}, {"one", 1}, {"two", 2}, {"to", 2}, {"too", 2}, {"three", 3}, {"four", 4}, {"for", 4},
        {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8}, {"nine", 9}, {"niner", 9}};
    const auto it = digits.find(w);
    if (it != digits.end()) return it->second;
    if (w.size() == 1 && std::isdigit(static_cast<unsigned char>(w[0]))) return w[0] - '0';
    return std::nullopt;
}

std::optional<int> SmallNumberWord(const std::string& w) {
    static const std::unordered_map<std::string, int> numbers = {
        {"zero", 0}, {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5}, {"six", 6}, {"seven", 7}, {"eight", 8}, {"nine", 9},
        {"ten", 10}, {"eleven", 11}, {"twelve", 12}, {"thirteen", 13}, {"fourteen", 14}, {"fifteen", 15}, {"sixteen", 16},
        {"seventeen", 17}, {"eighteen", 18}, {"nineteen", 19}, {"twenty", 20}, {"thirty", 30}, {"forty", 40}, {"fifty", 50},
        {"sixty", 60}, {"seventy", 70}, {"eighty", 80}, {"ninety", 90}};
    const auto it = numbers.find(w);
    if (it != numbers.end()) return it->second;
    return std::nullopt;
}

bool AllDigits(const std::string& w) {
    return !w.empty() && std::all_of(w.begin(), w.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

// Digits (optionally with one decimal point) to a number. Unlike std::stod this never throws: a recogniser can produce a very long digit string,
// which std::stod rejects with an exception nothing here would catch. An over-long string gives a huge value that every caller range-checks.
double DigitsToNumber(const std::string& w) { return std::strtod(w.c_str(), nullptr); }

// An integer written in words: "forty", "one hundred and sixty", "two thousand".
bool ParseIntegerWords(const Words& words, double& value) {
    if (words.empty()) return false;
    // Every token a single digit ("seven one nine five", "1 4 2 0 0"): read them one after another.
    // "to"/"too" stay excluded - they're ambiguous with the "to" trigger word used elsewhere in the
    // grammar ("tune to..."). "for" has no such ambiguity (it isn't a trigger/filler word anywhere in
    // this parser), so a bare "for" here is unambiguously "four" - a real ASR homophone for digit
    // sequences like "seven four two zero zero" ("...for two zero zero").
    bool allSingleDigits = words.size() > 1;
    for (const auto& w : words) allSingleDigits = allSingleDigits && DigitWord(w).has_value() && w != "to" && w != "too";
    if (allSingleDigits) {
        double v = 0;
        for (const auto& w : words) v = v * 10 + *DigitWord(w);
        value = v;
        return true;
    }
    double total = 0, current = 0;
    bool any = false;
    for (const auto& w : words) {
        if (w == "and") continue;
        if (AllDigits(w)) { current += DigitsToNumber(w); any = true; continue; }
        if (w == "hundred") { current = (current == 0 ? 1 : current) * 100; any = true; continue; }
        if (w == "thousand") { total += (current == 0 ? 1 : current) * 1000; current = 0; any = true; continue; }
        if (w == "a") { current += 1; continue; }
        if (const auto small = SmallNumberWord(w)) { current += *small; any = true; continue; }
        return false;
    }
    value = total + current;
    return any;
}

} // namespace

bool ParseSpokenNumber(const Words& in, double& value) {
    Words words;
    for (const auto& w : in) words.push_back(w);
    if (words.empty()) return false;

    // A number with its own decimal point or digits: "7.195", "14200".
    if (words.size() == 1) {
        const std::string& w = words[0];
        bool digitsOnly = !w.empty();
        int dots = 0;
        for (char c : w) {
            if (c == '.') ++dots;
            else if (!std::isdigit(static_cast<unsigned char>(c))) digitsOnly = false;
        }
        if (digitsOnly && dots <= 1 && w.front() != '.' && w.back() != '.') { value = DigitsToNumber(w); return true; }
    }

    // "<whole> point <digits>"
    std::size_t point = words.size();
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (words[i] == "point" || words[i] == "dot" || words[i] == "decimal") { point = i; break; }
    }
    Words whole(words.begin(), words.begin() + static_cast<std::ptrdiff_t>(point));
    double wholeValue = 0;
    if (!whole.empty()) {
        if (!ParseIntegerWords(whole, wholeValue)) return false;
    } else if (point == words.size()) {
        return false;
    }
    double fraction = 0;
    if (point < words.size()) {
        double scale = 0.1;
        std::size_t digits = 0;
        for (std::size_t i = point + 1; i < words.size(); ++i) {
            if (AllDigits(words[i])) {
                for (char c : words[i]) { fraction += (c - '0') * scale; scale /= 10; ++digits; }
            } else if (const auto d = DigitWord(words[i]); d && words[i] != "to" && words[i] != "too") {
                fraction += *d * scale;
                scale /= 10;
                ++digits;
            } else {
                return false;
            }
        }
        if (digits == 0) return false;
    }
    value = wholeValue + fraction;
    return true;
}

namespace {

// Splits `words` at the first unit word; returns the words before it (the number), and sets `unit`.
Words NumberBeforeUnit(const Words& words, std::size_t from, std::string& unit) {
    static const char* units[] = {"megahertz", "mhz", "megs", "meg", "kilohertz", "khz", "kilocycles", "hertz", "hz", "meters", "metres",
                                  "meter", "metre", "m", "percent", "seconds", "second", "minute", "minutes", "kay"};
    Words number;
    unit.clear();
    for (std::size_t i = from; i < words.size(); ++i) {
        bool isUnit = false;
        for (const char* u : units) if (words[i] == u) isUnit = true;
        if (isUnit) { unit = words[i]; break; }
        number.push_back(words[i]);
    }
    return number;
}

// "20m", "40m" - a digit string with the letter m glued on.
bool SplitGluedMetres(const std::string& word, double& metres) {
    if (word.size() >= 2 && word.back() == 'm' && AllDigits(word.substr(0, word.size() - 1))) {
        metres = DigitsToNumber(word.substr(0, word.size() - 1));
        return true;
    }
    return false;
}

bool IsBandNumber(double metres) {
    static const double bands[] = {160, 80, 60, 40, 30, 20, 17, 15, 12, 11, 10, 6};
    for (double b : bands) if (std::abs(b - metres) < 0.001) return true;
    return false;
}

std::optional<bool> OnOff(const Words& words) {
    if (HasAny(words, {"off", "disable", "disabled", "stop"}) || HasPhrase(words, {"turn", "off"})) return false;
    if (HasAny(words, {"on", "enable", "enabled", "start"})) return true;
    return std::nullopt;
}

VoiceCommand Make(VoiceAction a, double number = 0.0, bool flag = false, std::string text = {}) {
    VoiceCommand c;
    c.action = a;
    c.number = number;
    c.flag = flag;
    c.text = std::move(text);
    return c;
}

} // namespace

VoiceCommand ParseVoiceCommand(std::string_view heard) {
    const Words words = Tokenize(heard);
    if (words.empty()) return {};

    // A negated command ("don't tune to...", "no, stay here") must never be read as its own opposite -
    // this parser has no understanding of negation, so the only safe behavior is to do nothing at all
    // rather than risk executing the very command the operator just said not to. Checked before every
    // other block, including the never-transmit refusal just below (a refusal is a safe no-op anyway,
    // but a bare "no" should not need to pass through that list to be inert).
    if (HasAny(words, {"dont", "cant", "wont", "not", "no", "never"})) return {};

    // ---- never transmit by voice -------------------------------------------------------------------------------------------
    // "tune antenna"/"tune up the antenna"/etc: matched as "tune" and "antenna" both present, not as an
    // exact adjacent phrase - the words are rarely adjacent in natural phrasing ("tune up the antenna",
    // "tune the antenna now"), and a phrase match here previously also broke silently because Tokenize's
    // own filler-word list (above) strips "the", so a phrase literally containing "the" could never match.
    if (HasAny(words, {"transmit", "transmitting", "transmission", "ptt", "mox", "vox", "carrier", "send", "key", "keyer"}) ||
        HasPhrase(words, {"talk", "mode"}) || (words.size() == 1 && words[0] == "tune") ||
        (Has(words, "tune") && Has(words, "antenna")) || HasPhrase(words, {"start", "tuning"})) {
        return Make(VoiceAction::RefusedTransmit);
    }

    // ---- help, repeat, stop -----------------------------------------------------------------------------------------------
    if (Has(words, "help") || Has(words, "commands") || (Has(words, "what") && (HasPhrase(words, {"i", "say"}) || Has(words, "options")))) return Make(VoiceAction::Help);
    if (Has(words, "replay") || Has(words, "rewind") || HasPhrase(words, {"play", "that", "again"}) || HasPhrase(words, {"play", "it", "again"})) {
        if (Has(words, "stop") || Has(words, "cancel")) return Make(VoiceAction::StopReplay);
        std::string unit;
        std::size_t from = 0;
        for (std::size_t i = 0; i < words.size(); ++i) if (words[i] == "replay" || words[i] == "rewind" || words[i] == "last" || words[i] == "again") from = i + 1;
        Words numberWords = NumberBeforeUnit(words, from, unit);
        numberWords.erase(std::remove_if(numberWords.begin(), numberWords.end(), [](const std::string& w) { return w == "last" || w == "the" || w == "for"; }), numberWords.end());
        double seconds = 30;
        double n = 0;
        if (!numberWords.empty() && ParseSpokenNumber(numberWords, n)) seconds = (unit == "minute" || unit == "minutes") ? n * 60 : n;
        else if (unit == "minute" || unit == "minutes") seconds = 60;
        return Make(VoiceAction::ReplayLast, std::clamp(seconds, 5.0, 60.0));
    }
    if (Has(words, "repeat") || HasPhrase(words, {"say", "again"}) || (words.size() == 1 && words[0] == "again")) return Make(VoiceAction::Repeat);
    if (words.size() <= 3 && HasAny(words, {"stop", "quiet", "silence", "silent", "cancel", "enough", "shush"})) return Make(VoiceAction::StopSpeaking);

    // ---- reading things out -----------------------------------------------------------------------------------------------
    if (Has(words, "conditions") || Has(words, "propagation") || HasPhrase(words, {"band", "conditions"})) return Make(VoiceAction::ReadBandConditions);
    if (Has(words, "stations") || Has(words, "callsigns") || HasPhrase(words, {"who", "is", "on"}) || HasPhrase(words, {"whos", "on"}) ||
        HasPhrase(words, {"who", "did", "i", "hear"})) return Make(VoiceAction::ReadStations);
    if (Has(words, "captions") || Has(words, "caption")) {
        if (const auto on = OnOff(words)) return Make(VoiceAction::CaptionsOnOff, 0, *on);
        return Make(VoiceAction::ReadCaptions);
    }
    if (HasPhrase(words, {"what", "did", "they", "say"}) || HasPhrase(words, {"what", "was", "said"}) || HasPhrase(words, {"what", "are", "they", "saying"}) ||
        HasPhrase(words, {"what", "is", "being", "said"}) || HasPhrase(words, {"read", "that"})) return Make(VoiceAction::ReadCaptions);
    if (Has(words, "translation") || HasPhrase(words, {"speak", "translation"}) || HasPhrase(words, {"spoken", "translation"})) {
        if (const auto on = OnOff(words)) return Make(VoiceAction::SpokenTranslationOnOff, 0, *on);
    }
    if (HasAny(words, {"status", "report"}) || HasPhrase(words, {"where", "am", "i"}) || HasPhrase(words, {"whats", "happening"}) || HasPhrase(words, {"what", "is", "happening"})) return Make(VoiceAction::ReadStatus);
    if ((Has(words, "signal") || HasPhrase(words, {"s", "meter"}) || Has(words, "smeter")) && !Has(words, "noise")) return Make(VoiceAction::ReadSignal);

    // ---- receiver settings ------------------------------------------------------------------------------------------------
    if (Has(words, "mute") || Has(words, "unmute") || HasPhrase(words, {"un", "mute"})) return Make(VoiceAction::Mute, 0, !(Has(words, "unmute") || HasPhrase(words, {"un", "mute"})));
    if (HasPhrase(words, {"noise", "reduction"}) || HasPhrase(words, {"noise", "reducer"}) || (words.size() <= 3 && Has(words, "nr"))) {
        if (const auto on = OnOff(words)) return Make(VoiceAction::NoiseReduction, 0, *on);
    }
    if (HasPhrase(words, {"noise", "blanker"}) || (words.size() <= 3 && Has(words, "nb"))) {
        if (const auto on = OnOff(words)) return Make(VoiceAction::NoiseBlanker, 0, *on);
    }
    if (Has(words, "notch")) {
        if (const auto on = OnOff(words)) return Make(VoiceAction::AutoNotch, 0, *on);
    }
    if (HasAny(words, {"narrower", "narrow", "tighter"})) return Make(VoiceAction::FilterNarrower);
    if (HasAny(words, {"wider", "wide", "broader"})) return Make(VoiceAction::FilterWider);

    if (HasAny(words, {"louder"}) || HasPhrase(words, {"volume", "up"}) || HasPhrase(words, {"turn", "up"}) || HasPhrase(words, {"turn", "it", "up"})) return Make(VoiceAction::VolumeChange, +10);
    if (HasAny(words, {"quieter", "softer"}) || HasPhrase(words, {"volume", "down"}) || HasPhrase(words, {"turn", "down"}) || HasPhrase(words, {"turn", "it", "down"})) return Make(VoiceAction::VolumeChange, -10);
    if (Has(words, "volume")) {
        std::string unit;
        std::size_t from = 0;
        for (std::size_t i = 0; i < words.size(); ++i) if (words[i] == "volume") from = i + 1;
        Words numberWords = NumberBeforeUnit(words, from, unit);
        numberWords.erase(std::remove_if(numberWords.begin(), numberWords.end(), [](const std::string& w) { return w == "to" || w == "at" || w == "set"; }), numberWords.end());
        double n = 0;
        if (!numberWords.empty() && ParseSpokenNumber(numberWords, n)) return Make(VoiceAction::VolumeSet, std::clamp(n, 0.0, 100.0));
        return {};
    }

    // ---- mode -------------------------------------------------------------------------------------------------------------
    if (words.size() <= 5) {
        if (HasPhrase(words, {"upper", "sideband"}) || Has(words, "usb")) return Make(VoiceAction::SetMode, 0, false, "USB");
        if (HasPhrase(words, {"lower", "sideband"}) || Has(words, "lsb")) return Make(VoiceAction::SetMode, 0, false, "LSB");
        if (Has(words, "cw") || HasPhrase(words, {"c", "w"}) || Has(words, "morse")) return Make(VoiceAction::SetMode, 0, false, "CW");
        if (Has(words, "sam") || Has(words, "synchronous")) return Make(VoiceAction::SetMode, 0, false, "SAM");
        if (Has(words, "am") || HasPhrase(words, {"a", "m"}) || HasPhrase(words, {"amplitude", "modulation"})) return Make(VoiceAction::SetMode, 0, false, "AM");
        if (Has(words, "fm") || HasPhrase(words, {"f", "m"})) return Make(VoiceAction::SetMode, 0, false, "FM");
        if (Has(words, "digital") || Has(words, "digu")) return Make(VoiceAction::SetMode, 0, false, "DIG");
    }

    // ---- bands ------------------------------------------------------------------------------------------------------------
    if (HasPhrase(words, {"next", "band"}) || HasPhrase(words, {"band", "up"}) || HasPhrase(words, {"higher", "band"})) return Make(VoiceAction::StepBand, +1);
    if (HasPhrase(words, {"previous", "band"}) || HasPhrase(words, {"band", "down"}) || HasPhrase(words, {"lower", "band"}) || HasPhrase(words, {"last", "band"})) return Make(VoiceAction::StepBand, -1);

    // "40 meters", "forty metres", "20m", "band forty", "go to twenty"
    {
        double glued = 0;
        for (const auto& w : words) {
            if (SplitGluedMetres(w, glued) && IsBandNumber(glued)) return Make(VoiceAction::SelectBand, glued);
        }
        std::string unit;
        // find a metres unit and read the number just before it
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (words[i] == "meters" || words[i] == "metres" || words[i] == "meter" || words[i] == "metre") {
                Words before;
                for (std::size_t j = i; j-- > 0;) {
                    if (words[j] == "to" || words[j] == "band" || words[j] == "go" || words[j] == "switch" || words[j] == "change" || words[j] == "on") break;
                    before.insert(before.begin(), words[j]);
                }
                double n = 0;
                if (!before.empty() && ParseSpokenNumber(before, n) && IsBandNumber(n)) return Make(VoiceAction::SelectBand, n);
            }
        }
        if (Has(words, "band")) {
            Words after;
            bool seen = false;
            for (const auto& w : words) {
                if (seen) after.push_back(w);
                if (w == "band") seen = true;
            }
            double n = 0;
            if (!after.empty() && ParseSpokenNumber(after, n) && IsBandNumber(n)) return Make(VoiceAction::SelectBand, n);
        }
        if (Has(words, "cb") || HasPhrase(words, {"citizens", "band"})) return Make(VoiceAction::SelectBand, 11);
    }

    // ---- stepping the frequency -------------------------------------------------------------------------------------------
    {
        const bool up = Has(words, "up") || Has(words, "higher");
        const bool down = Has(words, "down") || Has(words, "lower");
        if ((up || down) && !(up && down)) {
            std::string unit;
            std::size_t from = 0;
            for (std::size_t i = 0; i < words.size(); ++i) if (words[i] == "up" || words[i] == "down" || words[i] == "higher" || words[i] == "lower") from = i + 1;
            Words numberWords = NumberBeforeUnit(words, from, unit);
            double n = 0;
            double hz = 1000;
            if (!numberWords.empty() && ParseSpokenNumber(numberWords, n)) {
                const bool kilo = unit == "kilohertz" || unit == "khz" || unit == "kay" || unit == "kilocycles";
                const bool mega = unit == "megahertz" || unit == "mhz" || unit == "meg" || unit == "megs";
                hz = unit.empty() ? (n >= 100 ? n : n * 1000) : (kilo ? n * 1000 : (mega ? n * 1000000 : n));
            } else if (unit == "kilohertz" || unit == "khz" || unit == "kay") {
                hz = 1000;
            } else if (unit == "megahertz" || unit == "mhz" || unit == "meg" || unit == "megs") {
                hz = 1000000;
            }
            hz = std::clamp(hz, 0.0, 60'000'000.0);   // never a step wider than the radio's whole range, whatever number was heard
            return Make(VoiceAction::StepFrequency, up ? hz : -hz);
        }
    }

    // ---- tuning to a frequency --------------------------------------------------------------------------------------------
    {
        std::size_t from = 0;
        bool triggered = false;
        for (std::size_t i = 0; i < words.size(); ++i) {
            if (words[i] == "tune" || words[i] == "frequency" || words[i] == "go" || words[i] == "switch" || words[i] == "change" || words[i] == "move" ||
                words[i] == "set" || words[i] == "to") {
                from = i + 1;
                triggered = true;
            }
        }
        std::string unit;
        Words numberWords = NumberBeforeUnit(words, triggered ? from : 0, unit);
        numberWords.erase(std::remove_if(numberWords.begin(), numberWords.end(), [](const std::string& w) { return w == "to" || w == "frequency" || w == "on" || w == "at" || w == "the"; }), numberWords.end());
        double n = 0;
        if (!numberWords.empty() && ParseSpokenNumber(numberWords, n)) {
            const bool hasPoint = Has(words, "point") || Has(words, "dot") || Has(words, "decimal") || std::any_of(words.begin(), words.end(), [](const std::string& w) { return w.find('.') != std::string::npos; });
            const bool kilo = unit == "kilohertz" || unit == "khz" || unit == "kay" || unit == "kilocycles";
            double mhz = kilo ? n / 1000.0 : (unit == "megahertz" || unit == "mhz" || unit == "meg" || unit == "megs") ? n : (n >= 1000 ? n / 1000.0 : n);
            if (!triggered && !hasPoint && unit.empty()) return {};   // a bare number is not a command
            if (mhz >= 0.1 && mhz <= 60.0) return Make(VoiceAction::TuneFrequency, mhz);
            return {};
        }
    }

    // A frequency question.
    if (Has(words, "frequency") || HasPhrase(words, {"where", "am", "i"})) return Make(VoiceAction::ReadFrequency);
    return {};
}

std::string VoiceCommandHelpText() {
    return "Hold F12, say a command, and let go. You can say: "
           "tune to seven point one nine five. Forty metres. Next band. Previous band. "
           "Upper sideband, lower sideband, C W, A M, F M. "
           "Up one kilohertz. Down a hundred hertz. "
           "Volume up. Volume down. Volume fifty. Mute. Unmute. "
           "Noise reduction on or off. Noise blanker on or off. Auto notch on or off. Narrower. Wider. "
           "What is the frequency. What is the signal. Status. "
           "Replay thirty seconds. Stop replay. Band conditions. "
           "What did they say. Who is on. Captions on or off. Translation on or off. "
           "Repeat. Stop. Help. "
           "Voice control never transmits: use your normal push to talk for that.";
}

} // namespace hl2::translate
