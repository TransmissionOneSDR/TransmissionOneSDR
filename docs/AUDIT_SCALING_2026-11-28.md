# Screen scaling audit, 28 November 2026

Done by reading and searching the code. The app was not opened. A 1080p screen has about 1920x1080 units at 100 %, 1280x720 at
150 % and 960x540 at 200 % (less the taskbar).

## How scaling works here
Windows scaling enlarges text and controls together (Qt does this), so a fixed size does not by itself clip text when only the Windows
scale changes. What can go wrong: a window needing more room than the smaller screen has, pictures drawn at the wrong pixel size, and
saved positions.

## Fixed
1. Settings required at least 1150 units of width: too wide for 1080p at 175 % and 200 %. The minimum now follows the screen and the
   pages scroll.
2. Beacon map background was drawn below screen resolution (soft above 100 %). Now drawn in screen pixels.
3. The new PureSignal panel and graphs (done before the audit): size from the text, panel scrolls and fits the screen.

## Checked, nothing found to fix
- The OpenGL spectrum, 3D waterfall and 3D globe views use the screen's pixel ratio. The coverage map and logo caches do too.
- The window capture used for streaming works in the pixel sizes Windows reports.
- Ordinary windows are refitted when the scale or monitor changes (window_placement.hpp).
- HUDs on a spectrum: position saved as a share of the spectrum and re-applied continuously, so they follow it at any scale.
  (This corrects an earlier answer that HUDs are not repositioned.)

## Not changed: your decision
- A HUD placed by screen position keeps the same numbers after a scale change, so it can land in a different spot. If no screen shows
  that spot it goes back onto the spectrum.
- A HUD's size is not limited to the screen or the spectrum: a large HUD can overhang at 200 %.

## Not verified before the running check below
- Whether any window's contents need more room than 960x500 units (200 % on 1080p). Windows taller or wider than that by default
  include Logbook, Translation, CFC curve, Beacon monitor, Statistics, maps, RX windows and the main window. They are shrunk to the
  screen unless their contents will not go that small; only measuring the running app can tell.
- The main window's top bar is a long row of controls and is the most likely not to fit at 200 %.
- The first-run wizard's minimum (640x480) fits 960x500 only just; at 250 % it would not.
- Blur, overlap or clipping seen only on screen, HUDs at each scale, monitors with different scales, and the two fixes above.
- Windows' separate "Text size" accessibility setting was not examined.

## Running check, same day (user approved)
Dev build started with --no-autoconnect (no radio or station equipment connected) and the window-opening check
(HL2_TOOLTIP_AUDIT=<file>, which now also writes <file>.sizes.txt: the least size of every open window and tab page). One
ClusterDX pop-up had to be closed by hand; the app then closed normally. Least sizes do not change with the Windows scale.
It ran with the settings copy my shell sees, which may differ from the user's: which rows and panels are shown changes the sizes.

Room on a 1080p screen, about: 100 % 1920x1040, 150 % 1280x680, 175 % 1097x580, 200 % 960x500 (title bar comes out of this).

| Window | Least width x height | Does not fit 1080p at |
|---|---|---|
| Main window | 1945 x 86 | any scale (25 too wide even at 100 %) |
| RX1 | 1850 x 350 | 150 % and up |
| RX2 | 1808 x 350 | 150 % and up |
| Touch Console | 969 x 2583 | any scale (height, as measured; not looked into) |
| Logbook | 1587 x 952 | 150 % and up |
| TX Meters | 4 x 634 | 175 % and up |
| Go Live | 504 x 642 | 175 % and up |
| Slices | 544 x 555 | 200 % (175 % is borderline) |
| Beacon Monitor | 424 x 522 | 200 % |

Settings (now 920 wide on a 960 screen) and the PureSignal panel fit. The other windows opened by the check were within 960x470.
HUDs were not covered by this check.
Not changed: making the windows above fit means re-arranging layouts the user has tuned, so it waits for their decision.

## Minimum supported screen: 2560 x 1440 (user, 28 November)
This replaces the 1080p comparison above. Room, about (before the title bar): 100 % 2560x1400, 125 % 2048x1120, 150 % 1707x910.

| Scale | Windows too big (from the measured least sizes) |
|---|---|
| 100 % and 125 % | Touch Console only (969 x 2583) |
| 150 % | Touch Console, Main window (1945 wide), RX1 (1850), RX2 (1808), Logbook (952 high) |

Which scales must work at this size is not yet decided. At 175 % and 200 % more would need checking against the table above.

Update, later the same day: the Touch Console is fixed; its least size is now 960 x 680, so at 100 % and 125 % on 2560 x 1440 none of
the measured windows is too big.
