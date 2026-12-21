#include "whats_new.hpp"

#include <vector>

namespace hl2::gui {

const std::vector<WhatsNewEntry>& WhatsNewHistory() {
    static const std::vector<WhatsNewEntry> kHistory = {
        {4,
         "Digital modes set the receiver filter",
         {
             "While <b>FT8, FT4, WSPR, JT9, JT65, RTTY, PSK or SSTV</b> is on, the receiver it listens to now gets a filter wide enough to include all of that mode's audio (3000 Hz for the FT8 family, so the whole 200 to 3000 Hz is inside; the old 2.7 kHz voice width stopped at 2750 Hz). Its noise reduction, notches and equaliser are switched off, the receiver goes to <b>DIGU</b> (unless it is already in DIGU or DIGL), and everything is put back when the last decoder is switched off. It works on RX2 too, and again at start-up for decoders that were left on.",
         }},
        {3,
         "New digital modes, pictures and tools",
         {
             "<b>SSTV</b> (Settings &gt; Digital Services &gt; SSTV): receive and send slow-scan pictures in 13 modes (Martin, Scottie, Robot 36/72, PD50 to PD290). A band selector tunes the SSTV calling frequencies (Europe or America), the sideband follows the band, and a <b>scan</b> steps through the bands you tick. A new <b>SSTV picture HUD</b> shows the picture as it arrives.",
             "<b>RTTY, PSK31 / 63 / 125 / 250 / 500 and QPSK31</b> (Settings &gt; Digital Services &gt; RTTY / PSK): decode into Digital Decodes and transmit, with <b>live typing</b> and six <b>macros</b> on Alt+F1 to Alt+F6. Choose <b>RX1 or RX2</b> for the decoders and let the program set that receiver up (DIGU, noise reduction and notches off, 3 kHz filter) and put it back afterwards.",
             "<b>Multi-slice</b>: up to three extra receivers on RX1's spectrum (View &gt; Slices). <b>JT9 and JT65</b> decoders. <b>CW skimmer</b> window. <b>I/Q recording and playback</b> (File menu). <b>Hamlib rigctl</b> on the TCP CAT port for WSJT-X, JS8Call, fldigi and others.",
             "New <b>HUD items</b>: Voice Keyer, Beacon Monitor, FreeDV Reporter list, QSL cards, SSTV picture and Live map (with a full-screen tab); <b>Free on desktop</b> places a HUD on a second monitor. <b>Hide All HUDs</b> (Ctrl+Shift+H) and <b>Undo HUD change</b> (Ctrl+Alt+Z).",
             "<b>Reminders and Events</b> (shortwave watches, contests, your own events) with <b>scheduled recordings</b> of RX1 or RX2; <b>ClusterDX</b> upload and spots; <b>QSL cards</b> viewer; <b>PSK Reporter</b> map; shortwave broadcast stations on the spectrum.",
             "<b>4K, 120 Hz and Windows scaling</b>: windows follow the display set-up. The spectrum background gradient is now <b>dithered</b>, so colour banding is gone.",
             "<b>Go Live</b> streams the program and its audio to YouTube. A <b>Feature Summary</b> PDF lists everything the program does (Start Menu).",
         }},
        {2,
         "HUD and graphics",
         {
             "<b>HUD band and mode buttons</b>, <b>graphic EQ</b> (RX1, RX2, TX) and live <b>lists</b> (Digital Decodes, VFO Favorites, DX spots): add them in Settings &gt; Display &gt; Custom Meters (Edit layout on). See-through like the meters, with your own rows and columns.",
             "Hold <b>Ctrl</b> and drag any HUD item to reorder it, move it to another HUD or float it on its own; <b>Lock items</b> and <b>Link</b> (per HUD group) keep HUDs together. The RX1/RX2 band and mode rows disappear while a HUD shows the same buttons, and AF and Tuning Step now sit on the main top bar.",
             "The program now <b>uses your graphics card by default</b> on a computer with a dedicated GPU (it draws the spectrum and waterfall at 60 frames a second the first time it starts there); change it any time in Settings &gt; Display.",
             "The RX audio level meter now follows the AF volume; HUD meter titles are no longer cut short; the menu bar is shorter.",
         }},
        {1,
         "Latest additions",
         {
             "<b>Where I'm Heard</b> (View menu, Spots and Propagation): asks PSK Reporter where your signal was received, with a map, a table and your farthest contact.",
             "<b>Beacon Monitor</b> (View menu, Spots and Propagation): follows the NCDXF beacon schedule and can listen on RX1 or RX2 to tell you which bands are open, with a map of the beacons heard.",
             "<b>CW decoder and CW transmit</b>: decoded Morse in the receive window, and a CW sender with a stop button and safety timeouts (CW transmit is untested on air).",
             "<b>Live Translation captions</b> over the waterfall, and suggested <b>HUD</b> meter groups with S-unit signal meters.",
             "<b>Log upload</b> (Settings &gt; Digital Services &gt; FT8): new contacts can go to QRZ Logbook, Club Log, eQSL and LoTW (through ARRL's TrustedQSL). All off until you switch them on.",
             "<b>Apache Labs ANAN and TRX Duo</b>: Settings &gt; Radio Options &gt; Radio type offers ANAN / TRX Duo (Protocol 2), ANAN (Protocol 1, receive only) and Brick 2 SDR. Transmit on Protocol 2 radios is for TESTING and is off until you allow it. A Radio model list sets the power-meter figures.",
             "Settings pages now scroll, and the floating panels remember where you left them.",
         }},
    };
    return kHistory;
}

int LatestWhatsNewRevision() {
    int latest = 0;
    for (const auto& e : WhatsNewHistory()) latest = e.revision > latest ? e.revision : latest;
    return latest;
}

std::optional<int> WhatsNewSince(int seenRevision, bool firstRunCompleted, int latestRevision) {
    if (latestRevision <= 0 || seenRevision >= latestRevision) return std::nullopt;
    if (seenRevision <= 0 && !firstRunCompleted) return std::nullopt;   // a fresh install: the set-up wizard is its welcome
    return seenRevision < 0 ? 0 : seenRevision;
}

QString WhatsNewHtml(int sinceRevision) {
    QString html = "<h3>What's new</h3>";
    const auto& history = WhatsNewHistory();
    for (auto it = history.begin(); it != history.end(); ++it) {   // the list is kept newest first
        if (it->revision <= sinceRevision) continue;
        html += "<p><b>" + it->title + "</b></p><ul>";
        for (const QString& item : it->items) html += "<li>" + item + "</li>";
        html += "</ul>";
    }
    return html;
}

} // namespace hl2::gui
