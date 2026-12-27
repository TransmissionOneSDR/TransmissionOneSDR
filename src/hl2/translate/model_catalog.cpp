#include "hl2/translate/model_catalog.hpp"

#include <array>

namespace hl2::translate {

namespace {


const std::array<WhisperModelInfo, 8> kModels = {{
    {"base", "Base - fastest, modest accuracy (142 MB)", "ggml-base.bin",
     "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin", 142,
     "60ed5bc3dd14eea856493d334349b405782ddcaf0028d4b5df4088345fba2efe"},
    {"small", "Small - good all-round choice, works on any PC (466 MB)", "ggml-small.bin",
     "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin", 466,
     "1be3a9b2063867b937e64e2ec7483364a79917e157fa98c5d94b5c1fffea987b"},
    {"medium-q5", "Medium (compressed) - better accuracy, slower (539 MB)", "ggml-medium-q5_0.bin",
     "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium-q5_0.bin", 539,
     "19fea4b380c3a618ec4723c3eef2eb785ffba0d0538cf43f8f235e7b3b34220f"},
    {"large-v3-turbo-q5", "Large v3 turbo (compressed) - best accuracy, needs a graphics card (574 MB)",
     "ggml-large-v3-turbo-q5_0.bin",
     "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3-turbo-q5_0.bin", 574,
     "394221709cd5ad1f40c46e6031ca61bce88931e6e088c188294c6d5a55ffa7e2"},
    {"large-v3", "Large v3 (full precision) - most accurate on weak signals, needs a strong graphics card (3.1 GB)",
     "ggml-large-v3.bin",
     "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-large-v3.bin", 3095,
     "64d182b440b98d5203c4f9bd541544d84c605196c4f7b845dfa11fb23594d1e2"},
    {"parakeet-v2-int8", "NVIDIA Parakeet v2 (compressed) - fast, very accurate, English only (482 MB)",
     "sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8.tar.bz2",
     "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8.tar.bz2", 482,
     "32138e576b4f074155bb3c51f3a7c242c741948b5fce2c6e670cfbf43ccd4775",
     SpeechEngine::NemoTransducer, "sherpa-onnx-nemo-parakeet-tdt-0.6b-v2-int8", "encoder.int8.onnx", 620},
    {"parakeet-v3-int8", "NVIDIA Parakeet v3 (compressed) - fast, 25 European languages, set the spoken language (487 MB)",
     "sherpa-onnx-nemo-parakeet-tdt-0.6b-v3-int8.tar.bz2",
     "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-nemo-parakeet-tdt-0.6b-v3-int8.tar.bz2", 487,
     "45894326b0394a80b928be7f80dad937e94275acd0ebbd8de356c95f4d539f9d",
     SpeechEngine::NemoTransducer, "sherpa-onnx-nemo-parakeet-tdt-0.6b-v3-int8", "encoder.int8.onnx", 620},
    {"canary-180m-int8", "NVIDIA Canary 180M Flash (compressed) - small and fast, English/Spanish/German/French, set the spoken language (154 MB)",
     "sherpa-onnx-nemo-canary-180m-flash-en-es-de-fr-int8.tar.bz2",
     "https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/sherpa-onnx-nemo-canary-180m-flash-en-es-de-fr-int8.tar.bz2", 154,
     "7a38ed8b13f014ad632b09ff8d22e0c6f1359dd046af9235d281dfae841b9ab9",
     SpeechEngine::NemoCanary, "sherpa-onnx-nemo-canary-180m-flash-en-es-de-fr-int8", "encoder.int8.onnx", 120},
}};

const LanguageInfo kLanguages[] = {
    {"auto", "Detect automatically"},
    {"en", "English"}, {"zh", "Chinese"}, {"de", "German"}, {"es", "Spanish"}, {"ru", "Russian"},
    {"ko", "Korean"}, {"fr", "French"}, {"ja", "Japanese"}, {"pt", "Portuguese"}, {"tr", "Turkish"},
    {"pl", "Polish"}, {"ca", "Catalan"}, {"nl", "Dutch"}, {"ar", "Arabic"}, {"sv", "Swedish"},
    {"it", "Italian"}, {"id", "Indonesian"}, {"hi", "Hindi"}, {"fi", "Finnish"}, {"vi", "Vietnamese"},
    {"he", "Hebrew"}, {"uk", "Ukrainian"}, {"el", "Greek"}, {"ms", "Malay"}, {"cs", "Czech"},
    {"ro", "Romanian"}, {"da", "Danish"}, {"hu", "Hungarian"}, {"ta", "Tamil"}, {"no", "Norwegian"},
    {"th", "Thai"}, {"ur", "Urdu"}, {"hr", "Croatian"}, {"bg", "Bulgarian"}, {"lt", "Lithuanian"},
    {"la", "Latin"}, {"mi", "Maori"}, {"ml", "Malayalam"}, {"cy", "Welsh"}, {"sk", "Slovak"},
    {"te", "Telugu"}, {"fa", "Persian"}, {"lv", "Latvian"}, {"bn", "Bengali"}, {"sr", "Serbian"},
    {"az", "Azerbaijani"}, {"sl", "Slovenian"}, {"kn", "Kannada"}, {"et", "Estonian"}, {"mk", "Macedonian"},
    {"br", "Breton"}, {"eu", "Basque"}, {"is", "Icelandic"}, {"hy", "Armenian"}, {"ne", "Nepali"},
    {"mn", "Mongolian"}, {"bs", "Bosnian"}, {"kk", "Kazakh"}, {"sq", "Albanian"}, {"sw", "Swahili"},
    {"gl", "Galician"}, {"mr", "Marathi"}, {"pa", "Punjabi"}, {"si", "Sinhala"}, {"km", "Khmer"},
    {"sn", "Shona"}, {"yo", "Yoruba"}, {"so", "Somali"}, {"af", "Afrikaans"}, {"oc", "Occitan"},
    {"ka", "Georgian"}, {"be", "Belarusian"}, {"tg", "Tajik"}, {"sd", "Sindhi"}, {"gu", "Gujarati"},
    {"am", "Amharic"}, {"yi", "Yiddish"}, {"lo", "Lao"}, {"uz", "Uzbek"}, {"fo", "Faroese"},
    {"ht", "Haitian Creole"}, {"ps", "Pashto"}, {"tk", "Turkmen"}, {"nn", "Nynorsk"}, {"mt", "Maltese"},
    {"sa", "Sanskrit"}, {"lb", "Luxembourgish"}, {"my", "Myanmar (Burmese)"}, {"bo", "Tibetan"}, {"tl", "Tagalog"},
    {"mg", "Malagasy"}, {"as", "Assamese"}, {"tt", "Tatar"}, {"haw", "Hawaiian"}, {"ln", "Lingala"},
    {"ha", "Hausa"}, {"ba", "Bashkir"}, {"jw", "Javanese"}, {"su", "Sundanese"},
};

} // namespace

std::span<const WhisperModelInfo> WhisperModels() { return kModels; }

const WhisperModelInfo& FindWhisperModel(std::string_view id) {
    for (const auto& model : kModels) {
        if (id == model.id) return model;
    }
    return kModels[1]; // "small"
}

std::string WhisperModelPath(const std::string& modelsFolder, const WhisperModelInfo& model) {
    std::string path = modelsFolder;
    if (!path.empty() && path.back() != '/' && path.back() != '\\') path.push_back('/');
    return path + model.fileName;
}

std::span<const LanguageInfo> SpokenLanguages() { return std::span<const LanguageInfo>(kLanguages); }

std::string LanguageName(std::string_view code) {
    for (const auto& language : kLanguages) {
        if (code == language.code) return language.name;
    }
    return std::string(code);
}

} // namespace hl2::translate
