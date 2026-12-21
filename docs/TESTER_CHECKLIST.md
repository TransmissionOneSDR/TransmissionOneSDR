# Transmission One SDR - tester checklist

Thank you for testing. This takes about 15 minutes and does not need a radio for the first parts. Please tell us **what you did, what you
expected and what happened**, and attach the files named at the end.

## 1. Before you start
- Windows 10 (version 1809 or newer) or Windows 11, 64-bit.
- Note your PC: make and model, processor, graphics (onboard or dedicated card), and whether you use Wi-Fi or a cable for the radio.

## 2. Install
- Run the installer. If Windows SmartScreen or the firewall asks something, say what it asked and what you chose.
- Did the installer finish without an error? Did it ask for anything unexpected?
- If you answered "No" to the optional downloads, that is fine.

## 3. First launch (no radio needed)
- The **set-up wizard** should appear by itself. Note what its Graphics page says about your PC and which style it recommends.
- Finish it (or skip it). Re-open it later from **Help > Setup wizard**.
- Does the main window open? Are the spectrum and waterfall panels drawn (a grid is normal until a radio is connected)?
- Open **View** and open a few windows (Settings, RX Meters, Logbook, Propagation Map). Note anything that is blank, cut off or looks wrong.

## 4. With a Hermes Lite 2
- Switch the radio on, connect it, press **Connect**. Does the frequency show and does the spectrum move?
- If it does not connect: open **Settings > Radio Options > Network adapter**, choose the network card the radio is on, and try again.
- Tune around, change mode and bandwidth. Do you hear audio?
- **Transmit tests only into a dummy load or a correct antenna, with the power turned down, and only if you are licensed to transmit.**

## 4b. Digital modes built in (new; a radio is only needed for the last two lines of each item)
- **RTTY / PSK:** Settings > Digital Services > RTTY / PSK. Choose RX1 or RX2, pick a mode, leave "Set the receiver up for the mode" ticked. Does the receiver go to DIGU and
  its noise reduction and notches switch off? Switch the mode off: does everything come back? Tune a PSK31 signal (14.070 MHz USB): does text appear in Digital Decodes?
- **Live typing and macros:** with a dummy load and low power, tick Enable transmit, press Start live typing and type; try Alt+F1 to Alt+F6. Stop and End must unkey at once.
- **SSTV:** Settings > Digital Services > SSTV. Tick Receive SSTV, choose a band and press Tune (Europe or America), try the Scan. Does a picture build up, is it saved
  (Documents\Transmission One SDR recordings\SSTV), and does the SSTV picture HUD (Settings > Display > Custom Meters > Add SSTV picture) show it?
- **Sending SSTV:** only into a dummy load. Note which sideband the receiver is in on 80 m / 40 m (it should be lower) and on 20 m (upper).

## 5. Uninstall
- Uninstall from Windows Settings (Apps). It asks whether to also delete your settings and data. Answer **No** the first time, reinstall,
  and check your settings are still there.

## 6. What to send back
1. A description of the problem.
2. **Help > Save diagnostic report...** - a text file with your PC's graphics, network adapters and recent activity. It contains no callsign,
   location or IP address; read it before you send it.
3. If the program closed by itself: the file `TransmissionOneSDR_crash.txt` from your temp folder (press Win+R and type `%TEMP%`).
4. A screenshot if something looks wrong.
