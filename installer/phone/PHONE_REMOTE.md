# Transmission One SDR Remote - connecting your Android phone

This folder holds the phone app, **Transmission One SDR Remote** (an `.apk` file), for operating the radio over your
home Wi-Fi. If the file is missing, build it from the `android/` folder of the source code.

## One-time setup on the PC
1. Start Transmission One SDR and open **Settings > TCI Server**.
2. Leave the bind address as `0.0.0.0:50001` (listens on every network adapter).
3. Set an **access token** (press *Generate*). Without one, any device on your network can connect,
   and remote transmit cannot be enabled at all.
4. Press **Start**. The status line shows the port and how many clients are connected.
5. Find the PC's address on your home network (for example `192.168.0.128`).

## On the phone
1. Copy the `.apk` file to the phone and open it (allow "install unknown apps" for that file manager
   if Android asks).
2. The easy way: press **Find PC**. The phone looks for your PC on the Wi-Fi and fills in the address and port. If the PC
   uses an access token, the phone offers to **Pair**: the PC then shows a box with a 4-digit code (the same code is on the
   phone). Check they match and click **Allow** on the PC, and the phone receives the token by itself and connects.
   (Needs "Let the phone app find this PC" ticked in Settings > TCI Server, which it is by default.)
3. Or by hand: enter the PC's address (just the address, no port, no `http://`), port `50001`, and the token, then press
   **Connect**. The phone must be on the same Wi-Fi as the PC.
4. The phone keeps the token encrypted and reconnects by itself when you come back to the app or the Wi-Fi returns - until
   you press **Disconnect** yourself. It never starts transmitting on its own.

The app has: band buttons, a tuning step with -/+, a typed-frequency box, mode buttons, RX1/RX2 selector,
tap-to-tune on the spectrum, S-meter, volume, and push-to-talk / tune buttons.

If it says **Refused: bad access token**, the token on the phone does not match the PC's.

## Remote transmit (off by default)
Transmitting from the phone is refused unless **all** of these hold:
- the access token is set and the phone presented it;
- **Allow remote TX** is ticked in Settings > TCI Server (it is switched off again every time Transmission One SDR starts);
- the phone keeps sending its heartbeat and audio.

Transmission ends automatically when you release the button, when the phone stops responding (about 1.5 s),
at the time limits in Settings (PTT up to 3 minutes, TUNE separately), if the phone disconnects, or on any local
safety trip. Frequency, mode and drive are locked while a remote transmission runs, and pressing PTT/TUNE off on
the PC always wins. Remote drive is capped by the "Remote drive limit" setting. Start with a dummy load or a
tuned antenna and low drive.

## Keeping it safe
- Use the token, and generate a new one if it is ever exposed.
- The server only accepts connections from your local network, never from the internet. Do not forward port
  50001 on your router.

## Tablets
On a tablet (screen 600 dp wide or more) the same app shows a wider layout: RX1 and RX2 spectrum and waterfall together
with big touch buttons, and it rotates. Setup and safety are exactly the same as for a phone.
