# TRX Duo (2nd radio) — research notes

Working notes for adding support for the TRX Duo SDR as a second radio in
this app, alongside the existing Hermes Lite 2 (HL2). Hardware is owned
by the user as of 2026-09-08 but not yet powered on/networked — nothing
below has been live-verified against the real unit yet.

**Real scope, stated explicitly by the user 2026-09-08**: this is a
complete second HF transceiver build — TRX Duo main board plus a full
accessory chain (RF switching board, TX low-pass filter, RX band-pass
filter, a real power amplifier, an SWR bridge — see
[`hardware/wiring_plan.md`](hardware/wiring_plan.md) for the full
inventory and real wiring plan) — and the end goal is **full TX+RX
control from this app**, not RX-only forever. RX-only-first
([`protocol_notes.md`](protocol_notes.md)) is the safe BUILD SEQUENCE
(matches this project's own TX-safety discipline — prove the fundamentals
work before adding a real PA/PTT-controlled antenna relay into the mix),
not a scope limit. Don't lose sight of the real target while working
through the RX-only phase.

**Read [`../../CLAUDE.md`](../../CLAUDE.md),
[`protocol_notes.md`](protocol_notes.md), and
[`hardware/wiring_plan.md`](hardware/wiring_plan.md) before writing any
TRX Duo code.**

## Standing rule

**A full working HL2 is always this app's #1 priority.** TRX Duo support
must be additive-only — never a refactor of the existing HL2
`RadioSession`/protocol/TX-safety code paths, and never anything that adds
risk to the HL2's own working, hardware-verified integration. See
`protocol_notes.md`'s own "How to apply" section for specifics.

## Contents

- `protocol_notes.md` — the real technical findings: which firmware/
  protocol the TRX Duo actually runs, exact wire-format byte offsets,
  discovery format, and the open-collector (GPIO/filter-board) control
  mechanism — with everything cross-checked against two independent real
  implementations (the server firmware itself, and piHPSDR's real client).
- `reference_source/` — NOT part of the public repository (git-ignored; see the
  licensing note below). On the developer's machine it holds local copies of the actual
  open-source protocol implementations this research is based on, so future
  work doesn't depend on re-fetching from GitHub. To recreate it, fetch the
  files named below from the projects listed at the end of this file:
  - `protocol1_sdr-transceiver-hpsdr.c` — Protocol 1 (Metis/Hermes-
    emulation) server, from Franco Venturi's fork of
    `pavel-demin/red-pitaya-notes`.
  - `protocol2_sdr-receiver-hpsdr2_125M.c` — Protocol 2 RX-only server
    (standard 8-DDC variant), from the same fork's `v0.7.0` tag /
    `TRX-duo-125M-122M88` branch (NOT on that repo's default branch —
    see protocol_notes.md for why a plain `git clone` misses this).
  - `pihpsdr_new_protocol.c` / `pihpsdr_new_discovery.c` /
    `pihpsdr_oc_menu.c` / `pihpsdr_new_protocol.h` — real Protocol 2
    CLIENT source from `g0orx/pihpsdr`, used to independently confirm the
    server-side reading above.
- `hardware/` — the REAL accessory hardware this build actually uses (all
  from 60dbm.com, user-supplied product links 2026-09-08):
  - `wiring_plan.md` — full component inventory, RF signal flow, and the
    real per-board control-line/truth-table findings, real physical Port
    A/B pinout (2 independent sources match exactly), and the CORRECTED
    OC-bit budget (only 4 real usable bits, not the 7 first assumed - 4
    open resolution options, none chosen yet). **Read this before any
    accessory-control code.**
  - `TRX_Duo_Plan_Going_Forward.pdf` / `TRX_Duo_Wiring_Diagrams.pdf` /
    `TRX_Duo_Pinout_Reference.pdf` — the same content as printable PDFs
    (status/decisions summary, a drawn RF signal-flow + control-signal
    block diagram, and clean pinout/truth-table reference tables).
    Regenerate after editing `wiring_plan.md`/`protocol_notes.md` via
    `C:\Python314\python.exe generate_pdfs.py` in this directory
    (requires `reportlab`/`pypdf`, already installed).
  - `60dbm_lpf_20w_*` — TX low-pass filter (10-band) datasheet + real
    wiring diagram/truth table.
  - `60dbm_bpf_9band_*` — RX band-pass filter (9-band) datasheet + real
    wiring diagram/truth table (DIFFERENT encoding than the LPF above -
    don't assume they match).
  - `60dbm_switching_board_*` — RF switching board (RX/TX routing, LNA/
    BPF bypass) real schematic + assembly drawing.

## Licensing note

The files under `reference_source/` are verbatim copies of other people's
open-source projects, kept only as a local research reference on the
developer's machine. They are NOT part of this repository (they are
git-ignored), are NOT part of this app's own codebase/build, and carry their
original authors' own licenses (GPL for piHPSDR; check each file's own
header). Do not copy code out of them into this app's source without checking
license compatibility first.

The vendor datasheets and schematics `hardware/60dbm_*` (60dbm.com), and the
TCI protocol PDF `docs/TCI Protocol.pdf`, are third-party documents kept
locally as a reference for hardware the developer has purchased. They are also
git-ignored and not redistributed; obtain them from their publishers. The
remaining files under `hardware/` (`wiring_plan.md` and the `TRX_Duo_*` PDFs)
are this project's own notes.

- `pavel-demin/red-pitaya-notes`: https://github.com/pavel-demin/red-pitaya-notes
- `fventuri/red-pitaya-notes` (TRX Duo fork): https://github.com/fventuri/red-pitaya-notes
- `g0orx/pihpsdr`: https://github.com/g0orx/pihpsdr

## Status / next step

Research-only so far, no app code written. Real next step: once the TRX
Duo is powered on and networked, check what firmware app it's actually
running (its own web dashboard/app list), then try discovery and a packet
capture to confirm the findings in `protocol_notes.md` against the real
unit before writing any client code.
