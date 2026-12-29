# Credits

Transmission One SDR is written by **68CT080** and released under the GNU General Public License, version 3 or (at
your option) any later version - see [LICENSE](LICENSE). It stands on a lot of other people's work, credited here.

## Project author

- **68CT080** - author and maintainer.

## Projects this program is built on or learns from

### WDSP - the DSP engine
- **Dr. Warren Pratt, NR0V** and the **TAPR OpenHPSDR** project - https://github.com/TAPR/OpenHPSDR-wdsp
- Version **2.11**, vendored in `third_party/wdsp/` and compiled into this program (filters, AGC, noise reduction
  including the NNR neural noise reduction, notch filters, PureSignal, and more). Licensed under the GNU GPL; the
  original copyright notices in every source file are kept. The few local changes made to it are listed in
  `third_party/README.md`.

### Thetis (openHPSDR Thetis) - the reference implementation
- **Richie Samphire (ramdor)** and the Thetis contributors, and the FlexRadio PowerSDR lineage it grew from -
  https://github.com/ramdor/Thetis
- Thetis was studied as the reference for how an HPSDR / Hermes Lite 2 transceiver should behave. Many default
  values, meter ranges, control conventions and some hardware logic (for example external-control and power-bridge
  handling) follow Thetis. Where logic was ported rather than merely matched, the comment in that source file says
  so. Thetis is distributed under the GNU General Public License; see its repository for the exact terms.
- The CW transmit set-up (register addresses and field layout of the CW enable, hang time, sidetone and keyer registers, and the
  key flag carried in the transmit samples) was cross-checked against Thetis' protocol 1 source (ChannelMaster networkproto1.c);
  the Morse timing and the code are this program's own.

### Protocol 2 transmit and the Brick 2 profile (2026-12-03, testing)
- Facts only (byte values, key-up order) were read from **Lyra-SDR-cpp** by **Rick Langford, N8SDR** (https://github.com/N8SDR1/Lyra-SDR-cpp, GNU GPL v3 or later) for `include/hl2/protocol2/p2_tx.hpp` and the transmit part of `src/hl2/protocol2/p2_session.cpp`; the code is this program's own. Brick SDR is made by EU1SW and Lin00bs.

### Lyra-SDR-cpp - a second reference for Hermes Lite 2
- **Rick Langford, N8SDR** - https://github.com/N8SDR1/Lyra-SDR-cpp (GNU GPL v3 or later)
- Used as a reference for the default TX SSB audio-chain settings (leveler and ALC limits, AGC threshold) and for a
  few design ideas (spectrum display frame handling, the AGC ceiling approach, the TX audio pump). A line-by-line
  comparison found no copied source code; the credit is for the settings and ideas that informed this program.

### piHPSDR - Apache Labs ANAN receive filters
- **Christoph, DL1YCF**, and the piHPSDR contributors - https://github.com/dl1ycf/pihpsdr (GNU GPL v3)
- The bit values and band edges used to choose an ANAN's receive filters and antenna (`include/hl2/protocol2/p2_alex.hpp`) were
  taken from piHPSDR's `src/alex.h` and `src/new_protocol.c`; the code is this program's own.

### WSJT-X and JTTY - the keyboard-to-keyboard digital mode
- **The WSJT Development Group** (Joe Taylor, K1JT, Steve Franke, K9AN, Bill Somerville, G4WJS, and contributors) - https://wsjt.sourceforge.io
  and https://github.com/WSJTX/wsjtx (GNU GPL v3). JTTY was added in WSJT-X 3.2.0-rc1.
- The JTTY code in `include/hl2/jtty/` and `src/hl2/jtty/` is this program's own C++, but the protocol it implements was taken from
  reading WSJT-X's `lib/jtty` (release candidate 3.2.0-rc1, commit 567ad29ce): the 13-symbol sync pattern, the 34-bit frame, the CRC-12,
  the tail-biting rate-1/2 constraint-length-10 convolutional code (octal generators 1167 and 1545) and its Gray-coded tone mapping, the
  4-GFSK waveform parameters, and the source-word grammar and its alphabet and phrase table. These are required protocol constants: a
  receiver or transmitter that differs cannot talk to WSJT-X. The decoder and the message assembler are our own, simpler designs. The 86 registered ARRL/RAC section names behind the Field Day exchange are the table in WSJT-X's `lib/77bit/packjt77_grammar.f90`.
- Hiding the `<<<<<` filler that WSJT-X sends while the operator is still typing follows the rule in `lib/jtty/jtty_filler.f90`
  (3.3.0-beta11); the code is this program's own.


### wsprd - the WSPR decoder
- **Joe Taylor, K1JT, Steven Franke, K9AN**, and the WSJT Development Group (GNU GPL v3); the Fano sequential decoder is **Phil Karn, KA9Q**'s
  (his 1994 fano.c, as used by wsprd). The whole-slot WSPR decoder in `src/hl2/wspr/` (`wspr_decoder`, `wspr_fano`, `wspr_hash`) is this
  program's own C++, but it follows the method and the constants of wsprd (lib/wsprd of WSJT-X, commit 567ad29ce): the candidate search,
  drift and sync refinement, non-coherent block soft-symbol detection, Fano decoding with its soft-decision metric table (taken from wsprd,
  calculated by the WSJT Development Group), signal subtraction, and the type 2 / type 3 message formats with the call-sign hash
  (Bob Jenkins's public-domain lookup3, initial value 146). The 15-minute WSPR-15 mode follows wsprd's own handling of it (the signal slowed
  8 times, a second filter-and-decimate stage, centre 1612.5 Hz). The deep decode in `wspr_osd` is this program's own C++ of the
  ordered-statistics decoder in WSJT-X's `osdwspr.f90` (Steven Franke, K9AN, after the method of Fossorier and Lin): the generator
  matrix, the reliability-ordered Gaussian elimination, the test-pattern search and its depth settings, and WSJT-X's rule of accepting
  such a result only for a call (and locator) already heard.

### Hermes Lite 2 and the OpenHPSDR protocol
- The **Hermes-Lite** project (Steve Haynal, N2ADR, and contributors) for the radio, its gateware and documentation,
  and **TAPR / OpenHPSDR** for the protocol it speaks.

### whisper.cpp and Whisper - live captions
- **Georgi Gerganov** and the ggml / whisper.cpp contributors - https://github.com/ggml-org/whisper.cpp (MIT licence), used as the
  speech recogniser for View > Live Translation; and **OpenAI**, whose Whisper model (MIT licence) it runs. The model files are
  not shipped with the program: they are downloaded on request from the whisper.cpp model collection on Hugging Face.

### sherpa-onnx, ONNX Runtime and Kokoro - the spoken translation
- **k2-fsa (Next-gen Kaldi)** - https://github.com/k2-fsa/sherpa-onnx (Apache-2.0) and **Microsoft** ONNX Runtime (MIT), prebuilt in
  `third_party/sherpa-onnx-prebuilt/`, run the voice for View > Live Translation. The voice itself is **Kokoro-82M** by **hexgrad**
  (Apache-2.0), packaged for sherpa-onnx. The voice model is not shipped with the program: it is downloaded on request.

### llama.cpp and TranslateGemma - transmit translation
- **Georgi Gerganov** and the ggml / llama.cpp contributors - https://github.com/ggml-org/llama.cpp (MIT licence) run the translation model. The model is
  **TranslateGemma** by **Google** (released under the Gemma Terms of Use, which apply to it and to anything made with it), used in GGUF
  form. It is not shipped with the program: it is downloaded on request from a public Hugging Face repository.

### FFTW
- **Matteo Frigo and Steven G. Johnson** - https://www.fftw.org - version 3.3.5 prebuilt Windows binaries in
  `third_party/fftw/` (GNU GPL). WDSP's FFT engine.

### DAB / DAB+ radio
- **J. van Katwijk** - dab-cmdline, https://github.com/JvanKatwijk/dab-cmdline (commit d29e5cc, GNU GPL 2 or later), in
  `third_party/dab-cmdline/` unchanged.
- **FAAD2** (Nero AG and contributors, https://github.com/knik0/faad2, GNU GPL 2 or later) - the AAC decoder for DAB+, built with vcpkg.
- **rtl_433** (Benjamin Larsson, Christian Zuckschwerdt and contributors, https://github.com/merbanan/rtl_433, commit 1f8aa7c, GPL 2
  or later) - the wireless sensor detectors and decoders, in `third_party/rtl_433/`. Its GPL-2.0-only web server is not built. One line changed in
  `pulse_slicer.c` (2026-12-22): a faulty decoder no longer ends the program.
- **dumpvdl2** (Tomasz Lemiech, https://github.com/szpajder/dumpvdl2, commit 686e87f, GPL 3 or later) - the VDL Mode 2
  demodulator and frame decoding, ported into `src/hl2/vdl2/decoder.cpp`; the originals used are kept in `third_party/dumpvdl2/`.
  Its `libfec` (Phil Karn, KA9Q, LGPL) does the error correction; one change in `decode_rs.h` so it builds with MSVC.
- **DSD** (https://github.com/szechyjs/dsd, commit 59423fa, ISC) - DMR and D-STAR frame decoding, in `third_party/dsd/`. Its GPL-2.0-only
  D-STAR header decoder is not built.
- **mbelib** (https://github.com/szechyjs/mbelib, commit 9a04ed5, ISC) - the digital voice codec, in `third_party/mbelib/`. Its authors
  warn that programs built from it may be covered by patents. A build configured with `HL2_DMR_VOICE=OFF`
  compiles neither the DMR decoder files nor DSD's DMR files, and decodes D-STAR only.

### USB receivers
- The RTL-SDR support loads **librtlsdr** (RTL-SDR Blog build, https://github.com/rtlsdrblog/rtl-sdr-blog, GNU GPL) and the optional
  SDRplay support is a separate program, `t1-sdrplay-helper` (`sdrplay_helper/`, MIT), which loads **SDRplay's API**
  (https://www.sdrplay.com, their own licence). Neither librtlsdr nor SDRplay's API is shipped with this program.

### codec2 and RADE (FreeDV)
- **David Rowe, VK5DGR**, and the FreeDV / codec2 contributors - https://github.com/drowe67/codec2
- codec2 1.3.0 (GNU LGPL 2.1) is vendored in `third_party/codec2/` and used as a MinGW-built DLL.
- RADE (Radio Autoencoder) V1 and V2 are built from the official C implementation, https://github.com/freedv/rade_c
  (commit 79e3374, BSD 2-Clause; David Rowe, VK5DGR, and Jean-Marc Valin), vendored in `third_party/radae_c/`. It uses the
  Opus library (https://github.com/xiph/opus) for its neural network and speech code.

### DeepFilterNet - voice noise reduction (the DFN setting)
- **Hendrik Schroeter** and the DeepFilterNet contributors - https://github.com/Rikorose/DeepFilterNet (MIT or Apache-2.0, at your choice). The official
  `deep_filter_ladspa.dll` of release v0.5.6 (on Linux, the same release's `libdeep_filter_ladspa.so`) is in `third_party/deepfilter/` unchanged, with the model built in, and is loaded when DFN is switched on.

## Maps, pictures and data

### Pictures and outlines built into the program
- **NASA Visible Earth, "Blue Marble Next Generation"** (public domain) - the terrain picture behind the coverage map and the globe.
- **Natural Earth** (public domain) - the coastline outlines (`include/hl2/logbook/world_outline.hpp`).
- The globe's night-lights and relief pictures (`world_night_lights.png`, `world_terrain_bump.png`) come from the example images of the **three-globe**
  project by **Vasco Asturiano** (https://github.com/vasturiano/three-globe, MIT licence). Those pictures are believed to come from NASA imagery; that has
  not been checked.

### The live map
- **Leaflet** 1.9.4 and **leaflet.heat** 0.2.0 (BSD 2-Clause; **Volodymyr Agafonkin**) draw the map; the page loads them from cdnjs when the map opens.
- Map pictures come from the service chosen in the map's style box, each credited in the corner of the map: **OpenStreetMap** contributors
  (ODbL, https://www.openstreetmap.org/copyright), **Esri** World Imagery, **OpenTopoMap** (CC-BY-SA; data from OpenStreetMap and SRTM), and **NASA GIBS**
  VIIRS night-lights. The weather radar window shows the **Windy.com** embedded map.

### Online services the program asks (only when the matching feature is used)
- **Open-Meteo** (https://open-meteo.com, CC BY 4.0) - the weather forecast; **NOAA Space Weather Prediction Center** (public domain) - K index and solar flux;
  **Paul Herrman, N0NBH** (hamqsl.com) - the solar and band-condition figures; **prop.kc2g.com** - the ionosonde list behind the propagation map;
  **Eike Bierwirth** (eibispace.de, the EiBi schedule) - the shortwave station list; **WA7BNM Contest Calendar** (contestcalendar.com) - contest dates;
  **PSK Reporter** (pskreporter.info), **WSPRnet** (wsprnet.org) and **FreeDV Reporter** - where signals are heard.
- Look-ups and log sync that need your own account: **QRZ.com**, **HamQTH**, **Club Log**, **eQSL** and **ClusterDX**. The program only passes on what you set up.

## Place names

- **GeoNames** - https://www.geonames.org - the towns and countries behind the FreeDV Reporter's Location column
  (`cities15000`, licensed CC BY 4.0: https://creativecommons.org/licenses/by/4.0/; reduced to name, position, country and population).

## Libraries used

| Library | Used for | License (as published by the project) |
|---|---|---|
| Qt 6 (base, WebSockets, SerialPort, WebChannel, ShaderTools, WebEngine) | GUI, networking, rendering, embedded maps | LGPL v3 / GPL v3 |
| libjpeg-turbo, libpng, FreeType, HarfBuzz, ICU (via Qt) | picture formats (JPEG, PNG), text drawing | BSD-style / IJG / zlib / FreeType / Unicode licences, texts in `licenses/vcpkg/` |
| Windows Media Foundation (part of Windows, not shipped) | live video wallpapers and the camera panel | Microsoft Windows licence |
| PortAudio (with ASIO support) | audio devices | MIT-style |
| asio (standalone) | network I/O | Boost Software License 1.0 |
| SQLite | logbook storage | public domain |
| RtMidi | MIDI controllers | MIT-style |
| OpenSSL | TLS | Apache 2.0 |
| Catch2 | unit tests only, not shipped | Boost Software License 1.0 |

Each library's own license text applies to that library. If you redistribute a build of this program, include the
license texts of the components you ship alongside it.

## Trademarks

ASIO is a trademark of Steinberg Media Technologies GmbH. All other product and project names belong to their
respective owners and are used here only to describe compatibility or to give credit.


### WSJT-X - the JT9 and JT65 modes
- **The WSJT Development Group** (Joe Taylor, K1JT, Steve Franke, K9AN, Bill Somerville, G4WJS, and contributors) - https://wsjt.sourceforge.io
  and https://github.com/WSJTX/wsjtx (GNU GPL v3); the Reed-Solomon codec is **Phil Karn, KA9Q**'s (his GPL `init_rs`, `encode_rs` and `decode_rs`, as driven by WSJT-X's `wrapkarn.c`).
- The JT9 and JT65 code in `include/hl2/jt/` and `src/hl2/jt/` is this program's own C++, written from reading WSJT-X's `lib` sources (2026-11-01): the 72-bit
  message packing of `packjt.f90` (callsign, locator and free-text formats), JT65's (63,12) Reed-Solomon code over GF(64) and its sync vector, interleaving and Gray
  coding, JT9's sync positions, K=32 rate-1/2 convolutional code (the Layland-Lushbaugh polynomials), bit-reversal interleaving, Gray coding and the sequential
  (Fano) decoder with its soft-symbol metric table (`jt9fano.f90`), and the way JT9's soft symbols are scaled (`symspec2.f90`). These are required protocol constants: a
  receiver or transmitter that differs cannot talk to WSJT-X. The signal search, timing and frequency refinement and the erasure strategy for JT65 are this
  program's own simpler designs.


### Text modes, SSTV (2026-11-03)
- The RTTY, PSK31 / PSK63 / PSK125 / PSK250 / PSK500, QPSK31 and SSTV code (`include/hl2/textmodes/`, `src/hl2/textmodes/`) is this program's own C++, written from the published mode definitions, not copied from any program.
- **fldigi** (**W1HKJ** and contributors, https://github.com/w1hkj/fldigi, GNU GPL v3): only the QPSK31 protocol constants were read from `psk.cxx` - the K=5 convolutional code with polynomials 0x17 and 0x19, and the table that turns each coded pair into a phase shift of 180, 90, 0 or 270 degrees. A QPSK31 signal that differs cannot be read by other programs. The encoder, the Viterbi decoder, the timing and carrier recovery and everything else are our own designs. The PSK31 varicode is the published standard one (**Peter Martinez, G3PLX**, "PSK31: A new radio-teletype mode").
- **slowrx** (**Oona Raisanen, OH2EIQ**, https://github.com/windytan/slowrx): only the published SSTV mode timings and VIS codes (Robot 72 and the PD modes) were checked against its `modespec.c`. The frequency demodulator, VIS detection, line synchronisation and picture assembly are our own. The Martin, Scottie and Robot timings come from the published mode descriptions.


### Lucide - the optional imported button icon pack (2026-11-22)
- **Lucide Icons and Contributors**, https://github.com/lucide-icons/lucide (ISC licence, text in `licenses/lucide-ISC.txt`). Five of its icons (plug, unplug, mic, radio-tower, audio-waveform) are built into `app/hl2_gui/button_icons.cpp` for the "Lucide" choice of Settings > GUI > Button icon pack. None of them is among the icons Lucide derived from Feather.

## libusb (Linux)

Used by the RX-888 helper on Linux; installed from the system, not included. LGPL-2.1-or-later. <https://libusb.info>
