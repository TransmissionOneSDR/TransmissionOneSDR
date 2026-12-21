# Transmission One SDR Remote (Android)

A phone companion for Transmission One SDR: it connects to the desktop program's TCI server over Wi-Fi and lets you listen,
see the spectrum and DX spots, tune, and (when remote transmit is switched on at the PC) transmit.

**Finding and pairing (2026-10-09).** *Find PC* broadcasts a small UDP message (port 50002); the PC answers with its name, the
TCI port and whether a token is needed (never the token). *Pair* asks the PC for its token: the PC shows a box with the phone's
name and a 4-digit code the phone also shows, and only if the operator clicks Allow does it send the token back, to that phone
only. The token is stored encrypted with a key in the Android Keystore (`SecureStore.kt`), and the app reconnects by itself on
returning to the screen or when the network comes back (`autoConnect`, cleared by pressing Disconnect). Protocol: `Discovery.kt`
and `include/hl2/tci/tci_discovery.hpp`.

The Android package id (`com.nnsdr.remote`), its Gradle property names (`NNSDR_*`) and its saved-preferences name
are internal identifiers from the app's earlier name. They are deliberately unchanged: changing the package id would
make phones treat a new build as a different app. Everything the user sees (app name, notification title) says
"Transmission One SDR Remote".

Release signing comes from `~/.gradle/gradle.properties` (`NNSDR_STORE_FILE`, `NNSDR_STORE_PASSWORD`,
`NNSDR_KEY_ALIAS`, `NNSDR_KEY_PASSWORD`), never from this repository.

A prebuilt APK is not kept in the repository (it is a signed build product). Build it with Gradle
(`gradlew assembleRelease` from this folder, Android SDK required) and place it in `installer/phone/` if you want the
installer to bundle it.

## Tablet layout

On screens 600 dp wide or more (`smallestScreenWidthDp`) the app switches to a tablet layout after the desktop touch console's
Modern look: cards of big tiles on a 12-column grid that fills the screen (`TabletLayouts.kt`, `CellLayout.kt`), with three
ready-made layouts chosen in *Console menu*: Standard, Spectrum and Two receivers. The frequency can have RX1's spectrum behind it.
It rotates; portrait stacks the cards. Phones keep the single-column portrait layout. `TabletUi.kt` only builds views; connecting,
PTT and the transmit safety logic stay in `MainActivity` and `RadioClient`, shared with the phone layout. In tablet mode the client
streams both receivers' spectrum (`RadioClient.dualSpectrum`); audio and the controls follow the receiver chosen with RX1 / RX2.

Developer aids: `am start -n com.nnsdr.remote/.MainActivity --es layout phone|tablet` forces a layout, and
`tools/fake_tci_server.ps1` is a stand-in TCI server (synthetic RX1/RX2 spectrum, never accepts a transmit command) for
trying the app in an emulator such as BlueStacks without the radio program running.
