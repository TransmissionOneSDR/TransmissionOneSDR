"""Builds a new Loupedeck CT profile that holds every T1 MIDI action, the matching T1 MIDI map, and the page for the PDF.
Run from the repository root:   python docs/loupedeck/make_fresh_profile.py out.html
Writes  docs/loupedeck/T1-CT-fresh.lp5            the CT profile (import it with the Loupedeck software)
        docs/loupedeck/T1-CT-fresh-midi.m2c       the T1 map (Settings > MIDI setup > Import)
        docs/loupedeck/T1-CT-fresh-messages.tsv   what each control in the profile sends, read back from the profile
        out.html                                  print it to make the PDF
Only the file format is taken from installer/loupedeck/t1-ct-profile.lp5; none of its buttons, pictures or text."""
import copy, datetime, html, json, os, re, sys, uuid, zipfile
from urllib.parse import quote

target_html = sys.argv[1]
here = os.path.dirname(os.path.abspath(__file__))
repo = os.path.dirname(os.path.dirname(here))

# ---- T1's own action table ------------------------------------------------------------------------------------------------
table = open(os.path.join(repo, "src", "hl2", "midi", "midi_command.cpp"), encoding="utf-8-sig").read()
every = re.findall(r'\{MidiCommandId::(\w+), "([^"]*)", "([^"]*)", MidiControlType::(\w+),', table)
number_of = {ident: index for index, (ident, _, _, _) in enumerate(every)}
parameterized = set(re.findall(r'\{MidiCommandId::(\w+),[^}]*?true\}', table))
rows = [r for r in every if r[0] != "NotMapped"]
info = {r[0]: r for r in rows}

GROUPS = [("RX Tuning", "Tuning, bands and modes"), ("RX2", "Second receiver (RX2)"), ("AGC/Filter", "Receive: AGC, filters and noise"),
          ("Volume", "Volume"), ("PTT/TX", "Transmit"), ("TX Chain", "Microphone and transmit audio"), ("Memory", "VFO favourites"),
          ("Display", "Spectrum display"), ("Audio", "Virtual audio (VAC)"), ("Hardware", "Station equipment and radio connection"),
          ("Rotator", "Rotator"), ("Recording", "Recording and replay"), ("Voice Keyer", "Voice keyer"), ("MIDI", "MIDI wheel settings")]
channel_of_group = {g: i for i, (g, _) in enumerate(GROUPS, start=1)}   # the fresh-start numbering: channel = group
numbers = {}   # ident -> (channel 1-16, controller number from 1 within the group)
for group, _ in GROUPS:
    for position, r in enumerate([r for r in rows if r[1] == group], start=1):
        numbers[r[0]] = (channel_of_group[group], position)
assert len(numbers) == len(rows) == len(set(numbers.values()))

# What goes in T1's number box for the actions that need one: each gets ONE button, set to a useful value.
PARAMETER = {"BandSelectDirect": (5, "20 m"), "Rx2BandSelectDirect": (5, "20 m"), "RxModeSelectDirect": (1, "USB"),
             "Rx2ModeSelectDirect": (1, "USB"), "AgcModeSelectDirect": (3, "Medium"), "VfoFavoriteRecall": (0, "the first favourite"),
             "VfoFavoriteStore": (0, "the first favourite"), "VfoFavoriteClear": (0, "the first favourite"), "TxEqBandGainAdjust": (0, "band 0"),
             "RxEqBandGainAdjust": (0, "band 0"), "AntennaPortSelectDirect": (0, "the first antenna"), "AmplifierBandSelectDirect": (5, "20 m"),
             "AmpGainSelectDirect": (1, "gain 1"), "RotatorTurnRight": (0, "10 degrees"), "RotatorTurnLeft": (0, "10 degrees"),
             "RotatorGoHeading": (0, "north, 0"), "ReplayRecent": (30, "30 s"), "VoiceKeyerPlay": (1, "clip 1")}
assert parameterized - {"NotMapped"} == set(PARAMETER), parameterized ^ set(PARAMETER)
TRANSMITS = ["PttToggle", "TuneToggle", "TwoToneToggle", "VoxToggle", "VoiceKeyerPlay"]

LABEL = {  # short button text
    "VfoTuneStep": "VFO A", "Vfo2TuneStep": "VFO B", "TxPowerWheel": "TX POWER STEP", "TxPowerAdjust": "TX POWER KNOB", "RitToggle": "RIT", "RitClear": "RIT CLEAR", "SplitToggle": "SPLIT",
    "QuickSplit": "QUICK SPLIT", "VfoSyncToggle": "VFO SYNC", "AgcToggle": "AGC ON/OFF", "BandStepUp": "BAND UP",
    "BandStepDown": "BAND DOWN", "ModeStepUp": "MODE UP", "ModeStepDown": "MODE DOWN", "CopyVfoAtoB": "A > B",
    "CopyVfoBtoA": "B > A", "RxModeSelectDirect": "MODE USB", "BandSelectDirect": "20 M", "AgcModeSelectDirect": "AGC MED",
    "VfoSwap": "SWAP A/B", "TuneStepUp": "STEP UP", "TuneStepDown": "STEP DOWN", "VfoAUp100k": "A +100k",
    "VfoADown100k": "A -100k", "VfoBUp100k": "B +100k", "VfoBDown100k": "B -100k",
    "PttToggle": "PTT (TX)", "TuneToggle": "TUNE (TX)", "TwoToneToggle": "2-TONE (TX)", "VoxToggle": "VOX (TX)",
    "VoiceKeyerPlay": "VOICE 1 (TX)", "VoiceKeyerStop": "VOICE STOP", "TxMonitorToggle": "TX MONITOR",
    "CtcssEncodeToggle": "CTCSS TX", "RadioConnectToggle": "RADIO CONNECT", "AntennaSwitchConnectToggle": "ANT SW CONNECT",
    "AmplifierConnectToggle": "AMP CONNECT", "AntennaPortSelectDirect": "ANTENNA 1", "AmplifierBandSelectDirect": "AMP 20 M",
    "AmpOperateToggle": "AMP OPERATE", "AmpGainSelectDirect": "AMP GAIN 1", "AmpBandUp": "AMP BAND UP",
    "AmpBandDown": "AMP BAND DOWN", "AmpClearAlarms": "AMP CLEAR ALARM", "AntennaAutoToggle": "ANT AUTO",
    "AntennaNext": "ANT NEXT", "AntennaPrevious": "ANT PREV", "RotatorStop": "ROT STOP", "RotatorTurnRight": "ROT RIGHT",
    "RotatorTurnLeft": "ROT LEFT", "RotatorGoHeading": "BEAM NORTH", "RecordToggle": "RECORD", "ReplayRecent": "REPLAY 30s",
    "ReplayStopNow": "REPLAY STOP", "VfoFavoriteRecall": "FAV 1 GO", "VfoFavoriteStore": "FAV 1 STORE",
    "VfoFavoriteClear": "FAV 1 CLEAR", "ZoomIn": "ZOOM IN", "ZoomOut": "ZOOM OUT", "PanCentre": "PAN CENTRE",
    "VacToggle": "VAC", "Vac2Toggle": "VAC 2", "WheelStepsUp": "WHEEL SLOWER", "WheelStepsDown": "WHEEL FASTER",
    "WheelStepsToggle": "WHEEL HI/LO", "WheelSwapVfo": "SWAP WHEELS", "Rx2BandSelectDirect": "RX2 20 M", "Rx2ModeSelectDirect": "RX2 USB",
}


def label(ident):
    if ident in LABEL:
        return LABEL[ident]
    text = info[ident][2]
    for old, new in ((" On/Off", ""), (" (direct)", ""), (" (wheel)", ""), ("Noise Reduction", "NR"), ("Noise Blanker", "NB"),
                     ("Spectral", "Spec"), ("Multi-Peak", "Multi"), ("Threshold", "Thresh"), ("Frequency", "Freq"),
                     ("Compressor", "Comp"), ("Spectrum ", ""), ("Squelch", "Sql"), ("Adjust", "")):
        text = text.replace(old, new)
    return text.upper()


# ---- where everything goes ------------------------------------------------------------------------------------------------
SQUARES = ["BandStepDown", "BandStepUp", "ModeStepDown", "ModeStepUp", "TuneStepDown", "TuneStepUp",
           "RitToggle", "RitClear", "SplitToggle", "VfoSwap", "ZoomOut", "ZoomIn"]
CENTRE = [("VFO A", "VfoTuneStep"), ("VFO B", "Vfo2TuneStep")]
FIRST_KNOBS = ["Rx1VolumeWheel", "Rx2VolumeWheel", "AgcThresholdWheel", "ZoomWheel", "RxFilterWidthWheelAdjust", "RitOffsetWheelAdjust"]
# Transmit and TUNE power sit alone on the LAST side-dial page (audit, 30 November): never where an everyday dial is bumped.
POWER_DIALS = ["TxPowerWheel", "TxPowerAdjust", "TunePowerKnob"]

used = set(SQUARES) | {i for _, i in CENTRE}
buttons = [r[0] for r in rows if r[3] == "Button" and r[0] not in used]
transmit_page = TRANSMITS + ["VoiceKeyerStop"]


def of_groups(*groups):
    return [i for g in groups for i in buttons if info[i][1] == g and i not in transmit_page]


# (page name, actions, colour). The first eight are on round buttons 1-8; the rest are reached by swiping the touch screen.
MAIN = [("Tuning", of_groups("RX Tuning"), "1F5FBF"), ("RX filters", of_groups("AGC/Filter"), "0F766E"),
        ("RX2", of_groups("RX2"), "6B3FA0"), ("Station", of_groups("Hardware"), "8A5200"),
        ("Rotator + Rec", of_groups("Rotator", "Recording"), "2E7D32"), ("TX audio", of_groups("TX Chain", "PTT/TX"), "A84300"),
        ("Mem + View", of_groups("Memory", "Display", "Audio", "MIDI", "Volume"), "455A64"), ("TRANSMIT", transmit_page, "B3261E")]
touch_pages, extra = [], []
for name, actions, colour in MAIN:
    touch_pages.append((name, actions[:12], colour))
    for start in range(12, len(actions), 12):
        extra.append(("%s %d" % (name, start // 12 + 1), actions[start:start + 12], colour))
touch_pages += extra
assert "TRANSMIT" == touch_pages[7][0]

knobs = [r[0] for r in rows if r[3] != "Button" and r[0] not in used and r[0] not in FIRST_KNOBS and r[0] not in POWER_DIALS]
knobs = FIRST_KNOBS + knobs
knob_pages = [knobs[i:i + 6] for i in range(0, len(knobs), 6)] + [POWER_DIALS]
assert not set(POWER_DIALS) & {i for page in knob_pages[:-1] for i in page}
knobs += POWER_DIALS

placed = SQUARES + [i for _, i in CENTRE] + [i for _, a, _ in touch_pages for i in a] + knobs
assert sorted(placed) == sorted(r[0] for r in rows), "every action must be placed exactly once"

# ---- build the profile ----------------------------------------------------------------------------------------------------
template_path = os.path.join(repo, "installer", "loupedeck", "t1-ct-profile.lp5")
with zipfile.ZipFile(template_path) as template:
    base = json.loads(template.read("ProfileInfo.json").decode("utf-8-sig"))
    application = json.loads(template.read("ApplicationInfo.json").decode("utf-8-sig"))
    app_icon = template.read("ApplicationIcon.png")


def new_id(*parts):   # the same every run, so a rebuilt file replaces itself rather than piling up
    return uuid.uuid5(uuid.NAMESPACE_URL, "t1-ct-fresh/" + "/".join(parts)).hex.upper()


macro_template = base["macroCommands"][0]
adjust_template = base["macroAdjustments"][0]
macros, adjustments, icons, action_of = [], [], {}, {}


def midi(kind, ident, *values):
    channel, cc = numbers[ident]
    return "$@Generic___@%s___%d_%d_%s" % (kind, channel - 1, cc, "_".join(str(v) for v in values))


def command_macro(ident, group_name):
    item = copy.deepcopy(macro_template)
    item.update(name=new_id("macro", ident), displayName=label(ident), description="", groupName=group_name,
                actions=[midi("MidiCCToggle", ident, 127, 127)])
    macros.append(item)
    action_of[ident] = "$@Generic___@Macro___" + item["name"]


def dial_macro(ident, group_name):
    item = copy.deepcopy(adjust_template)
    if info[ident][3] == "RelativeWheel":
        left, right = midi("MidiCCSet", ident, 63), midi("MidiCCSet", ident, 65)
    else:
        left, right = midi("MidiCCDecrement", ident, 127), midi("MidiCCIncrement", ident, 127)
    item.update(name=new_id("dial", ident), displayName=label(ident), description="", groupName=group_name,
                actionsBefore=[], actionsLeft=[left], actionsRight=[right], actionsReset=[])
    adjustments.append(item)
    action_of[ident] = "$@Generic___@MacroAdjustment___" + item["name"]


def argb(colour):
    return int("FF" + colour, 16)


def tile(action, text, colour):
    icons[action] = {"backgroundColor": argb(colour), "items": [{
        "$type": "Loupedeck.Service.ActionIconTextItem, LoupedeckShared", "text": text, "textColor": 0xFFFFFFFF, "fontSize": 6,
        "fontName": "Brown Logitech Pan Light", "isVisible": True, "itemType": "Text",
        "area": {"x": 0, "y": 20, "width": 100, "height": 60, "isFullScreen": False}}]}


for ident in SQUARES:
    command_macro(ident, "T1 square buttons")
    tile(action_of[ident], label(ident), "1F5FBF")
for page_name, actions, colour in touch_pages:
    for ident in actions:
        command_macro(ident, "T1 " + page_name)
        tile(action_of[ident], label(ident), "424242" if ident == "VoiceKeyerStop" else colour)
for index, page in enumerate(knob_pages, start=1):
    for ident in page:
        dial_macro(ident, "T1 dials %d" % index)
for page_name, ident in CENTRE:
    dial_macro(ident, "T1 centre dial")

layout = copy.deepcopy(base["layout"])
mode = layout["layoutModes"][0]
layout["layoutModes"] = [mode]
workspace = mode["workspaces"][0]
workspace.update(name=new_id("workspace"), displayName="T1", activationActions=[])
mode["workspaces"] = [workspace]
mode["homeWorkspaceName"] = workspace["name"]

button_template = mode["touchPages"][0]
encoder_template = mode["encoderPages"][0]
wheel_template = next(w for w in mode["wheelPages"] if w["templateName"] == "WheelToolAnalogClock")


def button_page(base_page, key, name, actions):
    page = copy.deepcopy(base_page)
    page.update(name=new_id("page", key), displayName=name)
    for index, control in enumerate(page["controls"]):
        control["pressAction"] = actions[index] if index < len(actions) else None
        control["fnPressAction"] = None
    return page


mode["touchPages"] = [button_page(button_template, "touch%d" % i, name, [action_of[a] for a in actions])
                      for i, (name, actions, _) in enumerate(touch_pages)]
encoder_pages = []
for index, page_actions in enumerate(knob_pages, start=1):
    page = copy.deepcopy(encoder_template)
    page.update(name=new_id("encoder", str(index)), displayName="T1 TX POWER" if index == len(knob_pages) else "T1 dials %d" % index)
    for slot, control in enumerate(page["controls"]):
        control.update(pressAction=None, fnPressAction=None, fnRotateAction=None,
                       rotateAction=action_of[page_actions[slot]] if slot < len(page_actions) else None)
    encoder_pages.append(page)
mode["encoderPages"] = encoder_pages
wheel_pages = []
for page_name, ident in CENTRE:
    page = copy.deepcopy(wheel_template)
    page.update(name=new_id("wheel", ident), displayName=page_name)
    page["parameters"]["actions"] = "$@Generic___@None"
    page["parameters"]["adjustment"] = action_of[ident]
    wheel_pages.append(page)
mode["wheelPages"] = wheel_pages
workspace["touchPageNames"] = [p["name"] for p in mode["touchPages"]]
workspace["encoderPageNames"] = [p["name"] for p in encoder_pages]
workspace["wheelPageNames"] = [p["name"] for p in wheel_pages]

layout["squarePage"] = button_page(layout["squarePage"], "squares", "", [action_of[a] for a in SQUARES])
round_actions = []
for index, (page_name, _, colour) in enumerate(touch_pages[:8]):
    action = "$@Generic___@ChangeTouchPage___System|%s|%s" % (workspace["name"], mode["touchPages"][index]["name"])
    round_actions.append(action)
    tile(action, page_name, colour)
layout["roundPage"] = button_page(layout["roundPage"], "round", "", round_actions)

profile_id = new_id("profile")
profile = copy.deepcopy(base)
profile.update(name=profile_id, displayName="T1 MIDI Fresh", description="Every Transmission One SDR MIDI action",
               additionalNativePluginNames=[], profileSettings={"$type": base["profileSettings"]["$type"], "midi": "true"},
               actionImages90=None, actionImages60=None, wheelImages=None, actionColors=None, layout=layout,
               macroCommands=macros, macroAdjustments=adjustments, profileCommands=[], profileAdjustments=[], profileActions=[],
               conversionHistory="", packageName=new_id("package"), packageVersion="1.0.0.1",
               lastModifiedTimeUtc=datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.%f0Z"))
application["defaultProfileName"] = profile_id

lp5 = os.path.join(here, "T1-CT-fresh.lp5")
with zipfile.ZipFile(lp5, "w", zipfile.ZIP_DEFLATED) as out:
    out.writestr("ApplicationIcon.png", app_icon)
    out.writestr("ApplicationInfo.json", json.dumps(application, indent=4))
    out.writestr("ProfileInfo.json", json.dumps(profile, indent=2, ensure_ascii=False).replace("\n", "\r\n"))
    for action, icon in icons.items():
        out.writestr("ActionIcons/%s.ict" % action.replace("|", quote("|")), json.dumps(icon, indent=2))
    out.writestr("metadata/AdvancedInfo.json", json.dumps({"additionalPluginNames": []}, indent=4))
    out.writestr("metadata/LoupedeckPackage.yaml", "type: Profile5\nname: %s\ndisplayName: T1 MIDI Fresh\nversion: 1.0.0.1\n" % profile_id)
    out.writestr("metadata/ProfilePreview.json", json.dumps({"buttonPages": [], "encoderPages": []}, indent=4))

# ---- the T1 map --------------------------------------------------------------------------------------------------------
THETIS_TYPE = {"Button": 1, "AbsoluteKnob": 4, "RelativeWheel": 5}
lines = ['<?xml version="1.0" standalone="yes"?>', "<ExportMidi2Cat>"]
for ident, group, name, kind in rows:
    channel, cc = numbers[ident]
    control_id = (cc << 16) | ((channel - 1) << 8) | 0xB0 | (channel - 1)
    lines += ["  <Loupedeck_x0020_CT>", "    <MidiControlId>%d</MidiControlId>" % control_id,
              "    <MidiControlName>%s</MidiControlName>" % html.escape(label(ident)),
              "    <MidiControlType>%d</MidiControlType>" % THETIS_TYPE[kind], "    <MinValue>0</MinValue>",
              "    <MaxValue>127</MaxValue>", "    <CatCmdId>0</CatCmdId>", "    <T1Command>%d</T1Command>" % number_of[ident],
              "    <T1Parameter>%d</T1Parameter>" % PARAMETER.get(ident, (0, ""))[0], "  </Loupedeck_x0020_CT>"]
lines.append("</ExportMidi2Cat>")
with open(os.path.join(here, "T1-CT-fresh-midi.m2c"), "w", encoding="utf-8", newline="\r\n") as handle:
    handle.write("\n".join(lines) + "\n")

# ---- read the finished profile back: what does each control really send? --------------------------------------------------
with zipfile.ZipFile(lp5) as check:
    assert check.testzip() is None
    built = json.loads(check.read("ProfileInfo.json").decode("utf-8-sig"))
    icon_names = {n for n in check.namelist() if n.startswith("ActionIcons/")}
by_name = {m["name"]: m for m in built["macroCommands"] + built["macroAdjustments"]}
built_mode = built["layout"]["layoutModes"][0]
where = {}   # macro name -> place in the profile, in words


def note(action, place):
    if action:
        key = action.rsplit("___", 1)[1]
        assert key in by_name and key not in where, (action, place)
        where[key] = place


for index, control in enumerate(built["layout"]["squarePage"]["controls"]):
    note(control["pressAction"], "Square button %d" % (index + 1))
for number, page in enumerate(built_mode["touchPages"], start=1):
    for index, control in enumerate(page["controls"]):
        assert index < 12 or not control["pressAction"]
        note(control["pressAction"], "Touch page %d '%s', row %d, column %d" % (number, page["displayName"], index // 4 + 1, index % 4 + 1))
for number, page in enumerate(built_mode["encoderPages"], start=1):
    for index, control in enumerate(page["controls"]):
        note(control["rotateAction"], "Side dials page %d, dial %d" % (number, index + 1))
for page in built_mode["wheelPages"]:
    note(page["parameters"]["adjustment"], "Centre dial, page '%s'" % page["displayName"])
assert len(where) == len(by_name) == len(rows)
for control in built["layout"]["roundPage"]["controls"]:
    assert control["pressAction"].split("|")[-1] in {p["name"] for p in built_mode["touchPages"]}

place_of, tsv = {}, []
ident_by_macro = {action.rsplit("___", 1)[1]: ident for ident, action in action_of.items()}


def message(action):   # "$@Generic___@MidiCCToggle___2_7_127_127" -> kind, status, number, first value
    kind, values = re.match(r"\$@Generic___@(\w+)___(.*)$", action).groups()
    parts = [int(v) for v in values.split("_")]
    return kind, 0xB0 | parts[0], parts[1], parts[2]


for key, item in by_name.items():
    ident = ident_by_macro[key]
    place_of[ident] = where[key]
    if "actions" in item:
        kind, status, cc, value = message(item["actions"][0])
        assert kind == "MidiCCToggle"
        first, second = value, value
    else:
        _, status, cc, left = message(item["actionsLeft"][0])
        kind_right, status_right, cc_right, right = message(item["actionsRight"][0])
        assert (status, cc) == (status_right, cc_right)
        first, second = left, right
    channel, number = numbers[ident]
    assert (status & 15, cc) == (channel - 1, number)
    tsv.append((number_of[ident], PARAMETER.get(ident, (0, ""))[0], info[ident][3], status, cc, first, second, info[ident][2]))
with open(os.path.join(here, "T1-CT-fresh-messages.tsv"), "w", encoding="utf-8", newline="\n") as handle:
    for line in sorted(tsv):
        handle.write("\t".join(str(v) for v in line) + "\n")

# ---- the page for the PDF ------------------------------------------------------------------------------------------------
# 1 December: one A-Z list of every control, with no places in the profile (user request).
e = html.escape
SENDS = {"Button": "Toggle CC, 127 and 127", "AbsoluteKnob": "Decrement / Increment CC", "RelativeWheel": "Set CC: left 63, right 65"}
KIND = {"Button": "Button", "AbsoluteKnob": "Knob", "RelativeWheel": "Wheel"}


def shown_name(row):
    return row[2].replace(" (transmits)", "")


def a_to_z(row):   # capitals ignored, and numbers in value order (2 before 10)
    return [int(part) if part.isdigit() else part for part in re.split(r"(\d+)", shown_name(row).casefold())]


out = ["""<!doctype html><html lang="en-GB"><head><meta charset="utf-8"><title>T1 Loupedeck CT MIDI list</title><style>
@page { size: A4 landscape; margin: 10mm 10mm 12mm 10mm; @bottom-right { content: "Page " counter(page) " of " counter(pages); font: 8pt 'Segoe UI'; color: #555; } }
* { -webkit-print-color-adjust: exact; print-color-adjust: exact; }
body { font: 9pt/1.3 'Segoe UI', Arial, sans-serif; color: #111; margin: 0; }
h1 { font-size: 17pt; margin: 0 0 1.5mm; } p { margin: 1mm 0; }
table { width: 100%; border-collapse: collapse; table-layout: fixed; } th, td { border: 1px solid #bbb; padding: .8mm 1.5mm; text-align: left; vertical-align: top; overflow-wrap: break-word; }
th { background: #eee; } tr { break-inside: avoid; } thead { display: table-header-group; }
tbody tr:nth-child(even) { background: #f6f6f6; }
.n { font: 700 10.5pt Consolas, monospace; text-align: center; } .tx { font-weight: 700; color: #a40000; }
.note { background: #f6f6f6; border-left: 3px solid #8a3b00; padding: 1.5mm 3mm; margin: 2mm 0 3mm; }
</style></head><body>"""]
out.append("<h1>Transmission One SDR and Loupedeck CT: MIDI list</h1>")
out.append("<p>All %d controls T1 can work by MIDI, listed A to Z, with what the Loupedeck sends for each. 1 December 2026.</p>" % len(rows))
out.append('<div class="note"><p><span class="tx">TRANSMITS</span> can put the radio on air (VOX lets your voice do it). Test into a dummy load. '
           "Station, antenna and rotator controls move real equipment.</p>"
           "<p>A <b>Knob</b> sends a position, so its first turn can make the value in T1 jump, including transmit power. "
           "For a Knob or Wheel, the left and right actions use the same channel and CC.</p></div>")
out.append("<table><colgroup><col style='width:34%'><col style='width:8%'><col style='width:26%'><col style='width:8%'>"
           "<col style='width:7%'><col style='width:17%'></colgroup><thead><tr><th>Control (as named in T1)</th><th>Type</th>"
           "<th>Loupedeck sends</th><th>Channel</th><th>CC</th><th>T1 number box</th></tr></thead><tbody>")
listed = sorted(rows, key=a_to_z)
for ident, _, name, kind in listed:
    text = e(shown_name((ident, None, name, kind)))
    if ident in TRANSMITS:
        text += ' <span class="tx">TRANSMITS</span>'
    channel, cc = numbers[ident]
    box = "%d (%s)" % PARAMETER[ident] if ident in PARAMETER else "&ndash;"
    out.append("<tr><td>%s</td><td>%s</td><td>%s</td><td class='n'>%d</td><td class='n'>%d</td><td>%s</td></tr>"
               % (text, KIND[kind], SENDS[kind], channel, cc, box))
assert len(listed) == len(rows)
out.append("</tbody></table></body></html>")
open(target_html, "w", encoding="utf-8").write("".join(out))
print("profile: %d buttons, %d dials; touch pages %d, side-dial pages %d; map rows %d; coloured tiles %d (files %d)" %
      (len(macros), len(adjustments), len(touch_pages), len(knob_pages), len(rows), len(icons), len(icon_names)))
for number, (name, actions, _) in enumerate(touch_pages, start=1):
    print("  page %2d %-16s %d" % (number, name, len(actions)))
