# Episode 1 - Install and first start

**Working title:** Transmission One SDR Quick Start #1: Install and First Start
**Length:** about 5 minutes. **Audience:** a ham with a Hermes Lite 2 who has never run the program.
**Status:** DRAFT for review. Items marked **[CHECK]** are things I could not confirm from the code and need to be looked at on screen while recording. Nothing in the new installer (built 2026-10-19 10:45) has been tested yet, so record only after you have run it once yourself.

## Before recording
- Use a clean Windows user, or take a restore point, so the installer and the setup wizard appear as a new user sees them. The wizard only shows by itself on a first launch of an INSTALLED copy.
- Have the installer file `Transmission One SDR-0.1.0-win64.exe` on the Desktop.
- Radio can be off or unplugged for this episode (the radio is episode 2). If it is plugged in, the program will find it, which is fine: the Radio page will show a tick.
- Recording setup: OBS, 1920x1080, 30 fps, cursor visible, system sounds off. Record the voice-over separately and lay it on afterwards.
- Windows scale 100% or 125%, light notifications off (Focus assist on).

## Script and shot list

### 1. Cold open (0:00 - 0:20)
**Screen:** the finished program, spectrum and waterfall moving, a quick pan over the RX1 window. Title card: "Transmission One SDR - Quick Start 1".
**Voice:** "This is Transmission One SDR, a free program for the Hermes Lite 2. In this first video we install it, run the set-up wizard, and get it ready to connect to your radio. It takes about five minutes."

### 2. What you need (0:20 - 0:45)
**Screen:** a simple slide: Windows 10 (version 1809 or newer) or Windows 11, 64-bit. A Hermes Lite 2 on the same network. Speakers or headphones. A microphone for transmitting later.
**Voice:** "You need a 64-bit PC running Windows 10 version 1809 or newer, or Windows 11, and your Hermes Lite 2 on the same network. The installer checks this for you, and stops with a clear message if the PC is too old."
**Note:** this is the pre-install check (32-bit Windows and anything older than 1809 are refused).

### 3. Run the installer (0:45 - 2:00)
**Screen:** double-click the installer on the Desktop.
- Windows may ask "Do you want to allow this app to make changes?" - click Yes. **[CHECK]** whether SmartScreen shows a warning on an unsigned installer; if it does, show "More info" then "Run anyway" and say why (the program is not code-signed yet).
- Welcome page, Next. Licence page (GPL v3 or later), read it briefly, I Agree.
- Components page: show the main program (ticked) and the optional hardware panels (amplifier, antenna switch, antenna tuner, rotator). **[CHECK]** the exact wording on screen.
- Install location: the default is on the C: drive in a folder called "Transmission One SDR". Leave it.
- Optional downloads for Live Translation (speech recognition, the Kokoro voice, the translation model). **[CHECK]** the exact page and whether it appears as a choice or a prompt.
**Voice:** "Click through the installer. On the components page you can add panels for an amplifier, antenna switch, antenna tuner or rotator. Leave them off if you do not own that hardware; you can run the installer again later to add them. The translation downloads are large, up to several gigabytes in total, so skip them for now. You can fetch them later from inside the program, in the Live Translation window."
**Screen:** progress bar, Finish. Untick "Run" if offered, or leave it ticked. **[CHECK]**.
**Callout on screen:** "Installing over an older version keeps your radio options, but resets the equaliser and microphone settings to their defaults." (This is deliberate: every install resets everything except Radio Options.)

### 4. First launch and the set-up wizard (2:00 - 4:00)
**Screen:** start the program from the Desktop or Start menu shortcut. **[CHECK]** which shortcuts the installer makes.
The set-up wizard opens by itself on the first run. Walk through its pages:
1. **Welcome.** "This takes about a minute and everything can be changed later in View, Settings." Mention the **Import settings from a file** button: "If you are moving from another PC, or reinstalling, import the settings file you exported earlier."
2. **Graphics.** The wizard looks at the PC's graphics and recommends a style. "Lightest" (drawn by the processor, works on every PC) or "Full quality" (drawn by the graphics card). Accept the recommended one.
3. **Radio.** Shows the network connections on the PC and a Connect button. "We will do this properly in episode 2. If the radio is on and plugged in you may already see a tick here. Click Next."
4. **You.** Callsign, grid square, band plan. Type a callsign (use a real example or M0ABC on screen), a grid square such as IO91, and choose the IARU region: Region 1 Europe/Africa, 2 the Americas, 3 Asia/Pacific. "These are used by the digital modes and the logbook, and the band plan is drawn on the spectrum. All optional."
5. **Audio.** Choose speakers or headphones and the microphone. "The Windows default devices are used if you do not choose. Changes apply the next time you connect."
6. **All set.** The checklist. Mention Help, Setup wizard to run it again, and the User Guide button.
**Voice:** keep each page to one or two sentences; show the choice being made.

### 5. Tour of the safety net (4:00 - 4:40)
**Screen:** File menu. Show **Export Settings** and **Import Settings**.
**Voice:** "One more thing before you start: File, Export Settings saves all your settings into one file, including your voice keyer clips. Keep a copy somewhere safe. Import Settings puts them back and saves your current settings first, so you can undo it."
**Screen:** Help menu: Getting started, Save diagnostic report, System information. "If something does not work, Save diagnostic report gives you a file to send when you ask for help."

### 6. Close (4:40 - 5:00)
**Screen:** the main window again.
**Voice:** "That is the program installed and set up. In the next video we connect the Hermes Lite 2 and make sure it is talking to the program. If this was useful, subscribe so you do not miss it."
**End card:** next video title, "Episode 2 - Connect your Hermes Lite 2".

## On-screen text and callouts
- 0:20 "Windows 10 (1809+) or Windows 11, 64-bit"
- 1:10 "Skip the large downloads for now"
- 2:30 "Run the wizard again: Help > Setup wizard"
- 4:00 "File > Export Settings = your backup"

## Chapters for the YouTube description
- 0:00 Intro
- 0:20 What you need
- 0:45 Running the installer
- 2:00 First launch and the set-up wizard
- 4:00 Backing up your settings and getting help
- 4:40 Next episode

## Description draft
Transmission One SDR is a free program (GPL v3 or later) for the Hermes Lite 2 software defined radio. In this first episode we install it and walk through the first-run set-up wizard. Next: connecting the radio.

## Things I could not check (look at these on screen first)
1. Whether Windows SmartScreen warns about the unsigned installer.
2. The exact wording and order of the installer's components and download pages, and what the Finish page offers.
3. Which shortcuts the installer creates.
4. The wizard's Graphics recommendation on your PC (it depends on the graphics card).
5. Whether the wizard's "Import settings" button behaves well when used from inside the wizard (it is new and untested).
