# TRX Duo accessory wiring plan

Real component inventory and a proposed wiring/control-bit plan, based on
actual product pages/schematics/datasheets (not assumptions) for every
board the user has. This is a PROPOSAL for the OC-bit assignment (which
physical control line drives which board) — that mapping isn't fixed by
any of the hardware itself, it's a design choice this app's own TX/config
code will need to make, so it needs sign-off before being treated as
final. Everything else (each board's own truth table, connector layout,
power requirements) is transcribed directly from the real datasheets/
schematics and should NOT be treated as adjustable.

All source PDFs/images are kept alongside this file for reference.

## Component inventory (all from 60dbm.com)

| Component | Product page | Role |
|---|---|---|
| RF Switching Board | https://www.60dbm.com/product/rf-switching-board/ | Central RX/TX signal router — ANT↔LNA↔BPF↔RX, and TX↔PA↔LPF↔ANT |
| 20W HF/6M LPF | https://www.60dbm.com/product/20w-hf-6m-lpf/ | TX low-pass filter, 10 bands (1.8–50 MHz) |
| HF RX BPF (9 Band) | https://www.60dbm.com/product/hf-bpf-9-band/ | RX band-pass filter, 9 bands (1.8–28 MHz, no 6m) |
| 10W HF/6M PA, cased | https://www.60dbm.com/product/10w-broadband-hf-6m-1-55mhz-rf-power-amplifier-cased/ | TX power amplifier, broadband (no band-select needed) |
| 500W Tandem Match SWR bridge | https://www.60dbm.com/product/500w-tandem-match-swr-bridge/ | Passive forward/reflected power sensing |

## RF signal flow

```
RX: ANT ──> [Switching Board: LNA?/BPF?] ──> (external BPF 9-Band board, if not bypassed)
            ──> (onboard LNA, if not bypassed) ──> TRX Duo RX in

TX: TRX Duo TX out ──> (external 10W PA) ──> (external LPF board)
            ──> [Switching Board: routes to ANT when PTT active] ──> ANT

SWR bridge: inline somewhere in the TX chain (exact insertion point is a
physical wiring choice, not dictated by any datasheet — likely between
the PA and LPF, or between the LPF and antenna/switching board, to read
real transmitted power). Forward/reflected DC outputs need their own
analog sense wiring, NOT digital control.
```

The Switching Board's own description confirms this is its literal job:
"RX signal goes from antenna connector ANT to onboard LNA... one of the
Band Pass Filters (on external board)... into RX input of SDR Transceiver
board... TX signal from SDR Transceiver board goes to external PA board,
LPF board and ATU board" (no ATU currently in this inventory).

## Control signals — real, per-board findings

### RF Switching Board — 3 independent lines (real schematic-confirmed)

4-pin PLS-04 connector: **pin 1 = +5V, pins 2/3/4 = UPR_1 (PTT)/UPR_2
(LNA bypass)/UPR_3 (BPF bypass)** — three SEPARATE on/off control lines,
each through its own transistor buffer/relay driver (VT6/VT3, VT7/VT4,
VT8/VT5 pairs in the real schematic), NOT binary-encoded. 3.3V tolerant
per the product description.

- **PTT** (UPR_1): turns off RX path, routes TX path to antenna.
- **LNA** (UPR_2): LNA-OFF bypasses the onboard LNA.
- **BPF** (UPR_3): BPF-OFF bypasses the external BPF board.

### LPF board — 4-bit binary band select (real schematic-confirmed)

4-pin header (pins 1–4, LSB→MSB), 3.3V-tolerant, feeding a real **CD4028BM
BCD-to-decimal decoder IC** on the board — confirms this is a plain 4-bit
binary index 0–9 selecting one of 10 bands, not an arbitrary code.
Separate 3-pin power connector: +5V/GND/GND.

| Band (MHz) | Pin1 | Pin2 | Pin3 | Pin4 |
|---|---|---|---|---|
| 1.8 | 0 | 0 | 0 | 0 |
| 3.5 | 1 | 0 | 0 | 0 |
| 7 | 0 | 1 | 0 | 0 |
| 10 | 1 | 1 | 0 | 0 |
| 14 | 0 | 0 | 1 | 0 |
| 18 | 1 | 0 | 1 | 0 |
| 21 | 0 | 1 | 1 | 0 |
| 24 | 1 | 1 | 1 | 0 |
| 28 | 0 | 0 | 0 | 1 |
| 50 | 1 | 0 | 0 | 1 |

### BPF (RX, 9-band) board — 4-bit binary band select (real schematic-confirmed)

Same 4-pin connector shape and separate 3-pin power connector (+5V/GND/
GND) as the LPF board, but **a DIFFERENT truth table** — do not assume
these two boards share encoding, even though both are "4-bit binary
select" in concept. Also has an onboard jumper to select 5V or 3.3V BCD
logic level (confirm which the LPF board also has/needs — its own
datasheet didn't show this jumper as clearly, worth a visual check
against the real board before wiring).

| Band (MHz) | Pin1 | Pin2 | Pin3 | Pin4 |
|---|---|---|---|---|
| 1.8 | 1 | 0 | 0 | 0 |
| 3.5 | 0 | 1 | 0 | 0 |
| 7 | 1 | 1 | 0 | 0 |
| 10 | 0 | 0 | 1 | 0 |
| 14 | 1 | 0 | 1 | 0 |
| 18 | 0 | 1 | 1 | 0 |
| 21 | 1 | 1 | 1 | 0 |
| 24 | 0 | 0 | 0 | 1 |
| 28 | 1 | 0 | 0 | 1 |

No 50 MHz row (this board only covers 1.8–28 MHz — 6m RX presumably
passes through un-filtered or via LNA-only bypass path).

### 10W PA — single PTT line, no band-select

PTT input can be configured GND-active or +(5–12)V-active (a jumper/wiring
choice on the amp itself). Has its own internal RX bypass relay. No
per-band control needed — broadband 0.5–55 MHz.

### SWR bridge — analog only, no control line

Passive tandem-match coupler. ~7V DC forward-power output at 500W (26dB
coupling) — **this exceeds the TRX Duo's 0–3.3V analog-in range** (Port B
per the connector guide), so a voltage divider (or similar scaling) is
needed between the bridge's forward/reflected outputs and whichever
analog-in pins are used. Real resistor values depend on the actual max
power this station will ever run — needs a deliberate choice, not a
default.

## OC-bit budget — CORRECTED 2026-09-08, only 4 bits are real, not 7

**Earlier assumption was wrong — checked against the real code, not just
the comment.** The high-priority packet's byte 1401 is documented in a
comment as "OC1..OC7 (bit1..bit7)", but the actual line that consumes it
is:

```c
if(n >= 1402) *rx_gpio = (uint8_t)((b[1401] & 0x1e) << 3);
```

`0x1e` = `0b00011110` — only bits 1–4 of byte 1401. Bits 5, 6, 7 are
masked out and never reach real hardware in this server. **The comment
describes the wire protocol's general capacity (shared with real
Thetis's own convention); this specific TRX Duo firmware only actually
drives 4 physical output bits (OC1–4), not 7.**

Traced further, at the FPGA level (`cfg/ports.xdc` +
`sdr_receiver_hpsdr2_125M/block_design.tcl`): the expansion header's
P-side pins (`exp_p_tri_io[0..7]`, real Zynq package pins — the physical
E1 differential header, 8 channels) ARE fully wired as an 8-bit GPIO
output at the FPGA fabric level, but the C server only ever writes
`(b[1401]&0x1e)<<3` into it — which lands OC1–4 in bits 4–7 of that byte
and leaves bits 0–3 permanently 0. **So there IS spare physical GPIO
capacity (4 more bits) at the hardware level, but using it means
modifying and rebuilding the actual TRX Duo firmware (Vivado/Xilinx
toolchain, real embedded-Linux build) — not just app-side work.** Real
option, not yet pursued; a materially bigger undertaking than the app
code itself.

### Real, current capacity: 4 usable OC bits, need is 7

- LPF + BPF shared band-select: 4 bits (as originally planned — both
  boards wired to the same 4 lines, each decodes via its own truth
  table).
- Switching board (PTT / LNA-bypass / BPF-bypass): 3 bits — **does NOT
  fit in the remaining capacity. The stock firmware has none left.**

### Real options, not yet decided — needs your input

1. **Firmware modification** — extend the server's C source (we have the
   real code, we understand the exact mechanism now) to also decode bits
   0–3 of byte 1401 into `exp_p_tri_io[0..3]`, giving a real 8 usable
   bits total. Requires rebuilding the FPGA bitstream/embedded Linux
   image (Vivado + the board's own build toolchain) — a genuine
   standalone project, not a quick patch.
2. **Split control paths** — keep the switching board's 3 lines OFF the
   OC byte entirely; drive them some other way (e.g. Port B's I2C/SPI/
   analog-out pins per the connector guide, if reachable over the
   network at all — not yet confirmed either).
3. **Reduce to fit** — e.g. drop LNA-bypass or BPF-bypass to a fixed/
   manual (physical jumper) setting instead of software control, freeing
   a bit for PTT to share the OC byte with band-select (3 bits total:
   band-select would then need to shrink too, doesn't obviously work
   without real re-design).
4. **Live-check first** — none of this is verified against the real
   device yet; worth confirming the mask really is `0x1e` on whatever
   firmware image actually ships/gets flashed before designing around a
   hard 4-bit limit (a newer firmware release could plausibly widen it -
   check `docs/trx_duo/protocol_notes.md`'s own notes on re-fetching the
   real tag/branch before assuming this is final).

**No OC-bit assignment table should be finalized until one of these paths
is chosen.**

## Real physical pinout — CONFIRMED 2026-09-08, two independent sources agree exactly

The vendor's own connector guide
(https://elekitsorparts.com/trx-duo-sdr-on-board-connectors-and-ports-guide/)
gives the real physical Port A pinout, and it matches the FPGA package
pin names found in the firmware's own `.xdc` constraint files EXACTLY,
pin for pin — this is now double-verified, not a guess:

| Port A physical pin | Signal | FPGA pin | Matches firmware's... |
|---|---|---|---|
| 1, 2 | 3V3 | — | — |
| 3 / 4 | DIO0_P / DIO0_N | G17 / G18 | `exp_p/n_tri_io[0]` |
| 5 / 6 | DIO1_P / DIO1_N | H16 / H17 | `exp_p/n_tri_io[1]` |
| 7 / 8 | DIO2_P / DIO2_N | J18 / H18 | `exp_p/n_tri_io[2]` |
| 9 / 10 | DIO3_P / DIO3_N | K17 / K18 | `exp_p/n_tri_io[3]` |
| **11** | **DIO4_P** | **L14** | **exp_p_tri_io[4] → OC1** |
| 12 | DIO4_N | L15 | `exp_n_tri_io[4]` (Protocol 1's `exp_n_alex[0]`, unused by P2) |
| **13** | **DIO5_P** | **L16** | **exp_p_tri_io[5] → OC2** |
| 14 | DIO5_N | L17 | `exp_n_tri_io[5]` (Protocol 1's `exp_n_alex[1]`, unused by P2) |
| **15** | **DIO6_P** | **K16** | **exp_p_tri_io[6] → OC3** |
| 16 | DIO6_N | J16 | `exp_n_tri_io[6]` (Protocol 1's `exp_n_alex[2]`, unused by P2) |
| **17** | **DIO7_P** | **M14** | **exp_p_tri_io[7] → OC4** |
| 18 | DIO7_N | M15 | `exp_n_tri_io[7]` (Protocol 1's `exp_n_alex[3]`, unused by P2) |
| 19, 20 | GND | — | — |

**So OC1–4 (the only 4 real, currently-working output bits under
Protocol 2) physically land on Port A pins 11, 13, 15, 17 — the P-side of
DIO4–DIO7.** Port A pins 3–10 (DIO0–DIO3, both P and N) and pins 12/14/
16/18 (DIO4–7 N-side) are NOT driven by the current server code at all —
real spare I/O at the hardware level, consistent with the "4 more bits
exist in the FPGA fabric but the C server never uses them" finding above.
Note Protocol 1's firmware uses the N-side of DIO4-7 for its own 4-bit
ALEX output instead of the P-side Protocol 2 uses - **whichever protocol
variant actually ends up running determines which physical pins (P or N
of DIO4-7) carry the OC bus** - don't wire against the wrong side.

### Port B — real pinout (relevant to the SWR bridge + control-bit shortage)

| Pin | Signal | Notes |
|---|---|---|
| 1, 2 | 5V | |
| 3–6 | SPI (MOSI/MISO/SCK/CS#) | 3.3V |
| 7, 8 | UART (TX/RX) | 3.3V |
| 9, 10 | I2C (SCL/SDA) | 3.3V |
| 11, 12 | GND | |
| 13–16 | Analog Input 0–3 | **0–3.3V** — real candidate for the SWR bridge's forward/reflected sense lines (after a voltage divider — bridge output is ~7V DC at 500W, well over this 3.3V max) |
| 17–20 | Analog Output 0–3 | 0–1.8V |

Port B's real, physical SPI/I2C/UART pins make "Option 2" in the
control-bit-shortage discussion above (drive the switching board's 3
extra lines via a small I2C GPIO expander instead of the OC byte)
genuinely viable at the hardware level — but whether the network
protocol actually exposes I2C/SPI passthrough at all (vs. these being
Linux-side-only, needing a companion service) is still unconfirmed; the
DDC-specific/high-priority packets read so far show no such command.

### Port C / IN1 / IN2 / Port D — real, but not relevant to this build

Port C: ADC config jumpers (DITH/PGA/EN2 — dither mode, PGA gain select,
ADC2 disable). Port IN1/IN2: bypass the input lowpass filters on RX1/RX2
for undersampling experiments. Port D: JTAG debug only. None of these
carry general-purpose control for external accessory boards.

### Other open items

1. Does the LPF board actually have the same 5V/3.3V BCD-level jumper the
   BPF board has? (BPF's schematic clearly shows one; LPF's datasheet
   text didn't call it out as clearly.) Both need to be set to the SAME
   logic level as whatever this app/TRX Duo actually drives (3.3V, per
   the protocol's own "3.3v tolerance" note — matches Port A's real 3.3V
   logic level too).
2. SWR bridge voltage-divider values not yet chosen (depends on real max
   TX power this station will ever run) — Port B's Analog Input 0-3.3V
   range is the real target once chosen.
3. Whether I2C/SPI (Port B) is reachable over the network protocol at all,
   or Linux-side only — needed to know if "Option 2" (control-bit
   shortage) is actually viable without firmware modification.
