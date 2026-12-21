# Third-party licences

Transmission One SDR is released under the GNU General Public License, version 3 or later (`Transmission-One-SDR-GPL-3.0.txt`).
It includes or links the components below, each under its own licence. The full texts are in this folder and are installed with the
program (in `docs\licenses`). `CREDITS.md` in the source tree lists who wrote what.

| Component | Licence text |
|---|---|
| WDSP (signal processing, Dr. Warren Pratt NR0V / TAPR OpenHPSDR) | `wdsp-LICENSE.txt` |
| FFTW | `fftw-GPL.txt` |
| codec2 / FreeDV (LGPL 2.1) | `codec2-LGPL-2.1.txt` |
| RADE, the original radae project (BSD 2-Clause) | `radae-RADE-BSD-2-Clause.txt` |
| RADE V1 and V2, official C code (radae_c, BSD 2-Clause) and its notices | `radae_c-BSD-2-Clause.txt` |
| Opus, including its neural network code (BSD 3-Clause) | `opus-BSD-3-Clause.txt` |
| r8brain-free-src resampler (MIT) | `r8brain-MIT.txt` |
| RNNoise, WebRTC gain control (BSD 3-Clause), libebur128 (MIT) | `rnnoise-BSD-3-Clause.txt`, `webrtc-agc-BSD-3-Clause.txt`, `libebur128-MIT.txt` |
| sherpa-onnx, ONNX Runtime, Kokoro voice model | `LICENSE-sherpa-onnx.txt`, `LICENSE-onnxruntime.txt`, `LICENSE-kokoro-model.txt` |
| whisper.cpp, ggml, llama.cpp | `vcpkg\whisper-cpp.txt`, `vcpkg\ggml.txt`, `vcpkg\llama-cpp.txt` |
| Qt 6 (LGPL 3) and its modules | `vcpkg\qtbase.txt`, `qtdeclarative`, `qtserialport`, `qtsvg`, `qtwebchannel`, `qtwebsockets`, `qtwebengine` |
| PortAudio, ASIO SDK, RtMidi | `vcpkg\portaudio.txt`, `vcpkg\asiosdk.txt`, `vcpkg\rtmidi.txt` |
| OpenSSL, SQLite, zlib, zstd, lz4, bzip2, brotli, expat, PCRE2 | `vcpkg\*.txt` |
| FreeType, HarfBuzz, ICU, libpng, libjpeg-turbo, double-conversion, md4c | `vcpkg\*.txt` |
| Lucide icons (ISC; the optional "Lucide" button icon pack) | `lucide-ISC.txt` |
| nlohmann/json, cpp-httplib, Vulkan loader | `vcpkg\*.txt` |

Google TranslateGemma and OpenAI Whisper model files are downloaded on request and are not part of the installer; their terms
(Gemma Terms of Use, MIT) are summarised in `CREDITS.md`.

**Still to confirm by the maintainer before a public release:** the licence terms of the MinGW runtime DLLs shipped with codec2
(`libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) - the GCC runtime is normally GPL with the GCC Runtime Library Exception and winpthreads is
permissive, but check the versions actually shipped and add their texts here.
