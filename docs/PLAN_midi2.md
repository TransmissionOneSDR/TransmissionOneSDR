# Plan: MIDI 2.0 in Transmission One SDR

Written 30 November 2026. A plan only: nothing in the program has been changed.

## What "works with the Loupedeck CT" means
- **Works:** yes, expected. Windows MIDI Services carries every device, old or new, to a MIDI 2.0 app in the new message
  packet format (UMP), so a CT that sends MIDI 1.0 still reaches a MIDI 2.0 app.
- **Finer control:** only if the CT itself sends MIDI 2.0 messages. Microsoft says its new API does not turn MIDI 1.0
  messages into MIDI 2.0 ones, so a MIDI 1.0 control keeps its 0 to 127 range.

## What was checked
| Check | Result |
|---|---|
| This PC | Windows 11 build 26300.10075; the Windows MIDI service is running |
| New API (`Windows.Devices.Midi2`) in this Windows | Not present in System32 |
| How Windows drives the CT | `usbaudio` (`wdma_usb.inf`). A sign it is being used as MIDI 1.0, **not proof** of what the device can do |
| Your CT profile | Uses the Loupedeck MIDI 1.0-style actions (values 0 to 127) |
| Logitech MIDI 2.0 support | Nothing found either way in a web search |
| Microsoft's developer kit | **Preview, not final.** API package `Windows.Devices.Midi2` 0.99.92-preview.11 (surface locked). Needs Windows 11 25H2 or later, 64-bit |
| Old MIDI programs | Keep working (the old Windows MIDI interfaces now go through the new service, at MIDI 1.0 level) |

T1 today: RtMidi (old Windows interface). It reads 3-byte messages: Control Change and Note (Pitch Bend only for the PL-1),
values 0 to 127.

## Stage 0 result (30 November 2026): the CT declares MIDI 1.0 only
Read straight from the CT over USB (its own descriptors, all 154 bytes; nothing installed or changed):
- Vendor 0x2EC2, product 0x0007. One MIDI streaming interface (interface 3), with only alternate setting 0.
- That interface declares **MIDI streaming version 1.00**.
- A USB MIDI 2.0 device offers a second alternate setting declaring version 2.00. The CT offers none.

So, with the firmware on this CT today, it sends MIDI 1.0 over this interface, and MIDI 2.0 in T1 would give this CT no finer
control. A later firmware update could change this: run the check again after one. The steps below for Microsoft's preview
tools are no longer needed to answer this question.
## Stages
Each stage ends with something that can be checked. MIDI 1.0 keeps working at every stage.

### Stage 0: find out what the CT sends (decides how much is worth doing)
1. With your OK, download and install Microsoft's preview **MIDI tools** from its official GitHub page. It is preview
   software; check its notes first, and how to remove it. Do this when off air, as it touches the PC's MIDI setup.
2. List the CT's MIDI endpoint and record whether it says it is a MIDI 2.0 device.
3. Watch the messages while pressing a button and turning a knob: MIDI 1.0 kind or MIDI 2.0 kind?
4. Look in the Loupedeck software's MIDI settings for any MIDI 2.0 choice, and ask Logitech if unclear.

**Decision after stage 0**
- CT sends MIDI 2.0: carry on, aiming at finer knobs.
- CT sends MIDI 1.0: the CT gains no precision. Carry on only if you want T1 ready for other MIDI 2.0 controllers.

Whether the preview tools can show all of this on this PC without the new API in Windows is not yet confirmed.

### Stage 1: separate "how messages arrive" from "what they do"
- Add a small interface in the MIDI library: list devices, open, close, send lights, deliver a message.
- Move today's RtMidi code behind it. No behaviour change.
- Check: all present MIDI tests pass unchanged; the CT behaves as before.

### Stage 2: one internal message form
- Carry values at high precision, remembering whether the source was 7-bit or MIDI 2.0.
- A 7-bit source must give **exactly** today's results (127 = full; wheel values read as now).
- MIDI 2.0: high-precision knobs, 16-bit note strength (buttons only need pressed or not), the 16 "groups", and relative
  controller messages for wheels where a device uses them.
- Saved button maps: add "group", defaulting to the first. Old maps load unchanged. `.m2c` files stay MIDI 1.0 style.
- New message reading is pure code with its own tests, including short, damaged and unknown packets.

### Stage 3: the MIDI 2.0 connection
- Add Windows MIDI Services behind a build switch, **off by default** (C++/WinRT 3.x and the preview package).
- At start, use it only if Windows has what is needed; otherwise use RtMidi. Older PCs must still start and work.
- **Never open one device through both connections**: every press would act twice (PTT or TUNE would switch on and off).
- Unplugging, replugging and a restart of the Loupedeck software must recover or say clearly that they have not.

### Stage 4: screens and guides
- MIDI setup shows each controller's connection (MIDI 1.0 or 2.0); learning works for both; tooltips updated.
- Update the two MIDI PDFs.

### Stage 5: testing
- Without hardware: Microsoft's loopback devices or a test app that sends MIDI 2.0 packets.
- With the CT: every Station page button behaves as before, once per press.
- Safety: learning still triggers nothing; amplifier, antenna and voice keyer transmit locks unchanged; PTT and TUNE tested
  into a dummy load; unplug during transmit and check what happens before and after the change.
- A real MIDI 2.0 controller (or a CT proven to send 2.0) is needed to confirm finer control.

### Stage 6: putting it in an installer
- **Recommended: keep it out of installers while Microsoft's API is a preview.** Microsoft's preview terms allow
  redistribution only with conditions: removing the bundled files once Windows has them, telling users preview parts are
  used, not using the bundled file where Windows has its own, and not shipping it to Windows older than 11 25H2. Read the
  current terms before deciding.
- When Windows includes the finished API, turn the build switch on and test again on a PC without developer tools.

## Risks
- The preview may change in delivery or behaviour. Microsoft had aimed to put the API into Windows around late November
  2026; no release saying it has arrived was found, and this PC does not have it.
- A change to how MIDI arrives can affect controls that transmit. Stage 1 and the "one connection per device" rule are there
  to limit that.
- Benefit may be none for the CT (see stage 0).

## Sources (read 30 November 2026, through a summarising web reader)
- https://github.com/microsoft/MIDI/releases
- https://microsoft.github.io/MIDI/sdk-overview/
- https://microsoft.github.io/MIDI/kb/minimum-requirements/
- https://microsoft.github.io/MIDI/kb/data-translation/
- https://microsoft.github.io/MIDI/kb/api-back-compat/

## Status
SHELVED by the user on 30 November 2026: T1 stays on MIDI 1.0. Look again if the CT gets MIDI 2.0 firmware or a MIDI 2.0
controller is used.
