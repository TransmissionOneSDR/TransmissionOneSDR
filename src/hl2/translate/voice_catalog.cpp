#include "hl2/translate/voice_catalog.hpp"

namespace hl2::translate {

namespace {

// modelFileApproxMegabytes - 2026-10-03, real bug found live (user: "voice
// translation downloading but wont install"): both archives download and
// unpack completely correctly, but VoiceModelInstalled used to check the
// single extracted model file against approxMegabytes (the WHOLE archive's
// own download size, which also bundles dictionaries/lexicons/voices.bin),
// so the check always failed even on a perfect install. Real sizes
// confirmed by downloading both archives and inspecting the actual
// extracted model.onnx/model.int8.onnx file sizes directly: 325,560,556
// bytes (~310 MB) and 114,203,756 bytes (~109 MB) respectively - values
// below are set with headroom under those real numbers, same "approx, not
// exact" convention approxMegabytes above already uses.
const TtsModelInfo kModels[] = {
    {"kokoro", "Kokoro v1.0 - full quality, most natural (350 MB)", "kokoro-multi-lang-v1_0.tar.bz2",
     "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/kokoro-multi-lang-v1_0.tar.bz2",
     "kokoro-multi-lang-v1_0", "model.onnx", 350, 300,
     "554078e536e7f426be00f3bda601307dbc26b3baa3607af962abe61fe167c25c"},
    {"kokoro-int8", "Kokoro v1.0 - compressed, smaller and faster (132 MB)", "kokoro-int8-multi-lang-v1_0.tar.bz2",
     "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/kokoro-int8-multi-lang-v1_0.tar.bz2",
     "kokoro-int8-multi-lang-v1_0", "model.int8.onnx", 132, 100,
     "986f8279096a8feeba7debbb229c9d878cb52caed46ad53279b2a0557bf121d7"},
};

// Speaker numbers are those of the Kokoro v1.0 model in sherpa-onnx (read from the model's own id2speaker table).
const VoiceInfo kEnglishVoices[] = {
    {3, "Heart - US woman (most natural)"},
    {2, "Bella - US woman"},
    {6, "Nicole - US woman, calm"},
    {9, "Sarah - US woman"},
    {10, "Sky - US woman"},
    {7, "Nova - US woman"},
    {1, "Aoede - US woman"},
    {5, "Kore - US woman"},
    {4, "Jessica - US woman"},
    {8, "River - US woman"},
    {0, "Alloy - US woman"},
    {21, "Emma - British woman"},
    {22, "Isabella - British woman"},
    {20, "Alice - British woman"},
    {23, "Lily - British woman"},
    {16, "Michael - US man"},
    {11, "Adam - US man"},
    {12, "Echo - US man"},
    {13, "Eric - US man"},
    {15, "Liam - US man"},
    {17, "Onyx - US man, deep"},
    {18, "Puck - US man"},
    {14, "Fenrir - US man"},
    {26, "George - British man"},
    {27, "Lewis - British man"},
    {24, "Daniel - British man"},
    {25, "Fable - British man"},
};

const TxLanguage kTxLanguages[] = {
    {"fr", "French"}, {"es", "Spanish"}, {"it", "Italian"}, {"pt", "Portuguese"}, {"hi", "Hindi"}, {"zh", "Chinese"},
};

// Kokoro v1.0 speaker numbers (from the model's id2speaker table).
const VoiceInfo kFrench[] = {{30, "Siwis - French woman"}};
const VoiceInfo kSpanish[] = {{28, "Dora - Spanish woman"}, {29, "Alex - Spanish man"}};
const VoiceInfo kItalian[] = {{35, "Sara - Italian woman"}, {36, "Nicola - Italian man"}};
const VoiceInfo kPortuguese[] = {{42, "Dora - Brazilian woman"}, {43, "Alex - Brazilian man"}};
const VoiceInfo kHindi[] = {{31, "Alpha - Hindi woman"}, {32, "Beta - Hindi woman"}, {33, "Omega - Hindi man"}, {34, "Psi - Hindi man"}};
const VoiceInfo kChinese[] = {{45, "Xiaobei - Chinese woman"}, {46, "Xiaoni - Chinese woman"}, {47, "Xiaoxiao - Chinese woman"},
                          {48, "Xiaoyi - Chinese woman"}, {49, "Yunjian - Chinese man"}, {50, "Yunxi - Chinese man"},
                          {51, "Yunxia - Chinese man"}, {52, "Yunyang - Chinese man"}};

} // namespace

std::span<const TtsModelInfo> TtsModels() { return kModels; }

const TtsModelInfo& FindTtsModel(std::string_view id) {
    for (const auto& model : kModels) {
        if (id == model.id) return model;
    }
    return kModels[0];
}

std::span<const VoiceInfo> EnglishVoices() { return kEnglishVoices; }

std::span<const TxLanguage> TxLanguages() { return kTxLanguages; }

std::span<const VoiceInfo> VoicesForLanguage(std::string_view code) {
    if (code == "fr") return kFrench;
    if (code == "es") return kSpanish;
    if (code == "it") return kItalian;
    if (code == "pt") return kPortuguese;
    if (code == "hi") return kHindi;
    if (code == "zh") return kChinese;
    return {};
}

} // namespace hl2::translate
