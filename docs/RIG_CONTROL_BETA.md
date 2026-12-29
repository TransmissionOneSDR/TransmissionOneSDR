# Yaesu and Icom radio control: notes for beta testers

**This has never been tried on a real radio.** The commands pass their tests, but only a radio can show they are right.

**Radios listed:** Yaesu FTDX10, FTDX101D/MP, FT-710, FT-991A. Icom IC-7300, IC-7610, IC-705, IC-9700, IC-7100.

**What it does:** frequency, mode, signal meter, hold-to-talk, and the radio's audio through the computer.
**What it does not do:** no waterfall or spectrum, no filters or noise reduction, no link to the logbook, DX spots or FT8.

## Before you start

- Connect the radio's USB cable. On Windows, install the maker's USB driver if no port appears.
- Yaesu: set CAT RATE to 38400. Use the "Enhanced" port.
- Icom: set the CI-V USB speed to match (115200; IC-7100 19200) and note the CI-V address.
- In the radio's menu, set nothing to transmit or key from RTS or DTR on this port.
- Set the radio's own transmit time-out timer.
- Linux: if the port will not open, run `sudo adduser $USER dialout`, then log out and in.

## Connecting

View menu, **Yaesu / Icom Radio (CAT)**. Choose the radio, port and speed. For sound, choose all four devices by hand, then
press **Connect**. Changes to the sound devices take effect on the next Connect.

## Transmit: use a dummy load for the first tries

- Tick **Allow transmit**, then hold **Hold to talk**.
- It stops when you let go, after three minutes, or if the window loses focus or closes.
- For your computer microphone to be heard, the radio must take its transmit audio from USB.
- **If the program crashes or the USB cable comes out while transmitting, the radio may stay on transmit.** Switch it off.

## Please report

Radio model, Windows or Linux, and for each of these whether it worked:

1. Connects and shows the right frequency and mode.
2. Turning the radio's dial updates T1; changing frequency and mode in T1 updates the radio.
3. Signal meter moves sensibly.
4. Receive audio: clean, no crackles, delay acceptable.
5. Transmit starts and stops every time, on a dummy load.
6. Microphone audio is heard on transmit.
7. Anything odd when connecting or disconnecting, especially any unwanted transmit.
