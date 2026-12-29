# MIDI check, 30 November 2026

All 170 actions. Software only: nothing was transmitted and no equipment was moved.

## What each check means
| Check | Covers | Does NOT show |
|---|---|---|
| Receiver test (automated, all actions) | MIDI bytes for a button, knob or wheel produce that action once, with the right value; letting go and learning do nothing; another channel, number or device does nothing | what T1 then does with it |
| Handler read (by eye, all actions) | the action is wired to the matching T1 control or function | that it was watched working in the running program |
| Equipment test | a real radio, amplifier, antenna switch, rotator or CT | not done here |

The main window's MIDI handler is not run by any automated test (it needs the whole program). A source check confirms every action has its own entry and that on/off actions click the real control.

## Fixed in this check
1. **Serious:** VFO favourite Recall, Store and Clear used the button's number without checking it. There are 18 favourites; MIDI allows up to 99. A number of 18 or more reached outside the list: memory corruption or a crash. Now refused.
2. Antenna Port Select (direct) sent the switch's toggle command even for the selected antenna (switching it off), and sent a wrong number as the last port. Now neither.
3. TUNE ends with a short fade that re-read the power controls. A MIDI knob could raise TUNE power while its box was locked, so the fade could start above the level on air. The fade now starts from the level actually keyed (this also covers the TX power slider being used as the TUNE source).
4. MIDI knobs, wheels, steps and on/off buttons could change greyed-out controls (including CTCSS outside FM, and the TX EQ and CFC switches while the Mic Wizard analysis locks them). On/off actions now click the real control. With the radio disconnected, MIDI can no longer flip a switch that is greyed out.
5. Mode and AGC numbers that do not exist are refused with a message.

## Known limits, not changed
- Knob actions that set a value through their own function (for example TX Power, Mic Gain, equaliser levels, RIT, mode and band knobs) can still change a greyed-out value, as before.
- Tuning, band, mode and favourite actions are not blocked by MIDI during transmit. Whether each on-screen control is blocked then was not compared.
- Copy VFO and Swap VFO set frequencies directly (see the lines below).
- PTT and TUNE are press-on, press-off. If the controller is unplugged while on air, use T1 to stop.
- Controller light feedback was not checked.
- The shipped CT map still has no working action on 6 m, Mute, Record and Play (Record could now use Receive Recording Start/Stop).
- MIDI does not cover every T1 feature (antenna tuner, FT8/FT4, logbook and others).

## Every action
Receiver = the automated receiver test passed. Equipment = needs testing on real equipment (use a dummy load for anything that can transmit).


### RX Tuning
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| VFO Tune Step | pass |  |  |
| RX Mode Select | pass |  |  |
| Band Select | pass |  |  |
| Tuning Step Select | pass |  |  |
| RIT On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RIT Offset | pass |  |  |
| Split On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Quick Split | pass |  |  |
| VFO Sync (RX1<->RX2) | pass |  |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| AGC Mode Select | pass |  |  |
| RX Filter Width | pass | Limit: knob stops at 10 kHz; the on-screen box goes to 20 kHz |  |
| Squelch On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Squelch Threshold | pass |  |  |
| Noise Blanker 1 On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Noise Blanker 2 On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Noise Reduction On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Step Attenuator On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Step Attenuator Level | pass |  |  |
| Add Notch At Cursor | pass |  |  |
| Delete Selected Notch | pass |  |  |
| Manual Notch Filter On/Off | pass | FIXED: could change a greyed-out (locked) control |  |

### Volume
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX1 Volume | pass |  |  |
| RX2 Volume | pass |  |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| PTT On/Off | pass |  | **needed** |
| TUNE On/Off | pass | FIXED: a TUNE power raised during TUNE could step the power up as TUNE ended | **needed** |
| TX Power | pass |  |  |
| TX Mode Select | pass |  |  |

### TX Chain
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Mic Gain | pass |  |  |
| Leveler On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Leveler Top | pass |  |  |
| Compressor On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Compressor Gain | pass |  |  |
| Phase Rotator On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| CFC On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| DEXP On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| PureSignal On/Off | pass | FIXED: could change a greyed-out (locked) control | **needed** |

### Memory
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Recall VFO Favorite | pass | FIXED: bad favourite number could corrupt memory or crash T1; Limit: also works during transmit (the HUD favourites list refuses then) |  |

### Hardware
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Antenna Switch Connect | pass |  | **needed** |
| Amplifier Connect | pass |  | **needed** |

### RX Tuning
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| AGC On/Off (Off<->Medium) | pass |  |  |
| Band Step Up | pass |  |  |
| Band Step Down | pass |  |  |
| Mode Step Up | pass |  |  |
| Mode Step Down | pass |  |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Filter Width Step Narrow | pass |  |  |
| Filter Width Step Wide | pass |  |  |
| RX Filter Width (wheel) | pass |  |  |

### RX Tuning
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RIT Offset (wheel) | pass |  |  |
| RX2 VFO Tune Step | pass |  |  |
| Copy VFO A Freq to B | pass | Limit: sets the frequency directly: skips VFO Sync and the maximum-frequency limit |  |
| Copy VFO B Freq to A | pass | Limit: sets the frequency directly: skips VFO Sync and the maximum-frequency limit (transmit filters do follow) |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| VOX On/Off | pass | FIXED: could change a greyed-out (locked) control | **needed** |

### Hardware
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Radio Connect/Disconnect | pass |  | **needed** |

### RX Tuning
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX Mode Select (direct) | pass | FIXED: a number that does not exist picked the nearest one |  |
| Band Select (direct) | pass |  |  |
| AGC Mode Select (direct) | pass | FIXED: a number that does not exist picked the nearest one |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Spectral Noise Blanker On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Auto Notch Filter On/Off | pass | FIXED: could change a greyed-out (locked) control |  |

### TX Chain
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| ALC Decay | pass |  |  |
| ALC Max Gain | pass |  |  |
| ALC Attack | pass |  |  |
| ALC Hang | pass |  |  |
| VOX Threshold | pass |  |  |
| VOX Hang Delay | pass |  |  |
| TX Bandpass Window | pass |  |  |
| TX EQ On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| TX EQ Preamp | pass |  |  |
| TX EQ Band Gain | pass |  |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX EQ On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX EQ Preamp | pass |  |  |
| RX EQ Band Gain | pass |  |  |
| Binaural On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Multi-Peak Filter On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Multi-Peak Mark Freq | pass |  |  |
| Multi-Peak Space Freq | pass |  |  |
| Multi-Peak Bandwidth | pass |  |  |
| Multi-Peak CW APF Mode On/Off | pass | FIXED: could change a greyed-out (locked) control |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| CTCSS Encode On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| CTCSS Encode Tone | pass |  |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| CTCSS Decode On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| CTCSS Decode Tone | pass |  |  |
| FM Squelch On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| FM Squelch Threshold | pass |  |  |

### Hardware
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Antenna Port Select (direct) | pass | FIXED: could switch the selected antenna off, or pick the last one for a wrong number | **needed** |
| Amplifier Band Select (direct) | pass |  | **needed** |

### Memory
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Store VFO Favorite | pass | FIXED: bad favourite number could corrupt memory or crash T1 |  |
| Clear VFO Favorite | pass | FIXED: bad favourite number could corrupt memory or crash T1 |  |

### Display
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX1 Spectrum Zoom | pass |  |  |
| RX2 Spectrum Zoom | pass |  |  |

### RX Tuning
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RIT Clear | pass |  |  |
| Swap VFO A and B | pass | Limit: sets VFO B directly: same limits as Copy VFO |  |
| Tuning Step Up | pass | FIXED: could change a greyed-out (locked) control |  |
| Tuning Step Down | pass | FIXED: could change a greyed-out (locked) control |  |
| VFO A Up 100 kHz | pass |  |  |
| VFO A Down 100 kHz | pass |  |  |
| VFO B Up 100 kHz | pass |  |  |
| VFO B Down 100 kHz | pass |  |  |

### RX2
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX2 On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Band Up | pass |  |  |
| RX2 Band Down | pass |  |  |
| RX2 Band Select (direct) | pass |  |  |
| RX2 Mode Next | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Mode Previous | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Mode Select (direct) | pass | FIXED: a number that does not exist picked the nearest one |  |
| RX2 Filter Wider | pass |  |  |
| RX2 Filter Narrower | pass |  |  |
| RX2 AGC Mode Up | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 AGC Mode Down | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Noise Reduction On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Noise Reduction 2 On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Spectral Noise Blanker On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Auto Notch On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Squelch On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Auto AGC On/Off | pass | FIXED: could change a greyed-out (locked) control |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Noise Reduction 2 On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Neural Noise Reduction On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Auto AGC On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| AGC Mode Up | pass | FIXED: could change a greyed-out (locked) control |  |
| AGC Mode Down | pass | FIXED: could change a greyed-out (locked) control |  |

### Display
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Spectrum Zoom In | pass | FIXED: could change a greyed-out (locked) control |  |
| Spectrum Zoom Out | pass | FIXED: could change a greyed-out (locked) control |  |
| Spectrum Pan Centre | pass | FIXED: could change a greyed-out (locked) control |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| TX Monitor On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| Two-Tone Test On/Off (transmits) | pass | FIXED: could change a greyed-out (locked) control | **needed** |

### Audio
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| VAC On/Off | pass | FIXED: could change a greyed-out (locked) control |  |
| VAC 2 On/Off | pass | FIXED: could change a greyed-out (locked) control |  |

### MIDI
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| More Wheel Movement per Tuning Step | pass |  |  |
| Less Wheel Movement per Tuning Step | pass |  |  |
| VFO Wheel Sensitivity High/Low | pass |  |  |
| Swap VFO Wheels (A/B) | pass |  |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Filter Shift | pass | FIXED: could change a greyed-out (locked) control |  |
| AGC Level | pass | FIXED: could change a greyed-out (locked) control |  |

### RX2
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX2 AGC Level | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 AGC Mode | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Squelch Level | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Stereo Balance | pass | FIXED: could change a greyed-out (locked) control |  |

### Display
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Spectrum Pan | pass | FIXED: could change a greyed-out (locked) control |  |

### TX Chain
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| DEXP Threshold | pass | FIXED: could change a greyed-out (locked) control |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| TX Monitor Level | pass | FIXED: could change a greyed-out (locked) control |  |
| TUNE Power | pass | FIXED: could change a greyed-out (locked) control |  |
| CW Send Speed | pass | FIXED: could change a greyed-out (locked) control |  |

### Audio
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| VAC RX Gain | pass | FIXED: could change a greyed-out (locked) control |  |
| VAC TX Gain | pass | FIXED: could change a greyed-out (locked) control |  |
| VAC 2 RX Gain | pass | FIXED: could change a greyed-out (locked) control |  |
| VAC 2 TX Gain | pass | FIXED: could change a greyed-out (locked) control |  |

### Volume
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX1 Volume (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |
| RX2 Volume (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| TX Power (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |

### AGC/Filter
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| AGC Level (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |

### RX2
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| RX2 AGC Level (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |

### Display
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Spectrum Zoom (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |
| Spectrum Pan (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |

### PTT/TX
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| CW Send Speed (wheel) | pass | FIXED: could change a greyed-out (locked) control |  |

### Hardware
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Amplifier Operate/Standby | pass |  | **needed** |
| Amplifier Gain Select (direct) | pass |  | **needed** |
| Amplifier Band Up | pass |  | **needed** |
| Amplifier Band Down | pass |  | **needed** |
| Amplifier Clear Alarms | pass |  | **needed** |
| Antenna Switch Auto/Manual | pass |  | **needed** |
| Antenna Next | pass |  | **needed** |
| Antenna Previous | pass |  | **needed** |

### Rotator
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Rotator Stop | pass |  | **needed** |
| Rotator Turn Right (step) | pass |  | **needed** |
| Rotator Turn Left (step) | pass |  | **needed** |
| Rotator Go to Heading (preset) | pass |  | **needed** |

### Recording
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Receive Recording Start/Stop | pass |  |  |
| Instant Replay | pass |  |  |
| Instant Replay Stop | pass |  |  |

### Voice Keyer
| Action | Receiver | Fixed / note | Equipment |
|---|---|---|---|
| Voice Keyer Play Clip (transmits) | pass |  | **needed** |
| Voice Keyer Stop | pass |  | **needed** |

## Later: MIDI 1.0 tidy-up
- Controller numbers 120-127 (MIDI Channel Mode messages) are now ignored and cannot be learned or mapped. A controller that
  used them as buttons would stop working; neither the shipped map nor the Desktop export does.
- Controller light strings: Program Change and Channel Pressure are now sent as two bytes. Not tried on hardware.
- 31 MIDI and CT set-up tests passed. Widget tests and the full main suite not rerun for this. Not committed.
