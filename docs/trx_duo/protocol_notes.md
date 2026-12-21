# TRX Duo protocol notes

Real technical findings from reading actual firmware/client source code
(not vendor marketing docs), gathered 2026-09-08. Nothing here has been
live-verified against the real hardware yet — same rigor bar as this
project's own HL2 register map work applies before trusting any of this
as fact once the device is powered on (packet capture / this app's own
discovery code against the real unit).

## Standing rule — read this first

**A full working HL2 must always stay this app's #1 priority.** Whatever
gets built here must be additive — a new, mostly-separate protocol/session
path — never a refactor of the existing HL2 `RadioSession`/
`hl2/protocol/*`/TX-safety code that could add any risk to the working
HL2 integration. If a design choice would make TRX Duo support cleaner at
the cost of ANY added risk to the HL2 path, default to protecting the HL2
path and find a different design.

## Hardware

- Xilinx Zynq 7010 SoC (newer units: Zynq 7020 @ 122.88 MHz — confirm
  which variant this user's unit is once powered on), dual ARM Cortex-A9,
  embedded Linux from microSD, headless.
- 10 kHz – 60 MHz (61.44 MHz per protocol docs), dual-channel (2× RX SMA,
  2× TX), 2×16-bit ADC / 2×14-bit DAC @ 125 MS/s.
- Gigabit Ethernet is the primary control path (USB-C is power only).
- GPIO breakout across 5 port groups: Port A (8× differential digital I/O
  pairs, DIO0 = external trigger), Port B (SPI+UART+I2C+4 analog in/4
  analog out, 3.3V logic), Port C (ADC config jumpers), Port D (JTAG),
  Port E/IN1/IN2 (more FPGA differential pairs + RX1/RX2 LPF bypass).
  Vendor connector guide only has port-group-level info, not full
  pinouts.
- Vendor docs: https://elekitsorparts.com/trx-duo-sdr-on-board-connectors-and-ports-guide/
  and https://doc.yupitek.com/sdrlab/hardware/trx-duo/

## Firmware: it's real OpenHPSDR, not a custom REST API

The TRX Duo's firmware is based on the open-source
`pavel-demin/red-pitaya-notes` project (Franco Venturi's fork,
`fventuri/red-pitaya-notes`, adds TRX-Duo-specific board support). This
firmware can run in (at least) two different modes/applications, which
speak genuinely different wire protocols:

1. **Protocol 1** (`sdr_transceiver_hpsdr` project — real Metis/Hermes
   emulation, the SAME protocol family the HL2 already speaks in this
   app).
2. **Protocol 2** (`sdr_receiver_hpsdr2*` / `sdr_transceiver_hpsdr2*`
   projects — newer, multi-DDC, TCP-free multi-port UDP protocol).

**Important**: the real Protocol-2/TRX-Duo-specific source is NOT on
`pavel-demin/red-pitaya-notes`'s or `fventuri/red-pitaya-notes`'s default
`master` branch — a plain `git clone` will resolve to a stale commit that
predates this work entirely. The real code lives on a separate branch/tag:

```
git clone --depth 1 https://github.com/fventuri/red-pitaya-notes.git
cd red-pitaya-notes
git fetch --depth 1 origin tag v0.7.0
git checkout v0.7.0
```

(`git ls-remote --tags`/`--heads` is what surfaced this — `git ls-remote
HEAD` alone still points at the stale default branch.) Real branches to
know about: `TRX-duo-125M-122M88` (current, both board variants), plus
several dated `TRX-duo-*` branches (history). Local copies of the
relevant files are kept in `reference_source/` so this doesn't need
re-fetching.

## Protocol 1 (Metis/Hermes emulation) — `protocol1_sdr-transceiver-hpsdr.c`

- Same `0xEFFE` magic bytes, UDP port **1024** control channel, same
  `0xEF 0xFE 0x02 [code]` command-frame shape this app's own
  `hl2/protocol/metis_discovery.hpp` etc. already implement for the HL2.
- Discovery reply: `0xEF 0xFE 02 [MAC:6] [model=32] [version=1]` — **model
  byte 32 (0x20)** is how this board identifies itself, vs. the HL2's own
  model byte. That's the real differentiator to branch on.
- 1–8 receivers (`(frame[4]>>3)&7)+1` in the standard opcode 0/1 frame),
  sample rates 48/96/192/384 kHz, single TX.
- Real HW-specific extensions: I2C peripherals (PCA9555 GPIO expanders at
  fixed addresses 0x20–0x23 for ALEX/level/misc/preamp boards — **not
  relevant, user explicitly won't be using an ALEX board**), DS1803,
  MCP4725, WM8731 codec, a dedicated CW keyer thread, ICOM IC-735 UART
  band-switching.
- The network protocol's own GPIO byte (`*gpio_out`, mapped to `cfg+3`)
  is a SINGLE byte already fully committed to PTT/attenuator/preamp
  control bits (`(frame[2]&0x1e)<<3 | att<<2 | preamp<<1 | ptt`) — NOT
  general-purpose access to the Port A/B/etc. header pins.
- Compile-time `#ifndef THETIS`/`#else` branch for RX2 frequency handling
  — a Thetis-compatible build variant exists upstream.

### Register 0x09 / ALEX — background only, not the integration target

This app's own `docs/architecture.md` (item 24/25) already documents,
from real Thetis source, that register 0x09 carries ALEX filter-board
control on real hardware (C3 = HPF-select bits + PA-enable at bit 7, C4 =
LPF-select bits, C2 bit 6 = "Alex manual mode"). This is the SAME
register this app's own `SetAntennaAndPaState` already writes for the
HL2's own PA-enable/TX-drive-level, with a DIFFERENT bit layout —
already flagged there as TX-safety-adjacent ("a wrong bit here risks
corrupting PA enable/drive level… no further changes without a real
packet capture"). Not the current target since the user won't use an
ALEX board, but if TRX Duo work ever touches register 0x09 for any
reason, that same caution applies, doubled — it's a different physical
radio with its own TX safety implications.

## Protocol 2 — `protocol2_sdr-receiver-hpsdr2_125M.c`

**This is the confirmed integration target for the RX-only-first plan** —
the `sdr_receiver_hpsdr2_125M` project is a genuinely RX-only server
(also available as `_narrow_125M` [16-DDC, 48 ksps only],
`_wide_125M` [6-DDC, up to 768 ksps], `_extrawide_125M` [4-DDC, up to
1536 ksps] for different DDC-count/bandwidth tradeoffs).

### Ports

| Port | Direction | Purpose |
|---|---|---|
| 1024 | in/out | Command channel: discovery request in, reply out (same port) |
| 1025 | in/out | DDC-specific command in; high-priority status out |
| 1026 | — | Mic |
| 1027 | in/out | High-priority command in (run bit + phase words); ALSO the wideband ADC-panorama egress source port |
| 1035+n | out | DDC n I/Q data out — client demultiplexes by UDP **source** port |

### Discovery request (60 bytes, TO port 1024) — CONFIRMED from piHPSDR's real client, added 2026-09-08

**Does NOT use the `0xEFFE` magic bytes at all** — that's Protocol 1's own
signature specifically, and this P2-only server's own receive loop
explicitly EXCLUDES any packet starting with `0xEF 0xFE` (real comment:
"SparkSDR/piHPSDR also broadcast a Protocol-1 (Metis) discovery... Skip
any P1 packet on this P2-only receiver" — so a P1-style probe is silently
ignored here, not answered). The real, exact request `piHPSDR`
(`new_discovery.c`) broadcasts:

```c
unsigned char buffer[60];
buffer[0]=0x00; buffer[1]=0x00; buffer[2]=0x00; buffer[3]=0x00; // sequence, zero
buffer[4]=0x02;                                                 // discovery
for (i = 5; i < 60; i++) buffer[i] = 0x00;                       // padding
sendto(discovery_socket, buffer, 60, 0, &to_addr /* broadcast, port 1024 */, ...);
```

Server-side confirmation (`sdr-receiver-hpsdr2.c`, real receive loop):
`if(n >= 5 && !(buffer[0]==0xEF && buffer[1]==0xFE)) { if(buffer[4]==0x02) send_discovery_reply(...); else if(buffer[4]==0x00) /* general/C&C packet */ ... }`
— byte 4 is the real packet-type discriminator on this port (0x02 =
discovery, 0x00 = general/C&C session-establishment packet), bytes 0-3
are a sequence number (zero is accepted for discovery).

### Discovery reply (60 bytes, from port 1024)

| Byte(s) | Meaning |
|---|---|
| 0-3 | sequence = 0 |
| 4 | status: 2 = available, 3 = in use |
| 5-10 | board MAC |
| 11 | **board type — this firmware reports itself as Angelia (3)**, NOT a HERMESLITE-style model byte. Different discovery format than Protocol 1 entirely. |
| 12 | protocol version |
| 13 | code/firmware version |
| 20 | NUM_DDC (receiver count) |
| 21 | 1 = frequency sent as a phase word (not plain Hz) |
| 22 | 0 = big-endian, 3-byte I/Q |

Independently confirmed via piHPSDR's real client (`new_discovery.c`):
`buffer[0..3]==0 && (buffer[4]==2 || buffer[4]==3)` recognizes a reply,
`buffer[11]&0xFF` = device/board type (`NEW_DEVICE_ANGELIA` → "Angelia"),
`buffer[13]&0xFF` = software version — all match the table above exactly.

### DDC-specific packet (port 1025)

| Byte(s) | Meaning |
|---|---|
| 7 | DDC-enable bitmap (bit n = DDC n enabled) |
| 17 + ch×6 | ADC assignment for DDC `ch` (0 = ADC0, 1 = ADC1) |
| 18-19 + ch×6 | sample rate for DDC `ch`, kHz, big-endian 16-bit |
| 25 | sample rate LSB (piHPSDR client-side; cross-check against server's own field before trusting both describe the same thing) |
| 26 | bits per sample (piHPSDR sets 24) |
| **1363** | **Diversity sync register** — bit n = "sync DDC n into DDC0". Only present in a full-length packet; a short packet implies no sync. |

Independently confirmed via piHPSDR (`new_protocol.c`):
`receive_specific_buffer[1363] = 0x02` — "sync DDC1 to DDC0" (bit 1 set).

Diversity mechanism (server-side, real & hardware-verified per the
v0.7.0 release notes on all 3 receiver variants): when a DDC is synced to
DDC0 and DDC0 itself is enabled, DDC0's stream carries the interleaved
(DDC0, partner) I/Q pair instead of its own normal stream — 2× the normal
DDC0 packet rate. This is how piHPSDR/Thetis do complex magnitude/phase
combination of two ADC inputs (diversity noise-cancellation, HF
polarimetry) — both ADCs share the sample clock so the streams are
sample-coherent.

### High-priority packet (port 1027)

| Byte(s) | Meaning |
|---|---|
| 4, bit 0 | Run bit — start/stop streaming. 0→1 edge resets the DMA writer + stream/ring state. |
| 9 + ch×4 | Per-DDC frequency, 32-bit **phase word** (NOT plain Hz — needs phase-word↔Hz conversion; see `phaseword_to_pinc` in the server source) |
| **1401** | **OC1–OC7 outputs (bits 1–7)** — open-collector outputs for band/filter (BCD) control. Driven onto the real E1 expansion header pins (DIO4_P–DIO7_P) via `(b[1401] & 0x1e) << 3` — **explicitly the SAME bit-packing Protocol 1's own transceiver uses for its GPIO byte**, per the server source's own comment: "so filter boards wired for P1 keep working under P2." Only applied when the client sends a full-length (≥1402 byte) high-priority packet. |

Independently confirmed via piHPSDR (`new_protocol.c`, `oc_menu.c`):
`high_priority_buffer_to_radio[1401] = band->OCtx<<1` (while transmitting)
or `band->OCrx<<1` (while receiving) — written every high-priority tick.

**This is the real answer to "how do we control bandpass-filter/relay
boards"** — it's not a separate Linux-side GPIO/SSH mechanism, it's this
byte, riding in the SAME packet as the RX run-bit and per-DDC frequency.
GPIO/filter control can land alongside initial RX-only support, not as a
separate later phase.

### Real-world UX model (from piHPSDR's `oc_menu.c`)

A per-BAND, per-OC-output checkbox grid, with SEPARATE RX (`OCrx`) and TX
(`OCtx`) state per band — each ham band gets its own OC bit combination,
which an external relay/filter board decodes to select the right
bandpass filter. **This app's own existing HL2 OC Control is already
architecturally very close to this**: `MainWindow::OcBandIndexForFreq`
(per-band lookup) and `UpdateOcExtCtrl`'s `OcTxPinAction::Mox/Tune/
TwoTone/MoxTune/MoxTwoTone/TuneTwoTone/MoxTuneTwoTone` per-pin action
states are the same shape as piHPSDR's per-band/per-context OC model —
not a coincidence, strong reinforcement that the existing HL2 logic is a
genuinely good reference point (parallel/additive per the standing rule
above, not a shared rewrite).

## How to apply / next steps

1. Once the TRX Duo is powered on/networked: check its own web dashboard
   / app list first to see which firmware app it's actually booted into
   — this board can run multiple (Protocol 1 transceiver vs. one of the
   4 Protocol 2 receiver variants) — don't assume.
2. Confirmed target for the RX-only-first plan: **Protocol 2's
   `sdr_receiver_hpsdr2_125M`** (or `_narrow`/`_wide`/`_extrawide` for
   more DDCs/bandwidth).
3. This needs NEW discovery/connection code, not a branch on the
   existing HL2 discovery path — different discovery format entirely
   (Angelia board-type byte, not a HERMESLITE-style model byte). This
   also reinforces the standing rule: keep it genuinely separate.
4. Before writing any real client code: cross-check the byte offsets
   above against a live packet capture once the device is powered on —
   everything here is from server + one independent client's source,
   never from watching real wire traffic.
