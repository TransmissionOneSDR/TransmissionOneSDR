# Research: adding the RX-888 as a receive-only radio (2026-10-28)

Request: "research adding the SDR from https://www.rx-888.com/rx/opensource.html, SDR RX only, into this app". Research only, nothing is built.

## What it is
- RX-888 (and the newer RX-888 Mk II): a direct-sampling HF/VHF receiver. A 16-bit ADC (LTC2208 class) samples the antenna directly, a Cypress/Infineon FX3 USB 3.0 chip streams the raw samples to the PC, and a Si5351 makes the sample clock. There is no tuner or DDC in the hardware: the PC does all the tuning.
- The vendor page says the hardware and software are open source (hardware CC-BY-SA 4.0: schematic and board PDFs; software: github.com/ik1xpv/ExtIO_sddc, support@rx-888.com).
- Sample clock: user selectable roughly 50 to 140 MHz; up to about 130 MS/s is the usual maximum (many units run hot above about 64 MS/s). Raw output is real 16-bit samples, so 64 MS/s = about 128 MB/s and 128 MS/s = about 256 MB/s over USB 3.

## How the PC talks to it (from the open firmware docs, ringof.github.io/rx888-firmware, and ExtIO_sddc)
- First connect: the FX3 shows as a bootloader (VID 0x04B4, PID 0x00F3). The host uploads the firmware image `SDDC_FX3.img` (in the ExtIO_sddc repository root); the device re-enumerates (PID 0x00F1).
- Vendor control requests (all OUT unless noted): 0xAA STARTFX3 (start streaming), 0xAB STOPFX3, 0xAC TESTFX3 (IN, 4 bytes: hardware id and firmware version), 0xAD GPIOFX3 (32-bit GPIO mask), 0xAE/0xAF I2C write/read, 0xB2 STARTADC (4 bytes: ADC clock in Hz), 0xB6 SETARGFX3 (wValue = value, wIndex = argument id: 10 = PE4304 attenuator 0-63, 11 = AD8370 VGA 0-255), 0xB1 RESETFX3.
- Data: bulk IN endpoint 0x81, 1024-byte packets, burst 16, 16 KiB DMA buffers; the host must keep several asynchronous transfers in flight.
- Not confirmed: whether samples are signed or offset binary (check on a real unit; ExtIO_sddc and ka9q-radio rx888.c show how they convert).

## Licences
- ExtIO_sddc: MIT (copyright Oscar Steila 2017-2020). Firmware (rx888-firmware): MIT; Cypress FX3 SDK has its own licence. Hardware: CC-BY-SA 4.0.
- rx888-tools: MIT except the vendored ezusb loader (GPL-2.0+); this app is GPL-3.0-or-later, so GPL parts are compatible, MIT parts need their notice in CREDITS.md. A firmware image would be bundled or downloaded (user-approved download per the standing rule).

## What this app needs (fit with the existing code)
- The app already has the right seam: `RadioLink` (app/hl2_gui/radio_link.*) hides the radio behind one class with a receive-only mode (Protocol 2 ANAN/TRX Duo and standard Protocol 1 ANAN already use it, TX refused, PTT never sent) and hands I/Q to the receivers as 192 kHz complex samples via `StartReceiving`. An RX-888 would be a fourth RadioLink kind, `ForRx888`.
- New pieces, in order of size:
  1. USB layer: libusb-1.0 (vcpkg `libusb`, LGPL-2.1, dynamic DLL) or WinUSB directly. Windows needs a driver bound to the FX3 (WinUSB via the vendor installer or Zadig); the installer would have to document or script that. Bootloader firmware upload, STARTADC/STARTFX3, async bulk transfers (about 8 x 16 KiB in flight, more at 128 MS/s).
  2. Software DDC: an NCO mixes the wanted frequency to 0 Hz, then decimation by large factors (for example 64 MS/s to 192 kHz = 333.3, so pick an ADC clock that divides: 61.44 MS/s / 192 kHz = 320, or 122.88 MS/s / 640). Realistic design: CIC or polyphase half-band cascade for the first stages (SIMD, this runs at tens of MS/s: a single core must sustain 64-128 M complex multiplies per second), then a short FIR to 192 kHz. Two or more receivers = two NCO/decimator chains over the same stream.
  3. RadioLink glue: tuning goes to the NCO (not hardware), the gain slider maps to attenuator + VGA, the ADC clock and sample-rate choice (64 or 128 MS/s) in Settings > Radio Options, ADC overload detect (peak near full scale) feeds the existing overload indicator, HF direct-sampling range 0 to ADC/2 (about 32 MHz at 64 MS/s, 64 MHz at 128 MS/s; no VHF without the higher Nyquist zones/aliasing).
  4. UI: radio type "RX-888 (receive only)" next to the Protocol 2 opt-in, no TX controls (as for the other receive-only radios), maybe a wider spectrum (the app's spectrum is built for 192 kHz wire rate: a wideband view of the whole 0-30 MHz needs a separate FFT of the raw stream, optional later).
- Effort estimate: USB + firmware upload + clock/gain control about a day; DDC (fast, correct, tested) about a day or two; RadioLink/Settings/detection/installer driver notes about a day; real-hardware tuning and overload/gain calibration needs the user's unit. Not testable without the hardware (no unit has been seen on this PC).

## Risks and open questions
- Performance: 64 MS/s real input needs about 128 MB/s USB bulk and AVX2-class DDC; a mini PC (UM690) is probably fine at 64 MS/s, 128 MS/s is hot and heavy.
- Driver install on Windows 11 (WinUSB binding) is the likeliest support problem; the vendor's software ships a Cypress driver.
- Firmware image redistribution and its provenance (MIT, but built with the Cypress SDK) - confirm before bundling.
- The Mk II / RX999 variants differ in front end (attenuator/VGA ids, clock options) - the hardware id from TESTFX3 should select the right control set.
- Which model does the user own? Mk I and Mk II differ.

## Sources
- https://www.rx-888.com/rx/opensource.html
- https://github.com/ik1xpv/ExtIO_sddc (MIT; Core/FX3handler.cpp, SDDC_FX3.img, libsddc)
- https://ringof.github.io/rx888-firmware/architecture/ (USB protocol, MIT firmware)
- https://github.com/ringof/rx888-tools (libusb host tools, 135 MS/s int16 stream, Linux)
- https://wsprdaemon.readthedocs.io/en/latest/configuration/radiod@.conf/hardware.html (ka9q-radio notes: 129.6 MS/s ADC, thermal limit)

## Using it alongside the Hermes Lite 2 (user question 2026-10-28)
Yes in principle: the HL2 stays the transmitter and RX1 (and its own RX2); the RX-888 would be an extra receive-only source. The app's RadioLink is one radio at a time today, so this needs a second, independent source: the RX-888 DDC output (192 kHz I/Q) would feed RX2 (or a new RX3) instead of the HL2's second receiver, with its own frequency, mode and audio device (RX2 already has its own output device). The RX-888 covers what the HL2 cannot: below the HL2's range down to near 0 Hz, and above its top end up to about half the ADC clock (about 32 MHz at 64 MS/s, about 64 MHz at 128 MS/s; VHF only by aliasing, with less sensitivity). Two USB devices and two network/USB loads at once: needs a USB 3 port and a CPU that can run the DDC (tens of MS/s) next to WDSP. Things that would NOT work with the RX-888 as source: split/sync with the HL2 clock, diversity (separate clocks), PureSignal. Not built; a bigger change than RX-888 as the only radio.
