#include <catch2/catch_test_macros.hpp>

#include "download_checksum.hpp"

using hl2::gui::DownloadChecksum;

TEST_CASE("DownloadChecksum gives the SHA-256 of what was added, in chunks or all at once", "[download]") {
    DownloadChecksum whole;
    whole.Add("abc");
    const QString expected = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";   // SHA-256 of "abc"
    CHECK(whole.Hex() == expected);

    DownloadChecksum pieces;
    pieces.Add("a");
    pieces.Add("b");
    pieces.Add("c");
    CHECK(pieces.Hex() == expected);
}

TEST_CASE("DownloadChecksum::Matches compares case-insensitively and does not check an entry with no published checksum", "[download]") {
    const QString hex = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    CHECK(DownloadChecksum::Matches(hex, "BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD"));
    CHECK_FALSE(DownloadChecksum::Matches(hex, "00007816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"));
    CHECK_FALSE(DownloadChecksum::Matches(hex, "deadbeef"));
    CHECK(DownloadChecksum::Matches(hex, nullptr));
    CHECK(DownloadChecksum::Matches(hex, ""));
}

TEST_CASE("DownloadChecksum Reset starts a new file", "[download]") {
    DownloadChecksum sum;
    sum.Add("first file");
    sum.Reset();
    sum.Add("abc");
    CHECK(sum.Hex() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

#include <cctype>
#include <string>

#include "hl2/translate/model_catalog.hpp"
#include "hl2/translate/text_translator.hpp"
#include "hl2/translate/voice_catalog.hpp"

namespace {
bool IsSha256Hex(const char* text) {
    if (!text) return false;
    const std::string s(text);
    if (s.size() != 64) return false;
    for (char c : s) if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    return true;
}
}  // namespace

TEST_CASE("Every downloadable model carries a published SHA-256", "[download]") {
    for (const auto& m : hl2::translate::WhisperModels()) CHECK(IsSha256Hex(m.sha256));
    for (const auto& m : hl2::translate::TranslationModels()) CHECK(IsSha256Hex(m.sha256));
    for (const auto& m : hl2::translate::TtsModels()) CHECK(IsSha256Hex(m.sha256));
}
