# Rotator models: what each one needs

Written 2026-12-28. Set up in T1 under Settings > Connections > Hardware > Rotator.

T1 talks to the **control box**, not the motor. Look for the name on the box in your shack, or on the computer interface added to it.

**How sure:** *Maker* = read in the maker's manual. *Hamlib* = the settings Hamlib's driver uses (read in its source). *Reported* = a search result or second-hand summary, not read in full. None of these has been tried with T1 on a real rotator.

All serial links below are 8 data bits, no parity, 1 stop bit unless noted. T1's Baud box offers 4800 and 9600 only.

## Direct from T1 (serial or USB)

| Control box | T1 "Type" | Baud | Cable / connection | Box setting | How sure |
|---|---|---|---|---|---|
| Yaesu GS-232B (G-800DXA, G-1000DXA, G-2800DXA) | Yaesu GS-232 | 4800 or 9600 | Straight (not null-modem) RS-232, 9-pin; USB-to-serial adapter if the PC has no serial port | Press Enter from a terminal within 15 s of switch-on to set its baud | Reported (Yaesu manual) |
| Yaesu GS-232A | Yaesu GS-232 | 4800 or 9600 | RS-232 | Baud set by DIP switches | Reported |
| microHAM ARCO | Yaesu GS-232 or DCU-1 | USB: either. RS-232: match the box | USB (no driver needed) or RS-232 | Set "USB control protocol" or "RS232 control protocol" to Yaesu or DCU-1 | Maker |
| Hy-Gain DCU-2, DCU-3 | Hy-Gain DCU-1 (see warning) | 4800 | USB (FTDI driver) or straight RS-232; a jumper inside the DCU-2 picks which | None | Maker |
| Idiom Press Rotor-EZ, RotorCard | Hy-Gain DCU-1 / Rotor-EZ | 4800 | RS-232 | None known | Hamlib |
| Green Heron RT-21 | Hy-Gain DCU-1 | 4800 | USB (appears as a COM port) or RS-232 | DCU-1 protocol | Reported |
| DF9GR ERC (Easy-Rotor-Control) | Hy-Gain DCU-1 | 4800 | COM port | DCU protocol | Hamlib |
| K3NG Arduino controller | Yaesu GS-232 | 9600 | USB | GS-232A or B emulation | Reported |
| EA4TX ARS-USB | Yaesu GS-232 | not confirmed, try 9600 then 4800 | USB (COM port) | GS-232A | Reported |

### Warning: Hy-Gain DCU-2 and DCU-3

Their manuals list only two computer commands: set the bearing (`AP1xxx;`) and go (`AM1;`). They say the box **cannot send its heading back**. So in T1:

- the dial will not show where the antenna is;
- **do not rely on Stop** or the hold-to-turn buttons: hold-to-turn sends the rotator towards the end of its travel, and the box may ignore the stop. Keep a hand on the box.

T1's Stop now sends both `;` and `AS1;` (the one Hamlib uses). Neither is in the manuals read, so this needs trying on a real box.

## Through another program

Use these when the box's speed or language is not one T1 speaks.

### Hamlib rotctld (T1 Type: Hamlib rotctld, address `127.0.0.1`, port 4533)

Start rotctld first, for example (change COM5 to your port):

```powershell
rotctld -m 901 -r COM5 -s 600
```

| Control box | `-m` | `-s` (baud) | How sure |
|---|---|---|---|
| SPID Rot1Prog | run `rotctld -l` | 1200 | Hamlib |
| SPID Rot2Prog (RAS, RAK and others) | 901 | 600 | Hamlib |
| SPID MD-01 / MD-02 | 903 | match the box | Hamlib |
| M2 RC2800 | 1001 | 9600 | Hamlib |
| Prosistel | 1701 (azimuth) | 9600 | Hamlib |
| Yaesu GS-232B | 603 | match the box | Hamlib |
| Rotor-EZ | 401 | 4800 | Hamlib |
| Hy-Gain DCU-1 | 403 | 4800 | Hamlib |
| DF9GR ERC | 404 | 4800 | Hamlib |

The numbers are worked out from Hamlib 4.7's numbering rule. Check them on your PC with `rotctld -l`.

SPID boxes can also be set to imitate a Yaesu GS-232 (reported). Then T1 can drive them directly, if the box's baud can be set to 4800 or 9600.

## Not confirmed

- **Create RC5 series:** appears to need a computer interface board. Check the Create manual for which.
- **Yaesu G-450A and other boxes without a computer socket:** they need an interface fitted or added. Check the back of the box.
- **Easycomm II:** T1's type for home-built and satellite controllers; use the baud the controller's maker states.

## Sources

- [Hy-Gain DCU-2 manual](https://cdn.shopify.com/s/files/1/0289/7782/3843/files/DCU-2.pdf), [DCU-3 manual](https://cdn.shopify.com/s/files/1/0289/7782/3843/files/DCU-3.pdf)
- [microHAM ARCO manual](https://www.wimo.com/media/akeneo_connector/media_files/A/R/ARCO_MANUAL_V3.1.2022_EN_b87c.pdf)
- [Yaesu GS-232B manual copy](https://manuals.plus/m/f17be1a153aeb3341498bebd1a04128a8af1e6c20be3ab3f67196e019f920364), [GS-232A](https://www.yaesu.com/Files/4CB6273C-1018-01AF-FA4D504B591F641A/GS232A.pdf)
- [Green Heron RT-21 manual](https://www.greenheronengineering.com/wp-content/uploads/2019/04/RT-21_Manual_current.pdf)
- Hamlib: [rotator list](https://hamlib.sourceforge.net/manuals/4.7/group__rotlist.html), [rotorez.c](https://raw.githubusercontent.com/Hamlib/Hamlib/master/rotators/rotorez/rotorez.c), [spid.c](https://sources.debian.org/src/hamlib/4.6.5-5/rotators/spid/spid.c), [rc2800.c](https://raw.githubusercontent.com/Hamlib/Hamlib/master/rotators/m2/rc2800.c), [prosistel.c](https://raw.githubusercontent.com/Hamlib/Hamlib/master/rotators/prosistel/prosistel.c), [gs232b.c](https://raw.githubusercontent.com/Hamlib/Hamlib/master/rotators/gs232a/gs232b.c)
