#include "hl2/translate/text_translator.hpp"

#include <cctype>
#include <cstring>
#include <string>

namespace hl2::translate {

namespace {
struct GlossaryEntry {
    const char* language;
    const char* term;        // lower case, UTF-8
    const char* english;
    bool atEndOnly;          // only when it ends the sentence (a turn-over phrase), never in the middle of ordinary speech
};

const GlossaryEntry kGlossary[] = {
    {"fr", "l'indicatif", "le callsign", false},
    {"fr", "indicatif", "callsign", false},
    {"fr", "je vous passe la main", "over", true},
    {"fr", "je passe la main", "over", true},
    {"es", "indicativo", "callsign", false},
    {"es", "cambio y fuera", "over and out", true},
    {"es", "cambio", "over", true},
    {"pt", "indicativo", "callsign", false},
    {"pt", "prefixo", "callsign", false},
    {"pt", "c\xC3\xA2mbio", "over", true},
    {"it", "nominativo", "callsign", false},
    {"it", "passo e chiudo", "over and out", true},
    {"it", "passo", "over", true},
    {"de", "ich gebe zur\xC3\xBC" "ck", "over", true},
    {"de", "rufzeichen", "callsign", false},
    {"nl", "roepletters", "callsign", false},
    {"nl", "roepnaam", "callsign", false},
    {"ru", "\xD0\xBF\xD0\xBE\xD0\xB7\xD1\x8B\xD0\xB2\xD0\xBD\xD0\xBE\xD0\xB9", "callsign", false},      // позывной
    {"ru", "\xD0\xBF\xD1\x80\xD0\xB8\xD1\x91\xD0\xBC", "over", true},                                    // приём
    {"ru", "\xD0\xBF\xD1\x80\xD0\xB8\xD0\xB5\xD0\xBC", "over", true},                                    // прием
    // ---- Amateur-radio vocabulary (2026-09-26). Words a translation model renders literally (a DX "spot" is not an advertisement,
    // "relais" is a repeater) or turn-over phrases it takes for ordinary speech ("adelante" is "go ahead", not "forward").
    {"fr", "spots", "DX spots", false},
    {"fr", "cluster", "DX cluster", false},
    {"fr", "relais", "repeater", false},
    {"fr", "balises", "beacons", false},
    {"fr", "balise", "beacon", false},
    {"fr", "\xC3\xA0 vous", "over", true},
    {"fr", "\xC3\xA0 toi", "over", true},
    {"fr", "je te passe la main", "over", true},
    {"fr", "je te repasse la main", "over", true},
    {"fr", "je vous repasse la main", "over", true},
    {"fr", "je vous rends la main", "over", true},
    {"es", "adelante", "go ahead", false},
    {"es", "spots", "DX spots", false},
    {"es", "cluster", "DX cluster", false},
    {"es", "cl\xC3\xBAster", "DX cluster", false},
    {"es", "balizas", "beacons", false},
    {"es", "baliza", "beacon", false},
    {"es", "cambio y corto", "over and out", true},
    {"pt", "c\xC3\xA2mbio final", "over and out", true},
    {"pt", "spots", "DX spots", false},
    {"pt", "baliza", "beacon", false},
    {"it", "avanti", "go ahead", false},
    {"de", "bitte kommen", "over", true},
    {"de", "kommen", "over", true},
    {"de", "rapport", "signal report", false},
    {"de", "gegenstation", "the other station", false},
    {"de", "spots", "DX spots", false},
    {"de", "cluster", "DX cluster", false},
    {"nl", "kom maar", "over", true},
    {"nl", "rapport", "signal report", false},
    {"ru", "\xD0\xBA\xD0\xBE\xD1\x80\xD1\x80\xD0\xB5\xD1\x81\xD0\xBF\xD0\xBE\xD0\xBD\xD0\xB4\xD0\xB5\xD0\xBD\xD1\x82", "the other station", false},  // корреспондент
    {"ru", "\xD1\x80\xD0\xB0\xD0\xBF\xD0\xBE\xD1\x80\xD1\x82", "signal report", false},                                                       // рапорт
};

bool IsWordByte(unsigned char c) { return c >= 0x80 || std::isalnum(c); }

char LowerAscii(char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); }
} // namespace

std::string ApplyRadioGlossary(std::string_view text, std::string_view fromCode) {
    std::string out(text);
    for (const auto& entry : kGlossary) {
        if (fromCode != entry.language) continue;
        const std::string term = entry.term;
        std::size_t pos = 0;
        while (pos + term.size() <= out.size()) {
            bool match = true;
            for (std::size_t k = 0; k < term.size() && match; ++k) match = LowerAscii(out[pos + k]) == term[k];
            if (match) {
                const std::size_t end = pos + term.size();
                const bool startsWord = pos == 0 || !IsWordByte(static_cast<unsigned char>(out[pos - 1]));
                const bool endsWord = end == out.size() || !IsWordByte(static_cast<unsigned char>(out[end]));
                bool ok = startsWord && endsWord;
                if (ok && entry.atEndOnly) {
                    for (std::size_t k = end; k < out.size() && ok; ++k) {
                        const unsigned char c = static_cast<unsigned char>(out[k]);
                        ok = std::isspace(c) || (c < 128 && std::ispunct(c));
                    }
                }
                if (ok) {
                    out.replace(pos, term.size(), entry.english);
                    pos += std::strlen(entry.english);
                    continue;
                }
            }
            ++pos;
        }
    }
    // "DX cluster" said in full must not become "DX DX cluster".
    for (std::size_t p = 0; p + 5 <= out.size();) {
        if (LowerAscii(out[p]) == 'd' && LowerAscii(out[p + 1]) == 'x' && out[p + 2] == ' ' && LowerAscii(out[p + 3]) == 'd' && LowerAscii(out[p + 4]) == 'x') out.erase(p, 3);
        else ++p;
    }
    return out;
}

} // namespace hl2::translate
