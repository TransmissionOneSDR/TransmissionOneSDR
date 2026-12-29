# Transmission One SDR on Linux (experimental)

## New in 0.2.1
- **WebSDRs** (View menu): listen on KiwiSDR and UberSDR receivers over the internet, with noise reduction, FT8, FT4 and WSPR
  decoding, stations shown on the globe, and MP3 recording.
- **Second Receiver** (View menu): an SDRplay beside your radio. **Beta, untested: testers needed.**
- **Yaesu / Icom radio (CAT)** (View menu): frequency, mode, signal meter, hold-to-talk and sound. **Beta, untested: testers
  needed.** Use a dummy load for your first transmissions.
- **RX-888** receiver on Linux. **Beta, untested: testers needed.**
- Rotator section rebuilt, with a search by town name.
- FT8 decoding is much faster, so a busy band no longer takes longer to decode than the slot lasts.
- Better sound timing (thread priority, shorter buffers) and a warning when a chosen sound device is missing.
- Fixed: a crash on closing after a PureSignal correction was restored; a memory fault in the transmit voice gate; a hang on
  Disconnect after a sound device was unplugged; windows opening behind the receivers; speech model downloads being rejected.

## What you need
- **A screen of at least 2560x1440** (often called 2K). The app is laid out for large screens; 1080p screens are not supported.
- **A modern PC** with a graphics driver that provides OpenGL 3.3. Live translation and speech recognition need a good deal of
  processor power on top.
- **Ubuntu 26.04**. This package does not run on Windows; Windows has its own installer.

## Install
For **Ubuntu 26.04** on a 64-bit Intel or AMD PC. Other versions and ARM will not install this package.
Download the `.deb`, then in the folder it is in:

    sudo apt install ./transmission-one-sdr_0.2.1_amd64.deb

It needs an internet connection, to fetch the libraries it uses.

- **Serial accessories and Yaesu / Icom radios:** `sudo usermod -aG dialout $USER`, then restart.
- **SDRplay:** also install SDRplay's API for Linux (3.15 or a later 3.x) from sdrplay.com.
- **RTL-SDR:** install `librtlsdr0` if it was not installed with the package.
- **RX-888:** plug it in after installing, and choose its firmware file `SDDC_FX3.img` in Settings > Radio Options.

## Tried so far (one mini PC, Ubuntu 26.04)
Working: Hermes Lite 2 receive, transmit and PureSignal; SDRplay RSP1A and RSP1B; WebSDRs; DAB; DeepFilter noise reduction;
web maps; an amplifier on a serial port.

**Beta, untested, testers needed:** Second Receiver, Yaesu / Icom control, RX-888. RTL-SDR has not been tried with real
hardware either, and nor have some SDRplay decoder windows.

Please report what works and what does not: open an issue on GitHub, or use Help > Report a problem.

Not on Linux: built-in live streaming (use OBS Studio), camera and video backgrounds, capturing other windows, ASIO.
DMR voice is not included.

## Build from source
Packages (Ubuntu 26.04):

    sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev qt6-base-private-dev qt6-serialport-dev \
      qt6-shadertools-dev qt6-svg-dev qt6-webengine-dev qt6-websockets-dev libasio-dev libsqlite3-dev librtmidi-dev \
      libsndfile1-dev libmp3lame-dev libfftw3-dev libfaad-dev libssl-dev libusb-1.0-0-dev libwhisper-dev libllama-dev \
      libggml-dev portaudio19-dev libpulse-dev libasound2-dev libopus-dev libvulkan-dev zlib1g-dev catch2

Then, from the source folder:

    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DT1_LINUX_APP=ON
    cmake --build build
    cd build && cpack

The SDRplay helper is only built where SDRplay's API (with its headers) is installed.
