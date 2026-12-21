#include "hl2/translate/text_translator.hpp"

#include "hl2/translate/model_catalog.hpp"

#include <algorithm>
#include <array>
#include <list>
#include <unordered_map>
#include <mutex>
#include <thread>
#include <vector>

#ifdef HL2_HAVE_LLAMA
#include <ggml-backend.h>
#include <llama.h>
#endif

namespace hl2::translate {

namespace {

const std::array<TranslationModelInfo, 2> kModels = {{
    {"translategemma-4b", "TranslateGemma 4B - fast, good quality (2.5 GB)", "translategemma-4b-it-Q4_K_M.gguf",
     "https://huggingface.co/bullerwins/translategemma-4b-it-GGUF/resolve/main/translategemma-4b-it-Q4_K_M.gguf", 2375,
     "7f7357c14abd9da4eb200b38b05da502cd6e10d7e1d403fbc9f78c19f3209b72"},
    {"translategemma-12b", "TranslateGemma 12B - best quality, needs a graphics card (7.3 GB)",
     "translategemma-12b-it-Q4_K_M.gguf",
     "https://huggingface.co/bullerwins/translategemma-12b-it-GGUF/resolve/main/translategemma-12b-it-Q4_K_M.gguf", 6962,
     "9196d728812afbf5efc10b539298585725edc3a4ecc092c22fdde5bbaf41879e"},
}};

} // namespace

std::span<const TranslationModelInfo> TranslationModels() { return kModels; }

const TranslationModelInfo& FindTranslationModel(std::string_view id) {
    for (const auto& model : kModels) {
        if (id == model.id) return model;
    }
    return kModels[0];
}

std::string BuildTranslateGemmaPrompt(std::string_view text, std::string_view fromName, std::string_view fromCode,
                                      std::string_view toName, std::string_view toCode) {
    // Verbatim from the model's own chat template (tokenizer.chat_template in the GGUF), text branch.
    std::string p = "<start_of_turn>user\nYou are a professional ";
    p += fromName; p += " ("; p += fromCode; p += ") to "; p += toName; p += " ("; p += toCode; p += ") translator. ";
    p += "Your goal is to accurately convey the meaning and nuances of the original "; p += fromName;
    p += " text while adhering to "; p += toName; p += " grammar, vocabulary, and cultural sensitivities.\n";
    p += "Produce only the "; p += toName; p += " translation, without any additional explanations or commentary. ";
    p += "Please translate the following "; p += fromName; p += " text into "; p += toName; p += ":\n\n\n";
    // The template trims the text; do the same.
    std::string_view t = text;
    while (!t.empty() && (t.front() == ' ' || t.front() == '\n' || t.front() == '\t' || t.front() == '\r')) t.remove_prefix(1);
    while (!t.empty() && (t.back() == ' ' || t.back() == '\n' || t.back() == '\t' || t.back() == '\r')) t.remove_suffix(1);
    p += t;
    p += "<end_of_turn>\n<start_of_turn>model\n";
    return p;
}

std::string CleanTranslation(std::string_view raw) {
    std::string s(raw);
    for (const char* marker : {"<end_of_turn>", "<eos>", "<start_of_turn>"}) {
        for (auto pos = s.find(marker); pos != std::string::npos; pos = s.find(marker)) s.erase(pos, std::string_view(marker).size());
    }
    auto isSpace = [](unsigned char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r'; };
    while (!s.empty() && isSpace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && isSpace(static_cast<unsigned char>(s.back()))) s.pop_back();
    // Collapse internal line breaks: this is one spoken sentence or two, not a document.
    std::string out;
    bool pendingSpace = false;
    for (unsigned char c : s) {
        if (c == '\n' || c == '\r' || c == '\t') { pendingSpace = true; continue; }
        if (c == ' ') { pendingSpace = true; continue; }
        if (pendingSpace && !out.empty()) out.push_back(' ');
        pendingSpace = false;
        out.push_back(static_cast<char>(c));
    }
    return out;
}

#ifdef HL2_HAVE_LLAMA

namespace {

class LlamaTranslator final : public ITextTranslator {
public:
    LlamaTranslator(llama_model* model, llama_context* context, int contextSize)
        : _model(model), _context(context), _contextSize(contextSize) {}
    ~LlamaTranslator() override {
        if (_context) llama_free(_context);
        if (_model) llama_model_free(_model);
    }

    std::optional<std::string> Translate(std::string_view text, std::string_view fromCode, std::string_view toCode) override {
        std::lock_guard lock(_mutex);
        if (text.empty()) return std::string();

        const std::string prompt = BuildTranslateGemmaPrompt(text, LanguageNameFor(fromCode), fromCode, LanguageNameFor(toCode), toCode);
        const llama_vocab* vocab = llama_model_get_vocab(_model);

        // Tokenise (adds the start-of-text token; parses <start_of_turn> etc. as the special tokens they are).
        std::vector<llama_token> tokens(prompt.size() + 16);
        int n = llama_tokenize(vocab, prompt.c_str(), static_cast<int32_t>(prompt.size()), tokens.data(),
                               static_cast<int32_t>(tokens.size()), true, true);
        if (n < 0) {
            tokens.resize(static_cast<std::size_t>(-n));
            n = llama_tokenize(vocab, prompt.c_str(), static_cast<int32_t>(prompt.size()), tokens.data(),
                               static_cast<int32_t>(tokens.size()), true, true);
        }
        if (n <= 0) return std::nullopt;
        tokens.resize(static_cast<std::size_t>(n));
        const int maxNew = 256;
        if (n + maxNew > _contextSize) return std::nullopt; // the sentence is far too long for one transmission

        llama_memory_clear(llama_get_memory(_context), true);

        llama_sampler* sampler = llama_sampler_chain_init(llama_sampler_chain_default_params());
        llama_sampler_chain_add(sampler, llama_sampler_init_greedy()); // deterministic: the same sentence, the same translation

        std::string output;
        llama_batch batch = llama_batch_get_one(tokens.data(), static_cast<int32_t>(tokens.size()));
        bool failed = false;
        // Declared outside the loop: `batch` points at it, and the next iteration's llama_decode reads through that pointer before `next` is
        // assigned again. Declared inside, the pointer referred to an object whose lifetime had already ended.
        llama_token next = 0;
        for (int i = 0; i < maxNew; ++i) {
            if (llama_decode(_context, batch) != 0) { failed = true; break; }
            next = llama_sampler_sample(sampler, _context, -1);
            if (llama_vocab_is_eog(vocab, next)) break;
            char piece[256];
            const int len = llama_token_to_piece(vocab, next, piece, sizeof(piece), 0, false);
            if (len > 0) output.append(piece, static_cast<std::size_t>(len));
            batch = llama_batch_get_one(&next, 1);
        }
        llama_sampler_free(sampler);
        if (failed) return std::nullopt;
        return CleanTranslation(output);
    }

private:
    static std::string LanguageNameFor(std::string_view code);

    llama_model* _model;
    llama_context* _context;
    int _contextSize;
    std::mutex _mutex;
};

// The names TranslateGemma's own template uses for the codes this program offers.
std::string LlamaTranslator::LanguageNameFor(std::string_view code) {
    struct Entry { const char* code; const char* name; };
    static const Entry kNames[] = {
        {"en", "English"}, {"fr", "French"}, {"de", "German"}, {"es", "Spanish"}, {"it", "Italian"}, {"pt", "Portuguese"},
        {"nl", "Dutch"}, {"pl", "Polish"}, {"ru", "Russian"}, {"uk", "Ukrainian"}, {"cs", "Czech"}, {"sk", "Slovak"},
        {"hu", "Hungarian"}, {"ro", "Romanian"}, {"bg", "Bulgarian"}, {"el", "Greek"}, {"tr", "Turkish"}, {"ar", "Arabic"},
        {"he", "Hebrew"}, {"hi", "Hindi"}, {"ja", "Japanese"}, {"ko", "Korean"}, {"zh", "Chinese"}, {"id", "Indonesian"},
        {"vi", "Vietnamese"}, {"th", "Thai"}, {"fi", "Finnish"}, {"sv", "Swedish"}, {"no", "Norwegian"}, {"da", "Danish"},
        {"ca", "Catalan"}, {"sr", "Serbian"}, {"hr", "Croatian"}, {"sl", "Slovenian"}, {"lt", "Lithuanian"}, {"lv", "Latvian"},
        {"et", "Estonian"}, {"ms", "Malay"}, {"fa", "Persian"}, {"bn", "Bengali"}, {"ta", "Tamil"}, {"ur", "Urdu"},
    };
    for (const auto& e : kNames) {
        if (code == e.code) return e.name;
    }
    return LanguageName(code); // any other language Whisper can recognise (the catalogue's English name)
}

} // namespace

bool TextTranslationAvailable() { return true; }

std::shared_ptr<ITextTranslator> LoadLlamaTranslator(const std::string& modelPath, int threads, std::string& error) {
    static std::once_flag once;
    std::call_once(once, [] {
        ggml_backend_load_all(); // finds the Vulkan (graphics card) and processor back ends next to the program
        llama_backend_init();
        llama_log_set([](ggml_log_level, const char*, void*) {}, nullptr); // keep the console quiet
    });

    llama_model_params modelParams = llama_model_default_params();
    modelParams.n_gpu_layers = 999; // everything on the graphics card when there is one; ignored on a CPU-only build
    llama_model* model = llama_model_load_from_file(modelPath.c_str(), modelParams);
    if (!model) {
        modelParams.n_gpu_layers = 0; // the card could not hold it: try the processor
        model = llama_model_load_from_file(modelPath.c_str(), modelParams);
    }
    if (!model) {
        error = "Could not load the translation model: " + modelPath;
        return nullptr;
    }

    if (threads <= 0) {
        const unsigned hardware = std::thread::hardware_concurrency();
        threads = static_cast<int>(std::clamp<unsigned>(hardware / 2, 2u, 8u));
    }
    constexpr int kContext = 1024;
    llama_context_params contextParams = llama_context_default_params();
    contextParams.n_ctx = kContext;
    contextParams.n_batch = kContext;
    contextParams.n_threads = threads;
    contextParams.n_threads_batch = threads;
    contextParams.no_perf = true;
    llama_context* context = llama_init_from_model(model, contextParams);
    if (!context) {
        llama_model_free(model);
        error = "Could not start the translation model (not enough memory?).";
        return nullptr;
    }
    return std::make_shared<LlamaTranslator>(model, context, kContext);
}

#else // !HL2_HAVE_LLAMA

bool TextTranslationAvailable() { return false; }

std::shared_ptr<ITextTranslator> LoadLlamaTranslator(const std::string&, int, std::string& error) {
    error = "This build of the program does not include the translation engine.";
    return nullptr;
}

#endif

std::string StripTranslatorChatter(std::string_view translation, std::string_view original) {
    std::string s(translation);
    auto lower = [](std::string x) {
        for (auto& c : x) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return x;
    };
    auto trim = [](std::string& x) {
        while (!x.empty() && std::isspace(static_cast<unsigned char>(x.front()))) x.erase(x.begin());
        while (!x.empty() && std::isspace(static_cast<unsigned char>(x.back()))) x.pop_back();
    };
    trim(s);

    // "Here's the translation: ..." / "Here is what is happening: ..." - keep what follows the colon.
    {
        const std::string head = lower(s.substr(0, 60));
        const bool lead = head.rfind("here's", 0) == 0 || head.rfind("here is", 0) == 0 || head.rfind("here are", 0) == 0 ||
                          head.rfind("translation:", 0) == 0 || head.rfind("english translation", 0) == 0;
        const auto colon = s.find(':');
        if (lead && colon != std::string::npos && colon < 60) {
            s.erase(0, colon + 1);
            trim(s);
        }
    }

    // Quotation marks wrapped round the whole sentence (and only there), unless the speaker's own text was quoted.
    auto stripPair = [&](std::string_view open, std::string_view close) {
        if (s.size() > open.size() + close.size() && s.compare(0, open.size(), open) == 0 &&
            s.compare(s.size() - close.size(), close.size(), close) == 0) {
            const std::string inner = s.substr(open.size(), s.size() - open.size() - close.size());
            if (inner.find(open) == std::string::npos && inner.find(close) == std::string::npos) {
                s = inner;
                trim(s);
            }
        }
    };
    if (original.find('"') == std::string_view::npos) {
        stripPair("\"", "\"");
        stripPair("\xE2\x80\x9C", "\xE2\x80\x9D");   // curly double quotes
    }

    // Explanatory notes in brackets that the speaker did not say, e.g. "RTTY (radio teletype)".
    if (original.find('(') == std::string_view::npos) {
        std::string out;
        int depth = 0;
        for (std::size_t i = 0; i < s.size(); ++i) {
            const char c = s[i];
            if (c == '(') {
                ++depth;
                while (!out.empty() && out.back() == ' ') out.pop_back();
                continue;
            }
            if (c == ')' && depth > 0) { --depth; continue; }
            if (depth == 0) out.push_back(c);
        }
        if (depth == 0) s = out;   // unbalanced brackets: leave the text alone rather than guess
        // A removed note can leave a space before punctuation.
        for (std::size_t i = 1; i < s.size();) {
            if (s[i - 1] == ' ' && (s[i] == '.' || s[i] == ',' || s[i] == '?' || s[i] == '!' || s[i] == ';')) s.erase(i - 1, 1);
            else ++i;
        }
    }
    trim(s);
    return s;
}

namespace {

// Remembers recent translations (least recently used goes first when full). Failures and empty results are never
// remembered, so a transient model error cannot be replayed as the answer.
class CachingTranslator final : public ITextTranslator {
public:
    CachingTranslator(std::shared_ptr<ITextTranslator> inner, std::size_t capacity)
        : _inner(std::move(inner)), _capacity(std::max<std::size_t>(capacity, 1)) {}

    std::optional<std::string> Translate(std::string_view text, std::string_view fromCode, std::string_view toCode) override {
        std::string key;
        key.reserve(text.size() + fromCode.size() + toCode.size() + 2);
        key.append(fromCode).push_back('\n');
        key.append(toCode).push_back('\n');
        key.append(text);
        {
            std::lock_guard lock(_mutex);
            if (auto it = _index.find(key); it != _index.end()) {
                _order.splice(_order.begin(), _order, it->second); // most recently used
                return it->second->second;
            }
        }
        // Not holding the lock while the (slow) model runs; two identical concurrent requests may both translate, harmlessly.
        auto result = _inner->Translate(text, fromCode, toCode);
        if (result && !result->empty()) {
            std::lock_guard lock(_mutex);
            if (_index.find(key) == _index.end()) {
                _order.emplace_front(key, *result);
                _index[key] = _order.begin();
                while (_order.size() > _capacity) {
                    _index.erase(_order.back().first);
                    _order.pop_back();
                }
            }
        }
        return result;
    }

private:
    using Entry = std::pair<std::string, std::string>;
    std::shared_ptr<ITextTranslator> _inner;
    std::size_t _capacity;
    std::mutex _mutex;
    std::list<Entry> _order;
    std::unordered_map<std::string, std::list<Entry>::iterator> _index;
};

} // namespace

std::shared_ptr<ITextTranslator> MakeCachingTranslator(std::shared_ptr<ITextTranslator> inner, std::size_t capacity) {
    if (!inner) return nullptr;
    return std::make_shared<CachingTranslator>(std::move(inner), capacity);
}

} // namespace hl2::translate
