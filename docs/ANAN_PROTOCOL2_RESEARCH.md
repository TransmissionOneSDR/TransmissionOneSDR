# Supporting the Apache Labs ANAN range (Protocol 1 + Protocol 2) - research, started 2026-10-22

Status: research only. No code written. Nothing here is verified on hardware (the developer owns no ANAN).
TRX Duo: parked earlier on 2026-10-22, then the user said to include it again - see "TRX Duo included" at the end. Standing rule: the working Hermes Lite 2 path must not get any added risk, so everything below is planned as additive.

## What is already in the repo
- `include/hl2/protocol/radio_model.hpp`: `RadioBoardId` enum already lists Atlas 0, Hermes 1, HermesII 2, Angelia 3, Orion 4, OrionMkII 5, HermesLite 6, Saturn 10, SaturnMkII 11, HermesC10 20, plus `RadioCapabilities` descriptors (power-bridge numbers per model). Nothing consumes them yet (by design, Phase 1).
- Old TRX Duo files (`include/trx_duo`, `docs/trx_duo`) hold an unverified Protocol 2 discovery client and port notes; parked, not used or relied on here.

## Which ANAN uses which protocol (from forum posts and piHPSDR, not an official table - confirm per model)
| Radio | Board id | Notes |
|---|---|---|
| ANAN-10, -100 | Hermes (1) | 16-bit ADC, Protocol 1 (P2 firmware exists but old) |
| ANAN-10E, -100B | HermesII (2) | 14-bit ADC; Protocol 1, community P2 firmware |
| ANAN-100D | Angelia (3) | P1 and P2 |
| ANAN-200D | Orion (4) | P1 and P2 |
| ANAN-7000DLE / 8000DLE / Orion MkII, Anvelina Pro3 | OrionMkII (5) | P2 firmware (v1.2+) is the usual one; P1 also exists. Three different FPGAs across the 7000 family |
| ANAN-G2 | Saturn (10) | Protocol 2, gigabit only |
| ANAN-G2-1K | SaturnMkII (11) | Protocol 2 |
| ANAN-G2E | 20 | Protocol 2 |
piHPSDR labels 10/11 "Saturn/G2" and treats them identically. Its discovered.h numbers match our enum for Saturn/G2E; it lists Angelia/Orion one lower in its legacy P1 constants, so check the reply byte against a real radio before trusting either table.

## Protocol 2 essentials (cross-checked: piHPSDR new_discovery.c and the official spec)
- Discovery: UDP broadcast to port 1024, 60 bytes, bytes 0-3 zero, byte 4 = 0x02, rest zero. Reply <=128 bytes: byte 4 status (2 free, 3 in use), 5-10 MAC, 11 board type, 12 protocol version, 13 firmware version, 20 number of DDCs, 23 beta version.
- Gigabit Ethernet only; separate UDP ports for command, DDC I/Q (one port per DDC), mic, high-priority status, wideband.
- Frequencies are 32-bit phase words, not Hz; I/Q is 24-bit big-endian; up to ~1.5 Msps per stream and many DDCs.
- Official spec: TAPR/OpenHPSDR-Firmware, `Protocol 2/Documentation/`, newest is "openHPSDR Ethernet Protocol v4.4" (pdf + docx, ~91 pages). It is the authority for exact packet layouts (general, DDC-specific, DUC-specific, high-priority to/from PC, audio, TX I/Q, mic, wideband).
- UPDATE (same day, user allowed the download): the v4.4 .docx was read as XML. Spec history worth knowing: v4.0 added the SATURN board type, v4.1 the Saturn XLR/3.5 mm mic choice, v4.3 CAT-over-TCP port, CW ramp, FIFO overflow flags, v4.4 (March 2026) ADC max-magnitude reporting and a client control word in the high-priority packet.
- Packet tables are now implemented as pure encoders/decoders in `include/hl2/protocol2/p2_packets.hpp` with tests (`tests/protocol/p2_packets_tests.cpp`): discovery, general, DDC specific, DUC specific, high priority (to radio), high priority status, DDC I/Q, DUC I/Q, speaker audio, mic. Not used by the app yet and not run on a radio.
- Facts from Appendix A worth keeping: DSP clock 122.88 MHz on Hermes/Angelia/Orion (frequencies are phase words); ANAN-10/10E/100/100D have 1-2 ADCs (10, 10E, 100: one; 100D, 200D: two), up to 1536 ksps DDCs, DUC I/Q 192 ksps 24-bit, 240 pairs per packet; power: W = (adc/4095*c1)^2/c2 with c1 3.3 (Hermes/Angelia) or 5.0 (Orion), c2 0.09 (ANAN-10/10E), 0.095 (100/100D), 0.108 (Orion 200D). The spec has no Appendix A entry for Orion MkII or Saturn; their ADC counts, clock and power constants must come from another source (piHPSDR / Thetis), to be sourced before TX.

## What it would take (rough, in order)
1. **Read the full spec** and write exact byte tables (general / DDC / DUC / high-priority / TX I/Q / mic / audio / status).
2. **Protocol 2 session class** next to `RadioSession` (not inside it): discovery, start/stop, per-DDC frequency (phase word), sample rates, TX I/Q stream, mic stream, PTT/drive/attenuators, status packets (power, SWR, ADC overload, temperatures).
3. **Radio abstraction at the connect point**: pick HL2 / P1 ANAN / P2 ANAN from the discovery reply; wire `RadioCapabilities` into the TX power and SWR paths only for the new radios, leave the HL2 literals alone.
4. **Features that differ on ANAN**: Alex filter board and antenna relays (register layout differs from the HL2's), two ADCs and diversity, PureSignal feedback path (currently disabled in code anyway), 100 W PA calibration, VOX/CW keyer ownership, CAT/TCI unchanged.
5. **Settings/UI**: a "Radio model" choice (board id does not identify the exact model), band/filter tables, hide HL2-only options (low-power TX, I2C etc.) on ANAN.
6. **Testing**: no hardware, so unit tests against captured packets only. A tester with a real ANAN (G2 or 8000DLE) is the realistic route; a simulated P2 radio (small UDP server speaking the spec) would let us test discovery and streaming locally.

Rough size: Protocol 1 ANANs (10/100/100D/200D) are the smaller job because the HL2 already speaks P1 and the differences are mostly Alex/PA/ADC details. Protocol 2 is a new transport (several weeks of work in normal terms) and the larger share of the range (G2, G2-1K, 7000/8000).

## Risks / unknowns
- No hardware to verify on; wrong TX bits on a 100-200 W PA are a safety matter, so TX stays disabled for any new radio until a tester confirms on a dummy load.
- ANAN PA bridge/calibration numbers are already sourced per model in `radio_model.hpp` from a reference implementation; keep that provenance.
- Licensing: any code ported from Thetis/piHPSDR is GPL (compatible with this project's GPL-3.0-or-later) but must be credited in CREDITS.md and written from the spec, not copied; same approach as the earlier reference rewording.
- Thetis has its own ANAN setup pages (Alex, PA, PureSignal) that users expect; scope creep risk.

## Open questions for the user
- Which models do testers or you actually have access to (G2? 7000/8000DLE? an older P1 ANAN)?
- Receive-only first , or full transmit from the start?
- (answered) download of the v4.4 .docx was allowed and done.

## Thetis reference findings (user: Thetis is installed here, 2026-10-22)
Installed at `C:\Program Files\OpenHPSDR\Thetis` (binary + PDFs only, no source; I read the PDFs and the public Thetis source on GitHub, not the executable).
- Thetis models: HERMES, ANAN10/10E/100/100B/100D/200D, ORIONMKII, ANAN7000D, ANAN8000D, ANAN_G2, ANAN_G2_1K, ANVELINAPRO3, HERMESLITE, REDPITAYA, ANAN_G2E. Hardware board ids: 0 Atlas, 1 Hermes, 2 HermesII, 3 Angelia, 4 Orion, 5 OrionMkII (7000DLE/8000DLE/Anvelina Pro3/Red Pitaya), 6 HermesLite, 10 Saturn (G2), 11 SaturnMkII, 20 G2E. 7000 and 8000 share board 5; G2-1K has no separate board entry. Same as `RadioBoardId`.
- All P2 frequencies are sent as phase words using 122.88 MHz (not model specific in Thetis).
- The same ANAN family can be found on either protocol: the Thetis network PDF shows an Orion MkII reporting Protocol 1 (version 2.7) and a Saturn reporting Protocol 2 (v4.3, "fpga=26 p2app=44"). So the discovery reply (not the model) decides the protocol, and the model must be chosen separately because boards share ids.
- Discovery quirks from the Thetis network manual: Protocol 1 ANANs only answer a discovery broadcast to 255.255.255.255 (a directed one is ignored), so a manual "custom radio" entry is needed for remote ones; Protocol 2 radios answer directed discovery but not a subnet-directed broadcast (firmware bug). HL2 answers directed discovery. Protocol 2 sends to 5 ports (1024-1029) and receives from up to 17 radio ports (1024-1041) into one listen port, so a fixed listen port is useful for firewalls. Discovery speed presets and "any subnet" are options worth copying.
- Thetis checks the board against the selected model (warning only) and refuses Hermes-II firmware older than 10.3.
- Forum note: power/current sensors differ between 7000/Andromeda/G2 units (three current-sense chips), so PA readings cannot be trusted from the model alone. Not found: G2/Orion MkII power-calibration constants (the existing `radio_model.hpp` values were sourced earlier from the reference implementation).

## Built 2026-10-22 (evening): receive-only Protocol 2 session
`include/hl2/protocol2/p2_session.hpp` + `src/hl2/protocol2/p2_session.cpp` (library `hl2_protocol2`): sends General, DDC-specific, DUC-specific and a run High Priority packet, keeps alive every 100 ms, demultiplexes by the radio's source port (status 1025, DDC n 1035+n), counts sequence gaps, sends run=0 on stop. It never sets PTT, drive or sends TX I/Q. Tested against a simulated radio on loopback (`tests/protocol/p2_session_tests.cpp`). Not connected to the app UI; no radio-model selection yet.

## Later 2026-10-22: discovery, Orion MkII descriptors, integration assessment
- `hl2::protocol2::Discovery` (`p2_discovery.*`): probe from every adapter (or one), or directed to an address; dedupes by MAC; ignores Protocol 1 style replies. Simulated-radio test passes.
- Added `kAnan8000DCapabilities` and `kAnan7000DCapabilities` (+ `CapabilitiesForOrionMkII(bool)`) to `radio_model.hpp` from Thetis' power-calibration switches (8000DLE/Orion MkII: 0.08 ohm, 5.0 V, fwd offset 18, rev offset 16; 7000DLE/Anvelina Pro3 share the G2 numbers). `KnownModels()` and `CapabilitiesForBoardId` are unchanged so the HL2 app behaves exactly as before.
- Integration assessment (NOT started, needs a design decision): the app connects through `MainWindow::ConnectWorker` (about 1,400 lines, `main_window.cpp` 5051-6489), which is wired to `RadioSession` and many HL2-only features (I2C, registers, OC, N2ADR). The clean seam for receive is `ProcessReceivedSamples(vector<vector<IqSample>>)` (a P2 DDC callback can feed it). Proposed approach: an opt-in "Radio type" choice (Hermes Lite 2 default / ANAN Protocol 2 receive-only) in Settings > Radio Options; when ANAN is chosen, a separate small `ConnectP2Worker` runs discovery + `hl2::protocol2::Session`, sets up RX audio/WDSP the same way, and disables HL2-only controls and all TX. HL2 path untouched when the choice stays on HL2. Untestable beyond the simulated radio until a tester has a real ANAN.
- Still open: Protocol 1 ANAN differences (Alex/PA/ADC byte layouts vs the HL2 register frames) - needs the Thetis P1 source (network.c) read in the same way as the P2 spec.

## TRX Duo included (user, 2026-10-22, later)
The TRX Duo speaks the same Protocol 2, so `hl2::protocol2` (packets, `Discovery`, receive-only `Session`) is meant to serve it as well as the ANANs; the older `trx_duo::protocol::TrxDuoP2Discovery` is now redundant with `hl2::protocol2::Discovery` (keep until the new one is proven on hardware, then drop). Differences to handle (from `docs/trx_duo/protocol_notes.md`, none verified on hardware):
- DSP clock: the `_125M` firmware builds run the phase word off a 125 MHz clock, not 122.88 MHz. `SessionConfig::dspClockHz` exists for this; the right value must come from the board/firmware (discovery gives board type Angelia (3) for it, so board type alone cannot tell the clock apart; needs a user choice or a probe).
- Receiver variants: standard / narrow (16 DDC, 48 ksps only) / wide (6 DDC, up to 768 ksps) / extrawide (4 DDC, up to 1536 ksps). The session's `ddcCount` and `sampleRateKsps` must be limited to what the discovery reply's DDC count (byte 20) and the variant allow.
- Diversity: sync byte at DDC-specific offset 1363 (DDC1 synced to DDC0), already in `DdcConfig::syncMask`; open collector byte 1401 is in `HighPriorityPacket::openCollector` (and `Session::SetOpenCollector`).
- RX-only firmware: this session is receive-only, which matches the confirmed first target in the TRX Duo plan. The user owns a TRX Duo, so it is the first real hardware this code can be tried on once it is wired into the app (power it on, check the web dashboard for which firmware app is running).

## Built 2026-10-22 (late): opt-in Protocol 2 receive-only connection in the app
- `app/hl2_gui/radio_link.{hpp,cpp}`: `RadioLink` is now what `MainWindow::_session` points to. HL2 mode forwards every call unchanged to `RadioSession`; Protocol 2 mode drives `hl2::protocol2::Session`. `ConnectProtocol2()` does the discovery and prepares the link (board type -> ADC count, DDC count from the reply, 192 ksps, clock from the setting).
- Settings > Radio Options > "Radio type": Hermes Lite 2 (default) or "ANAN / TRX Duo (Protocol 2, receive only)", plus the sample clock (122.88 MHz ANAN / 125 MHz TRX Duo 125M). Keys `radio/type`, `radio/p2DspClockHz`; apply on the next Connect. Not part of the installer defaults.
- In Protocol 2 mode: tuning (RX1/RX2) goes to the DDC frequencies, receive I/Q goes through the normal `ProcessReceivedSamples` path, ADC overload comes from the status packet, open-collector bits are passed on; PTT, TUNE and 2-TONE are refused in `OnPttToggled/OnTuneToggled/OnTwoToneToggled`, and `RadioLink` plus the P2 session send no PTT, drive or TX I/Q at all (two independent layers). Status shows "Connected (Protocol 2, receive only)". HL2-only features (I2C, PA, CW keyer, TX latency...) do nothing.
- Not done / known gaps: the wire rate is fixed at 192 ksps (a TRX Duo narrow/48 ksps-only firmware will not work until the rate is selectable); RX gain / step attenuator and the power meters are not wired for Protocol 2; diversity and wideband not used; HL2-only widgets stay visible. Untested on a radio (only the simulated radio in unit tests); the app-level path (settings, connect, tuning, aligner) has only been compiled and the full suite (990 tests) run, not exercised live.
- First real test: TRX Duo. Power it on, set Radio type to ANAN / TRX Duo, choose the 125 MHz clock if the firmware is the 125M build, press Connect; check the spectrum and that tuning lands on the right frequency (a wrong clock shows as an offset that scales with frequency).

## Gap fixes (2026-10-22, after the opt-in connection)
- Receive rate: Settings > Radio Options > Radio type has a third box, 192 / 96 / 48 ksps (`radio/p2RateKsps`). Below 192 the radio is asked for that rate and `RadioLink` interpolates up to the app's 192 kHz with `InterpolatingResampler` (polyphase windowed sinc, unity gain, tested). Spectrum is only as wide as the radio's own rate. Meant for narrow TRX Duo firmware (48 ksps only).
- RX gain / attenuator: the app's gain value is turned into the radio's 0-31 dB step attenuator on ADC0 (`kRxGainBaseline - gain`), so Step Attenuate and Auto Attenuate now act on a Protocol 2 radio (the RX-guard-on-TX setting maps to 31 dB but never triggers since TX is refused).
- Power meters: forward and reverse power from the status packet feed the same callbacks as the HL2 raw readings. Only meaningful while transmitting, which never happens in this mode; for Orion MkII/7000/8000 the capability lookup by board id still falls back to the HL2 numbers (see `CapabilitiesForOrionMkII`), to be tied to a model choice before TX is ever allowed.
- Hermes Lite 2 only controls (PTT, TUNE, 2-TONE, TX power, TX latency/hang, RF delay, PA, N2ADR, I2C...) are greyed out while a Protocol 2 radio is connected; they re-enable on the next Hermes Lite 2 connect. Not hidden.
- Still not done: wideband data, diversity (DDC sync), selectable DDC count beyond RX1/RX2, TX. 991 tests pass; nothing exercised on a radio.

## Protocol 1 ANANs, receive only (2026-10-23)
Built from memory of the standard HPSDR Protocol 1 control bytes and Thetis/piHPSDR behaviour, NOT checked against a radio: `CommandControlFrame::AdaptForStandardProtocol1` lets only the receiver frequencies (registers 0x02-0x08) and a masked register 0x00 (sample rate, open collector, receiver count) through `RadioSession::SetRegister`; the HL2-only bits (band volts, power-supply sync, Rx antenna, duplex) are cleared so ADC dither/random/Alex relay bits are never set; the step attenuator is register 0x0A (C4 bits 4:0 dB, bit 5 enable). TX, PA, drive, CW, I2C and the transmit stream are blocked in three places (frame filter, `RadioLink`, `RadioSession::StartTx/SendTxChunk`). Selected by Radio type "ANAN (Protocol 1, receive only)" or automatically for discovery board ids 1-5. Not done: Alex HPF/LPF and antenna selection, ADC2 attenuator, diversity, any transmit. A tester with a real Protocol 1 ANAN is needed.

## 2026-12-01: Protocol 2 receive filters and antenna, a start-up bug, first run of the app path

Still receive only. No ANAN hardware: everything below was checked against a stand-in radio on this PC.

- **Gap fixed:** the session never enabled the Alex filter boards (General byte 59 = 0) and sent both Alex words as zero. New `include/hl2/protocol2/p2_alex.hpp` chooses
  the receive filters by board type and frequency, plus ANT 1/2/3 (Settings > Radio Options > Radio type, key `radio/p2RxAntenna`). It cannot set the transmit or
  PureSignal relay (tested for every board type). Source of the bit values and band edges: piHPSDR `src/alex.h` and `src/new_protocol.c`, read through a web-reading
  helper that quoted them; written fresh, not copied. EXT1/EXT2/XVTR inputs, Alex attenuators and the second converter's use are not done.
- One band-pass serves both receivers on the later boards: when RX1 and RX2 need different filters it is bypassed (piHPSDR instead follows the active receiver).
- **Bug fixed:** `Session::Start()` cleared frequencies, attenuator and open-collector bits set before it. The app tunes before it starts, so the radio sat on 0 Hz until
  the next retune.
- **App path run for the first time** (stand-in ANAN-G2, dev build): discovery, connect, 192 ksps stream, 14.150 MHz, Alex words, S-meter over TCI rose from about
  -120 dBm to -48.5 dBm with a test tone; the other sideband stayed at noise level. No PTT, drive, PA enable, relay bit or TX I/Q was sent. The window itself was not seen
  (computer use is blocked for this app). The app handles ANAN samples in the same I/Q order as Hermes Lite 2 samples; which sideband is which needs a real radio.
- Developer switch added: environment variable `HL2_RADIO_ONLY_AUTOCONNECT` makes start-up connect the radio only (no antenna switch, amplifier or MIDI).

### What full support still needs (from public Thetis / piHPSDR source, same day)
- **Transmit (not started, on purpose):** TX antenna and low-pass selection, T/R relay (Alex bit 27), PA enable (General byte 58), per-model PA gain tables and drive
  scaling, receive attenuators held during TX, SWR protection (no trip logic seen in the Thetis files read), TX I/Q on port 1029 at 192 ksps 24-bit (the HL2 path is 16-bit
  P1), forward/reverse power constants for Orion MkII / Saturn (not found in the files read). Needs an owner with a dummy load before it is enabled.
- **PureSignal:** feedback uses DDC0/DDC1 synchronised at 192 ksps on the TX frequency; per-model peak values differ.
- **Protocol 1 ANANs:** their Alex filters are in the register that also carries drive level and PA enable (C0 0x12); the PA-bit polarity was unclear in what was read.
  Left alone until the exact source is read.
- **Models:** Apache's site currently offers G2 Ultra, G2, G2-1K, G2E and G2E-20 (G2E-20 is not in T1's list). Newer 7000DLE MkII boards need different firmware.

## 2026-12-03: Protocol 2 transmit (TESTING) and the Brick 2 SDR profile

Asked for by the user. Never run on a real radio; checked only against stand-in sockets in the tests.

- Off until Settings > Radio Options > Protocol 2 transmit > "Allow transmit (TESTING - dummy load first)" is ticked. Drive limit
  (default 10 % of the radio's 0-255 drive byte) caps every key-down. Applies at the next Connect.
- Key refused unless: 122.88 MHz clock, a known ANAN filter board or the Brick 2 profile, status packets within the last second,
  1.5-54 MHz. Unkeys by itself if status stops for a second (the window's button stays pressed until released).
- Key order: General (PA bit), 30 ms, DUC specific (receive attenuators 31 dB), TX I/Q prime, High Priority. Unkey: High Priority x3,
  DUC specific, General (PA off).
- Brick 2 profile (Radio type 3): one ADC, no Alex (General byte 59 = 0, receive Alex words 0); keyed: byte 1402 = 0x04, 1428-1430 =
  08 04 01, 1432-1433 = 08 04, DDC0 on the transmit frequency. Values read from Lyra-SDR-cpp.
- Not done: PA gain tables, calibrated power / SWR (readings use the earlier board constants, so do not rely on the SWR trip),
  PureSignal, CW keyer, radio microphone / PTT / key inputs, Protocol 1 ANAN transmit (receive only still), Brick 2 receive level
  calibration.
- Sideband and I/Q order on transmit need a real radio and a second receiver to confirm.
