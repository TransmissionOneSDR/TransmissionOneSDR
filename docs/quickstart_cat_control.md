# Transmission One SDR Quick Start: CAT Control (Loggers, Band Decoders, Amps, Tuners)

CAT lets other software and older accessories follow and tune Transmission One SDR over a serial port. Transmission One SDR speaks **Kenwood TS-2000
CAT**, the same as Thetis, so anything that supports a TS-2000 (or TS-480 / TS-50S) works.

You will find it in **Settings > Devices > External Devices > CAT Control**. There are **three independent ports**, so a logger, an
amplifier and a tuner can each have their own.

## Connecting software on the same PC

Windows needs a pair of linked virtual serial ports for this (Transmission One SDR uses one end, your software the other):

1. Install a virtual COM port pair tool such as **com0com** and create a pair, e.g. `COM20` <-> `COM21`.
2. In Transmission One SDR, open **CAT 1**: tick **Enable**, choose **COM20**, and set the baud rate your software expects (9600 is common).
3. In your software, choose **COM21** and the **same baud rate**, and pick the radio **Kenwood TS-2000** (or TS-480).
4. The status line under the port shows **Open - COM20 9600 8N1** and counts the commands answered.

## Connecting a real accessory (band decoder, amp, tuner)

Plug in its USB-serial adapter, press **Refresh** next to the COM port list, choose the adapter's port, and match the
accessory's baud rate, data bits, parity, stop bits and flow control (all are settable per port). If the adapter is
unplugged, the port reopens by itself when it comes back.

**Reports as** decides what the port answers to the `ID;` command. Pick the rig your software expects
(TS-2000, TS-480, TS-50S or SDR-1000).

## What CAT can do

| Command | Meaning |
|---|---|
| `FA` / `FB` | Read or set VFO A (RX1) and VFO B (RX2, or the split TX frequency) |
| `MD` | Mode (LSB, USB, CW, FM, AM, FSK) |
| `IF` | Full status: frequency, step, RIT, TX/RX, mode, split |
| `FT` | Split on/off |
| `RT` `RC` `RU` `RD` | RIT on/off, clear, up and down 10 Hz |
| `SM` | S-meter |
| `AG` | AF (speaker) volume |
| `PC` | TX power setting (read only) |
| `UP` `DN` | Tune up / down one step |
| `ID` `PS` `TQ` `AI` | Rig ID, power status, transmit status, auto-information (always off) |

Tuning and mode changes go through the same controls you use, so they behave exactly like doing it by hand. If the radio
is not connected Transmission One SDR answers `?;` rather than pretending.

Tick **Show CAT traffic** to watch what each port receives (`<`) and answers (`>`) live. It is the quickest way to see
what a program is asking for.

## Transmitting (PTT) from CAT - off until you switch it on

By default CAT can read and tune but **cannot transmit**: `TX;` is refused. To let a program key the radio (for example a
digital-mode program):

1. In **Transmit (PTT) from CAT**, tick **Allow CAT PTT**. Transmission One SDR asks you to confirm. It is **off again every time you
   start the app**, on purpose.
2. Set **Max transmit time**. CAT programs send no heartbeat, so this is the dead-man: a CAT transmission is ended after this
   long whatever the program does (default 120 s; digital modes need at least one full transmit period).

A CAT transmission always ends when:

- the program sends `RX;`,
- the time limit is reached,
- the port that started it closes or is unplugged,
- you switch **Allow CAT PTT** off,
- you press PTT off yourself.

It goes through the normal PTT, so the 3-minute TX timer and the SWR trip still apply. A program that keeps sending `TX;`
after a forced end is locked out until it stops. Only the main receiver is supported for transmit (`TX;` / `TX0;`).

## If it does not work

| Symptom | Fix |
|---|---|
| Status says "Cannot open COMx" | Another program already has that port, or the port name is wrong. Close the other program or pick a different port. |
| Software says "no response" | Baud rate / data bits / parity / stop bits do not match on both ends, or the two ends are not the same virtual pair. |
| Frequency changes are ignored | The radio is not connected, so Transmission One SDR answers `?;`. Connect first. |
| TX; does nothing | "Allow CAT PTT" is off (it always starts off), or the radio is already transmitting. |
