# Transmission One SDR Quick Start: Listen From Your Phone Away From Home (Tailscale)

At home, the phone app connects over your Wi-Fi with no extra setup. To use it from anywhere (mobile data, another Wi-Fi), Transmission One SDR uses **Tailscale**, a free private VPN. Your radio is never opened to the public internet.

## One-time setup (about 10 minutes)

1. **Install Tailscale on the PC and on the phone.** Download it from tailscale.com (Windows) and from the Play Store (Android). Sign in to the **same account** on both.
2. **Find the PC's Tailscale address.** Click the Tailscale icon in the Windows tray. The PC's address starts with `100.` (for example `100.101.102.103`). The Tailscale app on the phone also lists it under your devices.
3. **Set an access token in Transmission One SDR.** Go to **Settings > Devices > TCI Server**, type any long password into **Access token**, and note it down. Remote access is refused without a token.
4. **Tick "Allow remote access over Tailscale".** It is on the same tab and is off by default.
5. **Leave Tailscale running** on both devices (the PC's Tailscale should start with Windows).

## Connecting from the phone

1. Make sure Tailscale is **on** on the phone (a key icon shows in the status bar).
2. Open the Transmission One SDR Remote phone app. Under **Connection** enter:
   - **PC address:** the PC's `100.x.x.x` Tailscale address
   - **port:** `50001` (the default shown in Settings > Devices > TCI Server)
   - **access token:** the token from step 3
3. Tap **Connect**. Test it on mobile data (Wi-Fi off) the first time.

## If it won't connect

| Symptom | Fix |
|---|---|
| "Refused" | Token missing or mistyped, or the Tailscale checkbox is off. |
| Times out | Tailscale not running on one device, or Windows Firewall blocks it. Windows may treat the Tailscale network as **Public**; allow Transmission One SDR (`hl2_gui.exe`) through the firewall for Public networks. |
| Works at home, not away | You are still entering the home Wi-Fi address. Use the `100.` address. |
| Audio cuts when the screen is off | Keep the phone app's background-listening option on. |

## Safety notes

- Only devices signed in to **your** Tailscale account can reach the PC. Direct connections from the public internet are always refused.
- Transmitting from the phone is a separate, off-by-default switch in Transmission One SDR, and only works with a token set. Never transmit unattended.
- Keep the access token private. Change it in Settings > Devices > TCI Server if you share the phone.
