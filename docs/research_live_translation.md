# Research: live language translation for transmit and receive

Written 2026-09-25. Question: can Transmission One SDR let an English-speaking operator **transmit in another language**
and **hear or read the other station's language as English**? Short answer: yes, with entirely local, free software,
as a turn-based ("say a sentence, then it is sent translated") feature. Word-for-word simultaneous interpreting over
HF is not realistic; sentence-by-sentence is.

## The pipeline

Both directions use the same three parts, run on your own PC (an RTX 3060-class GPU is plenty; a modern CPU also works
with smaller models):

1. **Speech recognition (ASR)** - audio in, text out.
2. **Machine translation (MT)** - text in one language, text out in another.
3. **Text-to-speech (TTS)** - text in, natural-sounding audio out.

### Receive (their language -> English)
`RX audio (after demodulation and noise reduction) -> voice-activity detection -> ASR -> [MT] -> captions and/or English TTS`

- **Easiest first step:** Whisper can do "speech in any of ~99 languages -> English text" in a single step (its built-in
  *translate* task), so no separate MT model is needed for receive. Show the result as captions in a window.
- Later: speak the English text with TTS through a second audio path (with the original audio ducked), or send it to a
  virtual audio cable.

### Transmit (English -> their language)
`Mic -> VAD -> ASR (English) -> MT (en -> target) -> TTS in target language -> TX audio chain -> PTT`

- Works as **push-to-translate**: you speak, release, the text is translated and spoken into the transmitter. Expect
  roughly 1-3 seconds after you stop talking (recognition ~0.3-1 s on a GPU, translation ~0.1-0.3 s, speech ~0.2-0.5 s).
  Published simultaneous-translation systems report 1.2-3.0 s end to end, so this is in line with the state of the art.
- Strongly recommended: **show the translated text and let the operator confirm before it goes out**, at least at
  first. Machine translation makes mistakes, and the licensee is responsible for what is transmitted.
- The synthesised speech is clean and can be band-limited to the SSB passband, so it carries well over HF.
- The program already has the hooks needed: a TX audio path that can take audio from a virtual cable, the TX processing
  chain, PTT control and the DIGU/FreeDV audio routing.

## Software options

| Job | Option | Licence | Notes |
|---|---|---|---|
| ASR | **whisper.cpp** | MIT | C/C++, no Python, CUDA supported. Multilingual models, built-in *translate to English*. |
| ASR | **faster-whisper** (CTranslate2) | MIT | About 4x faster than the reference implementation on GPU; Python. |
| ASR + TTS + VAD | **sherpa-onnx** | Apache-2.0 | One C++ library for recognition, speech synthesis and voice-activity detection on Windows, using ONNX Runtime. Can run Whisper models. A good single dependency for a C++ app. |
| MT | **Opus-MT** (Marian) via **CTranslate2** | CC-BY 4.0 (models), MIT (runtime) | One small model (~75 MB) per language pair; fast on CPU or GPU; commercial use allowed. |
| MT | **MADLAD-400** (3B) | Apache-2.0 | One model covering 400+ languages; larger and slower. |
| MT | NLLB-200 | **CC-BY-NC 4.0** | Very good quality and 200 languages, but the licence is non-commercial only. Fine for personal ham use; do not bundle it in an installer. |
| End-to-end | SeamlessM4T v2 / SeamlessStreaming | **CC-BY-NC 4.0** | Speech-to-speech in one model; same non-commercial restriction. |
| TTS | **Piper** | GPL-3.0 (current repository) | Fast, local, about 175 voices in some 56 language variants. Licence is compatible with this GPL program. |
| TTS | **Kokoro-82M** | Apache-2.0 | Small, good quality, 8 languages. |
| Cloud | Azure Speech Translation, Google, DeepL, OpenAI realtime | commercial | Simple and high quality, but needs internet, adds latency, costs money and sends your audio to a third party. Best kept as an optional plug-in, not the default. |

**Recommendation:** whisper.cpp or sherpa-onnx for ASR, Opus-MT via CTranslate2 (or MADLAD for rare languages) for
translation, and Piper or Kokoro for speech. All are permissively or GPL licensed and run offline. **Download models
on demand** rather than bundling them, which keeps the installer small and the licences clean (and lets users choose
NLLB if they accept its non-commercial terms).

## Problems to plan for

- **HF audio quality.** SSB audio is narrow (about 300-2700 Hz) and noisy, with fading. Whisper degrades gracefully but
  still makes more mistakes than on clean speech. One study tested Whisper on band-limited SSB speech at various SNRs in
  the paper introducing RADE (the digital-voice codec this program already supports); FreeDV/RADE audio would give the
  recogniser a much cleaner signal than SSB. Feeding ASR from the audio *after* noise reduction (NR2 or NNR) should
  help; this needs testing on real off-air recordings.
- **Hallucinations.** Whisper can invent text from silence or noise. Use voice-activity detection, a no-speech
  threshold, and do not feed it previous text as context.
- **Callsigns, numbers and ham jargon.** ASR often mangles callsigns and phonetics. Use a prompt or hot-word list
  (CQ, QSL, QTH, 73, phonetic alphabet), never translate callsigns, numbers or Q-codes, and consider showing the
  original-language transcript next to the translation.
- **Turn-taking.** Half-duplex HF works well with sentence-level translation; a "translating..." indicator and a
  clear end-of-speech marker help the other operator.
- **Model size and start-up.** Whisper medium or large-v3-turbo runs in real time on an RTX 3060; smaller models
  suit CPU-only PCs. Load models once and keep them resident.

## Regulations - check before transmitting machine-translated speech

Amateur rules differ by country and licence class, and this is not legal advice. Points to check:

- **Codes and obscured meaning.** In the US, FCC Part 97 section 97.113 prohibits messages "encoded for the purpose of
  obscuring their meaning". Translation into another language is not encryption, but confirm how your regulator
  treats it and be ready to explain it.
- **Station identification.** US section 97.119 allows identification by "a phone emission in the English language"
  (or other authorised methods). Whatever the rules are for you, identify the station yourself in the required way
  rather than relying on translated speech.
- **Responsibility and control.** The control operator/licensee remains responsible for every transmission, so keep a
  person present and in control, and use a confirmation step.
- **UK (Ofcom) licence conditions.** The current conditions booklet and guidance are on the Ofcom website; the
  clauses on the language and coding of messages, identification, unattended/automatic operation and third-party
  messages should be read for your licence before this feature is used on air. (The text could not be extracted
  automatically for this note, so no clause numbers are quoted here.)
- Announce that speech is machine-translated, so the other station knows to expect mistakes.

## Status and decisions (updated 2026-09-25)

- **Built - step 1, receive captions.** View > Live Translation shows captions for receiver 1 using whisper.cpp
  (MIT), running on the CPU. The utterance segmenter, caption pipeline, model catalogue and hallucination filter are in
  `include/hl2/translate` and are unit tested; a real-model check is available with `hl2_tests "[.whisper]"`. On a test
  phrase the `base` model recognised 7.6 s of audio in about 1.2 s on the CPU. The translate-to-English mode has not been
  exercised on real foreign-language audio yet.
- **Speed on this PC (measured):** 7.6 s of speech recognised in 1.2 s (Base, CPU), 4.1 s (Small, CPU), 26 s (Large v3 turbo, CPU) - and 0.17 s (Small) and 0.43 s (Large v3 turbo) on the RTX 3060 through Vulkan, which is now built in (`whisper-cpp[vulkan]`; falls back to the processor when no GPU is found). The Kokoro voice speaks 5 s of audio in 1.8 s on the CPU. The installer offers to download the models.
- **Languages.** Recognition and translate-to-English cover the ~99 languages Whisper knows (the window lists them all
  and can auto-detect). Accuracy is best for widely spoken languages and falls for rare ones. Spoken *output* (later
  steps) will be limited by the voice engine: Kokoro has 8 languages, Piper about 56 language variants, cloud voices
  more.
- **Voice for translated speech (decision).** The goal is the most human-sounding voice. Ranking for this program:
  1. **Kokoro-82M** (Apache-2.0) through sherpa-onnx - the best naturalness for its size, fully local and easy to embed in
     C++; 54 voices in 8 languages (English US/UK, French, Spanish, Italian, Portuguese, Hindi, Japanese, Chinese). The
     default for the first speaking release.
  2. **Chatterbox** (MIT, 23 languages, reported to be preferred over ElevenLabs in blind tests) - probably the most
     human local option and can match a chosen voice, but heavier (GPU) and Python-based, so it would run as an optional
     helper process.
  3. **Piper** (GPL-3.0) - many more languages, more robotic; used where Kokoro has no voice.
  4. **Cloud voices** (Azure neural/HD, ElevenLabs, OpenAI) - the most lifelike of all, but need internet, an account
     and send the text to a third party; an optional plug-in, off by default.
  The voice engine will sit behind one interface so voices can be chosen per language.
- **Built - step 2, spoken translation on receive** (Kokoro voice mixed into the speaker audio, radio ducked) and **step 3, transmit**:
  hold-to-speak dictation -> Whisper (English) -> TranslateGemma (llama.cpp, GPU) -> confirmation with editable text -> Kokoro voice
  in French, Spanish, Italian, Portuguese, Hindi or Chinese -> the synthesised speech replaces the microphone for one PTT
  transmission (same interlocks and unkey path as the phone remote). Round trip verified offline: for every one of the six languages
  Whisper recognised the spoken translation in the right language. On the RTX 3060 a sentence translates in about 0.3 s.
  Not yet exercised on air. Next: more voices for other languages (Piper), a GPU build of the voice, and receive+transmit in one QSO.

## Suggested build plan

1. **Receive captions (low risk, quick win):** tap the receive audio, add voice-activity detection, run Whisper with
   the translate-to-English task, show subtitles in a small window with the original-language text alongside.
2. **Receive speech:** speak the English text with TTS on a separate audio device, ducking or muting the original.
3. **Transmit, with confirmation:** English ASR -> MT -> text preview -> TTS -> TX audio chain and PTT, with a
   configurable per-sentence confirmation, target-language and voice choice, and a callsign/number pass-through list.
4. **Polish:** language auto-detection, per-band default languages, glossaries, saving transcripts to the logbook
   comment field, and an optional cloud back end.

Each step is a small, testable module (audio tap, VAD, ASR, MT, TTS as separate classes with unit tests on canned
audio and text), so it can be built without disturbing the existing receive and transmit code.

## Sources

- whisper.cpp overview and its translate option: https://www.promptquorum.com/power-local-llm/whisper-cpp-review
- faster-whisper (SYSTRAN): https://github.com/SYSTRAN/faster-whisper
- Whisper-Streaming (real-time transcription and translation): https://github.com/ufal/whisper_streaming
- sherpa-onnx (Apache-2.0; ASR, TTS, VAD; C++ API): https://github.com/k2-fsa/sherpa-onnx
- NLLB-200 licence (CC-BY-NC 4.0): https://huggingface.co/facebook/nllb-200-3.3B
- Opus-MT: https://github.com/Helsinki-NLP/Opus-MT
- MADLAD-400 (Apache-2.0): https://huggingface.co/google/madlad400-3b-mt
- SeamlessM4T v2 (CC-BY-NC 4.0): https://huggingface.co/facebook/seamless-m4t-v2-large
- Piper TTS (piper1-gpl, GPL-3.0): https://github.com/OHF-Voice/piper1-gpl
- Kokoro-82M (Apache-2.0): https://www.bentoml.com/blog/exploring-the-world-of-open-source-text-to-speech-models
- Real-time radio transcription with Whisper and SDRs: https://www.rtl-sdr.com/real-time-speech-to-text-from-radio-speech-via-dragonos-sdr4space-mosquitto-and-whispercpp/
- RADE paper (includes Whisper tests on band-limited SSB speech): https://arxiv.org/pdf/2505.06671
- Streaming speech-translation latency (IWSLT systems, Simulstream): https://arxiv.org/pdf/2512.17648
- FCC Part 97 text (97.113, 97.119): https://www.arrl.org/part-97-text
- Ofcom amateur radio licence conditions: https://www.ofcom.org.uk/siteassets/resources/documents/spectrum/emf/emf-amateur-licence-terms-and-conditions.pdf
