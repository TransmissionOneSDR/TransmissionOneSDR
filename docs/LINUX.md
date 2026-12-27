# Transmission One SDR on Linux (experimental)

## What you need
- **A screen of at least 2560x1440** (often called 2K). The app is laid out for large screens; 1080p screens are not supported.
- **A modern PC** with a graphics driver that provides OpenGL 3.3. Live translation and speech recognition need a good deal of processor power on top.
- **Ubuntu 26.04** (below). This package does not run on Windows; Windows has its own installer.

## Install
For **Ubuntu 26.04** on a 64-bit Intel or AMD PC. Other versions and ARM will not install this package.
Download the `.deb`, then in the folder it is in:

    sudo apt install ./transmission-one-sdr_0.2.0_amd64.deb

It needs an internet connection, to fetch the libraries it uses.

- **Serial accessories** (amplifier, antenna switch, rotator): `sudo usermod -aG dialout $USER`, then restart.
- **SDRplay:** also install SDRplay's API for Linux (3.15 or a later 3.x) from sdrplay.com.

## Tried so far (one mini PC, Ubuntu 26.04)
Working: Hermes Lite 2 receive, transmit and PureSignal; SDRplay RSP1 receiver; DAB; DeepFilter noise reduction; web maps; an amplifier on a serial port.

Not tried with real hardware: RTL-SDR. Some SDRplay decoder windows have not been tried either.

Not on Linux: RX-888, built-in live streaming (use OBS Studio), camera and video backgrounds, capturing other windows, ASIO.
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
