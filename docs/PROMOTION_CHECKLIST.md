# Making Transmission One SDR easy to find on the internet

Written 2026-10-22. Nothing here is published for you: these are the steps (and the files already prepared) for when the repository goes public.
Do `docs/PUBLISH_CHECKLIST.md` (licences, private data) first.

## What is already prepared in the repository
- `README.md` - keyword-rich first paragraph, feature list, supported radios, screenshots, download and install notes (GitHub shows this first, and search engines index it).
- `site/` - a one-page website (`index.html`) with a title, description, keywords, Open Graph / Twitter cards for nice link previews, schema.org
  `SoftwareApplication` data, a sitemap and robots file, screenshots and the two PDF guides.
- `.github/workflows/pages.yml` - publishes `site/` as the project's GitHub Pages website.
- `site/img/og-image.png` - the 1200x630 picture shown when the link is shared on social media or in chat.

## Steps when you publish
1. **Create the public repository** (use `public-export-tools/make_public_export.sh`, which builds a clean single-commit copy; `site/` and
   `.github/` are included because they are tracked).
2. **Fill in the address.** In `site/index.html`, `site/hermes-lite-2-software.html`, `site/sitemap.xml` and `site/robots.txt` replace every `OWNER` / `REPO` with your GitHub account
   and repository name (search for `OWNER`; there are about a dozen). The site address will be `https://OWNER.github.io/REPO/`.
3. **Turn the website on:** repository Settings > Pages > Source: "GitHub Actions". Push; the workflow publishes the site.
4. **Repository details (the About box on the repo page):**
   - Description: `Free open-source Windows SDR software for the Hermes Lite 2: dual receivers, spectrum/waterfall, FT8/WSPR/FreeDV, live translation, DX cluster.`
   - Website: the Pages address.
   - Topics (these are what GitHub search and "explore" use): `hermes-lite-2`, `sdr`, `software-defined-radio`, `ham-radio`, `amateur-radio`, `hf`,
     `openhpsdr`, `wdsp`, `ft8`, `wspr`, `freedv`, `dx-cluster`, `tci`, `qt6`, `cpp23`, `windows`.
   - Social preview image (Settings > General > Social preview): upload `site/img/og-image.png`.
5. **Make a Release** with the installer attached (Releases > Draft a new release, tag `v0.1.0`). Write a short description: what it is, the
   radios it supports, what is experimental (Protocol 2 radios, receive only), the Windows version needed. People look for the Download button first.
   Tick "Set as the latest release" so the "Download for Windows" link on the website works.
6. **Tell Google:** add the site in Google Search Console (a free account) and submit `sitemap.xml`; do the same in Bing Webmaster Tools. New
   sites are otherwise found slowly.
7. **Add a few real screenshots** to `site/img/` and the README over time (spectrum with the 3D terrain, the DX cluster map, the TX wizard,
   the new Where I'm Heard map). Pictures are what people click on. Keep file sizes small (under 500 kB each).

## Where to get it listed, reviewed and talked about
Researched 2026-10-22. Everything below needs you (an account or your name on a post): I cannot post for you. Check each place's own rules first.

**Verified routes**
- **Hermes-Lite community (Google Group "hermes-lite")** - where HL2 owners ask which software to use (the HL2 pages and wiki link to it). A short, honest
  announcement post when the release exists is the single most relevant place. (The older note about groups.io was wrong: the HL2 list is on Google Groups.)
- **rtl-sdr.com blog** - a widely read SDR news blog that covers new SDR software. Send a story tip through its contact form:
  https://www.rtl-sdr.com/submit-a-storycontact/ . It also keeps "The BIG List of RTL-SDR Supported Software"; suggestions for missing programs go in the
  comments at the bottom of that page. (It is mainly about RTL-SDR dongles, so lead with the "free open-source SDR software" angle and the screenshots.)
- **eHam.net reviews** - product reviews on eHam are written by users, so the way to get listed is to have users who tried it leave a review once you have a few.
- **r/amateurradio, QRZ.com forums** - lead with what it does and a screenshot, not "look what I made"; say plainly what is experimental.

**Worth trying (not verified by me)**
- Ham-radio software directories (DXZone and similar), SWLing Post tips, the OpenHPSDR / Apache Labs community (once a real ANAN or TRX Duo owner has tried the
  Protocol 2 mode), a YouTube quick-start series with the site and release link in the description.

**Search-friendly pages already in the site**
- `site/index.html` - the main page (title and description built around "Hermes Lite 2 SDR software for Windows").
- `site/hermes-lite-2-software.html` - a neutral "software for the Hermes Lite 2" guide. People searching for what to use with an HL2 land on pages like this; it names
  the other programs fairly and says where this one fits. Keep it accurate and friendly: it is what makes other sites willing to link to you.

## Ready-to-send texts
**One line (directories, forum signatures):** Transmission One SDR - free, open-source Windows software for the Hermes Lite 2: dual receivers, spectrum/waterfall, full transmit chain, FT8/WSPR/FreeDV, live translation, DX cluster and maps.

**Short post (Hermes-Lite group / forums):**
> I've released Transmission One SDR 0.1.0, a free GPL-3.0 Windows program written for the Hermes Lite 2 and used daily with one. Two receivers with spectrum, waterfall and 3D terrain,
> a full TX chain with setup wizards for the microphone and the receive EQ, FT8/FT4/WSPR/FreeDV, live translation of foreign-language stations (all on your own PC), a DX cluster, logbook,
> propagation maps, a "where am I heard" map and an NCDXF beacon monitor. It uses WDSP. There is also an experimental receive-only mode for ANAN (Protocol 2) radios and the TRX Duo,
> tested only against a simulated radio so far - reports from real hardware welcome. Download, screenshots and the user guide: <website>. Source: <repository>. Feedback and bug reports very welcome.

**Story tip (rtl-sdr.com):** a three-sentence version of the above, plus two screenshots (`site/img/rx1_window.png`, `site/img/translation_window.png`) and the website link.

## Keeping it findable
- Use the same name and short description everywhere ("Transmission One SDR - free Hermes Lite 2 SDR software for Windows").
- Answer issues and questions quickly; active repositories rank and look better.
- Tag each version as a Release with notes; update `site/index.html` (version number, features) when you do.
- Do not claim more than is true: keep "Protocol 2 radios: experimental, receive only" until a real radio has confirmed otherwise.
