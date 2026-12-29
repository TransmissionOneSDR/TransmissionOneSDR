#include "loupedeck_layout.hpp"

#include <algorithm>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStringList>

namespace hl2::gui {

namespace {
constexpr qint64 kMaxProfileBytes = 20 * 1024 * 1024;
constexpr int kMaxPages = 64;
constexpr int kMaxNameChars = 80;
const QString kSeparator = QStringLiteral("___");

QString Text(const QJsonValue& value) { return value.toString().simplified().left(kMaxNameChars); }

struct Names {
    QHash<QString, QJsonObject> actions;   // by id, and for the program's own profile actions by their whole action text
    QHash<QString, QString> touchPages;    // page id -> display name
    QStringList touchOrder;                // page ids in the order shown
};

// "MIDI CC 3" from "$@Generic___@MidiCCToggle___0_3_127_127" (channel, controller, values).
QString MidiText(const QString& action) {
    static const QRegularExpression midi(QStringLiteral("___@Midi(CC|Note|PitchBend|ProgramChange)[A-Za-z]*___(\\d+)_(\\d+)"));
    const auto match = midi.match(action);
    if (!match.hasMatch()) return {};
    const QString kind = match.captured(1) == "CC" ? QStringLiteral("CC") : match.captured(1) == "Note" ? QStringLiteral("note") : match.captured(1);
    return QStringLiteral("MIDI %1 %2").arg(kind, match.captured(3));
}

void AddMidi(const QString& action, std::vector<CtMidi>& into) {
    static const QRegularExpression midi(QStringLiteral("___@Midi(CC|Note)[A-Za-z]*___(\\d{1,3})_(\\d{1,3})"));
    const auto match = midi.match(action);
    if (!match.hasMatch()) return;
    const CtMidi message{match.captured(2).toInt(), match.captured(1) == "Note", match.captured(3).toInt()};
    if (message.channel > 15 || message.number > 127) return;
    if (std::find(into.begin(), into.end(), message) == into.end()) into.push_back(message);
}

QString DetailOf(const QJsonObject& saved, std::vector<CtMidi>& sends) {
    QStringList midi;
    int steps = 0;
    for (const char* list : {"actions", "actionsLeft", "actionsRight", "actionsReset", "actionsBefore"}) {
        for (const QJsonValue& step : saved.value(QLatin1String(list)).toArray()) {
            ++steps;
            AddMidi(step.toString(), sends);
            const QString text = MidiText(step.toString());
            if (!text.isEmpty() && !midi.contains(text)) midi << text;
        }
    }
    if (!midi.isEmpty()) return midi.join(QStringLiteral(", "));
    return steps > 1 ? QStringLiteral("macro of %1 steps").arg(steps) : QString();
}

CtControl Resolve(const QJsonValue& value, const Names& names) {
    CtControl control;
    const QString action = value.toString();
    if (action.isEmpty()) return control;
    control.action = action;
    const QStringList parts = action.split(kSeparator);
    auto saved = names.actions.constFind(action);
    if (saved == names.actions.constEnd() && parts.size() > 1) saved = names.actions.constFind(parts.last());
    if (saved != names.actions.constEnd()) {
        control.name = Text(saved->value(QStringLiteral("displayName")));
        control.detail = DetailOf(*saved, control.midi);
        if (control.name.isEmpty()) control.name = QStringLiteral("(no name)");
        return control;
    }
    if (parts.size() < 2) {
        control.name = QStringLiteral("(unknown action)");
        return control;
    }
    QString kind = parts[1];
    kind.remove('@');
    if (kind == "None") return control;
    if (kind == "ChangeTouchPage" && parts.size() > 2) {
        const QString page = parts.last().section('|', -1);
        control.touchPage = static_cast<int>(names.touchOrder.indexOf(page));
        control.name = names.touchPages.value(page, QStringLiteral("Change touch page"));
        control.detail = QStringLiteral("shows this touch page");
        return control;
    }
    if (kind == "ExecuteApplication") {
        control.name = QStringLiteral("Open a program or web page");
        return control;
    }
    control.name = kind.left(kMaxNameChars);
    control.detail = MidiText(action);
    AddMidi(action, control.midi);
    return control;
}

// The pages of one kind, in the order the home workspace shows them (any it does not list come after).
std::vector<QJsonObject> Pages(const QJsonObject& mode, const char* key, const QJsonObject& workspace, const char* orderKey) {
    std::vector<QJsonObject> all;
    for (const QJsonValue& v : mode.value(QLatin1String(key)).toArray()) {
        if (v.isObject() && static_cast<int>(all.size()) < kMaxPages) all.push_back(v.toObject());
    }
    const QJsonArray order = workspace.value(QLatin1String(orderKey)).toArray();
    const auto position = [&order](const QJsonObject& page) {
        for (qsizetype i = 0; i < order.size(); ++i) {
            if (order[i].toString() == page.value(QStringLiteral("name")).toString()) return static_cast<int>(i);
        }
        return kMaxPages;
    };
    std::stable_sort(all.begin(), all.end(), [&](const QJsonObject& a, const QJsonObject& b) { return position(a) < position(b); });
    return all;
}

QString ScreenName(const QString& templateName) {
    static const QHash<QString, QString> known{
        {"WheelToolAnalogClock", "Clock"},          {"T1Dial___FrequencyWheelTool", "T1 RX1 screen"},
        {"T1Dial___VolumeWheelTool", "T1 volume screen"}, {"T1Dial___Rx2WheelTool", "T1 RX2 screen"},
        {"T1Dial___RotatorWheelTool", "T1 rotator screen"}, {"T1Dial___TxWheelTool", "T1 TX meters screen"},
        {"T1Dial___ClockWheelTool", "T1 clock screen"},     {"T1Dial___StatusWheelTool", "T1 status screen"},
        {"T1Dial___FilterWheelTool", "T1 filter screen"},   {"T1Dial___SquelchWheelTool", "T1 squelch screen"},
        {"T1Dial___AgcWheelTool", "T1 AGC screen"},         {"T1Dial___NoiseWheelTool", "T1 noise screen"},
        {"T1Dial___PureSignalWheelTool", "T1 PureSignal screen"}, {"T1Dial___AmpWheelTool", "T1 amplifier screen"},
        {"T1Dial___AntennaWheelTool", "T1 antenna screen"}, {"T1Dial___SpotsWheelTool", "T1 DX spots screen"},
        {"T1Dial___DecodesWheelTool", "T1 decodes screen"}, {"T1Dial___KeyerWheelTool", "T1 voice keyer screen"},
        {"T1Dial___WorldClockWheelTool", "T1 world clocks screen"}};
    const auto found = known.constFind(templateName);
    if (found != known.constEnd()) return *found;
    QString other = templateName.section(kSeparator, -1);
    other.remove(QStringLiteral("WheelTool"));
    return other.left(kMaxNameChars);
}
} // namespace

void ApplyCtIcon(const QByteArray& json, CtControl& control) {
    QByteArray text = json;
    if (text.startsWith("\xEF\xBB\xBF")) text.remove(0, 3);
    const QJsonObject icon = QJsonDocument::fromJson(text).object();
    const auto color = [](const QJsonValue& value) {
        const double number = value.toDouble(-1);
        return number >= 0 && number <= 4294967295.0 ? static_cast<quint32>(number) : 0u;
    };
    if (!icon.contains(QStringLiteral("backgroundColor"))) return;
    control.backColor = color(icon.value(QStringLiteral("backgroundColor")));
    for (const QJsonValue& v : icon.value(QStringLiteral("items")).toArray()) {
        const QJsonObject item = v.toObject();
        if (item.value(QStringLiteral("itemType")).toString() != "Text" || !item.value(QStringLiteral("isVisible")).toBool(true)) continue;
        const QString words = Text(item.value(QStringLiteral("text")));
        if (words.isEmpty()) continue;
        control.iconText = words;
        control.textColor = color(item.value(QStringLiteral("textColor")));
        break;
    }
}

void LoadCtIcons(CtLayout& layout, const QString& folder) {
    const auto load = [&folder](CtControl& control) {
        if (control.action.isEmpty()) return;
        // The file is named after the action; "|" cannot be in a file name. Anything that would leave the folder is not looked for.
        QString name = control.action;
        name.replace('|', QStringLiteral("%7C"));
        if (name.contains('/') || name.contains('\\') || name.contains(':')) return;
        QFile file(folder + '/' + name + QStringLiteral(".ict"));
        if (file.open(QIODevice::ReadOnly) && file.size() <= 2 * 1024 * 1024) ApplyCtIcon(file.readAll(), control);
    };
    for (CtTouchPage& page : layout.touchPages) for (CtControl& c : page.buttons) load(c);
    for (CtKnobPage& page : layout.knobPages) for (CtKnob& k : page.knobs) { load(k.turn); load(k.press); }
    for (CtControl& c : layout.roundButtons) load(c);
    for (CtControl& c : layout.squareButtons) load(c);
}

std::optional<CtUse> FindCtMidi(const CtLayout& layout, const CtMidi& message, int touchPage, int knobPage, int wheelPage) {
    std::optional<CtUse> found;
    const auto look = [&](const CtControl& control, CtUse::Area area, int page, int index, bool press, const QString& where) {
        if (!found && std::find(control.midi.begin(), control.midi.end(), message) != control.midi.end()) {
            found = CtUse{area, page, index, press, where, control.name};
        }
    };
    const auto touch = [&](int page) {
        if (page < 0 || page >= static_cast<int>(layout.touchPages.size())) return;
        for (int i = 0; i < 12; ++i) {
            look(layout.touchPages[static_cast<size_t>(page)].buttons[static_cast<size_t>(i)], CtUse::Area::Touch, page, i, true,
                 QStringLiteral("Touch button %1").arg(i + 1));
        }
    };
    const auto knobs = [&](int page) {
        if (page < 0 || page >= static_cast<int>(layout.knobPages.size())) return;
        for (int i = 0; i < 6; ++i) {
            const CtKnob& knob = layout.knobPages[static_cast<size_t>(page)].knobs[static_cast<size_t>(i)];
            const QString where = QStringLiteral("%1 knob %2").arg(i >= 3 ? "Right" : "Left").arg(i % 3 + 1);
            look(knob.turn, CtUse::Area::Knob, page, i, false, where + " turn");
            look(knob.press, CtUse::Area::Knob, page, i, true, where + " press");
        }
    };
    const auto dial = [&](int page) {
        if (page < 0 || page >= static_cast<int>(layout.wheelPages.size())) return;
        look(layout.wheelPages[static_cast<size_t>(page)].turn, CtUse::Area::Dial, page, 0, false, QStringLiteral("Dial turn"));
        look(layout.wheelPages[static_cast<size_t>(page)].press, CtUse::Area::Dial, page, 0, true, QStringLiteral("Dial press"));
    };
    touch(touchPage);
    knobs(knobPage);
    dial(wheelPage);
    for (int i = 0; i < 8; ++i) {
        look(layout.roundButtons[static_cast<size_t>(i)], CtUse::Area::Round, 0, i, true, QStringLiteral("Round button %1").arg(i + 1));
    }
    for (int i = 0; i < 12; ++i) {
        look(layout.squareButtons[static_cast<size_t>(i)], CtUse::Area::Square, 0, i, true, QStringLiteral("Square button"));
    }
    for (int page = 0; page < static_cast<int>(layout.touchPages.size()); ++page) touch(page);
    for (int page = 0; page < static_cast<int>(layout.knobPages.size()); ++page) knobs(page);
    for (int page = 0; page < static_cast<int>(layout.wheelPages.size()); ++page) dial(page);
    return found;
}

std::optional<CtLayout> ParseCtProfile(const QByteArray& json) {
    QByteArray text = json;
    if (text.startsWith("\xEF\xBB\xBF")) text.remove(0, 3);
    const QJsonDocument document = QJsonDocument::fromJson(text);
    if (!document.isObject()) return std::nullopt;
    const QJsonObject root = document.object();
    const QJsonObject layout = root.value(QStringLiteral("layout")).toObject();
    const QJsonArray modes = layout.value(QStringLiteral("layoutModes")).toArray();
    if (root.value(QStringLiteral("deviceType")).toString() != "Loupedeck20" || modes.isEmpty()) return std::nullopt;
    const QJsonObject mode = modes.first().toObject();

    QJsonObject workspace = mode.value(QStringLiteral("workspaces")).toArray().first().toObject();
    for (const QJsonValue& v : mode.value(QStringLiteral("workspaces")).toArray()) {
        if (v.toObject().value(QStringLiteral("name")) == mode.value(QStringLiteral("homeWorkspaceName"))) workspace = v.toObject();
    }

    Names names;
    for (const char* list : {"macroCommands", "macroAdjustments", "profileCommands", "profileAdjustments", "profileActions"}) {
        const QJsonValue value = root.value(QLatin1String(list));
        const auto add = [&names](const QJsonValue& v) {
            const QString id = v.toObject().value(QStringLiteral("name")).toString();
            if (!id.isEmpty()) names.actions.insert(id, v.toObject());
        };
        if (value.isArray()) for (const QJsonValue& v : value.toArray()) add(v);
        else if (value.toObject().contains(QStringLiteral("name"))) add(value);
        else for (const QJsonValue& v : value.toObject()) add(v);
    }

    const auto touch = Pages(mode, "touchPages", workspace, "touchPageNames");
    for (const QJsonObject& page : touch) {
        const QString id = page.value(QStringLiteral("name")).toString();
        names.touchOrder << id;
        names.touchPages.insert(id, Text(page.value(QStringLiteral("displayName"))));
    }

    CtLayout result;
    result.profileName = Text(root.value(QStringLiteral("displayName")));

    const auto press = [&names](const QJsonArray& controls, qsizetype i) {
        return Resolve(controls.at(i).toObject().value(QStringLiteral("pressAction")), names);
    };
    for (const QJsonObject& page : touch) {
        CtTouchPage out;
        out.name = Text(page.value(QStringLiteral("displayName")));
        const QJsonArray controls = page.value(QStringLiteral("controls")).toArray();
        for (size_t i = 0; i < out.buttons.size(); ++i) out.buttons[i] = press(controls, static_cast<qsizetype>(i));
        result.touchPages.push_back(out);
    }
    for (const QJsonObject& page : Pages(mode, "encoderPages", workspace, "encoderPageNames")) {
        CtKnobPage out;
        out.name = Text(page.value(QStringLiteral("displayName")));
        const QJsonArray controls = page.value(QStringLiteral("controls")).toArray();
        for (size_t i = 0; i < out.knobs.size(); ++i) {
            const auto at = static_cast<qsizetype>(i);
            out.knobs[i] = {Resolve(controls.at(at).toObject().value(QStringLiteral("rotateAction")), names), press(controls, at)};
        }
        result.knobPages.push_back(out);
    }
    for (const QJsonObject& page : Pages(mode, "wheelPages", workspace, "wheelPageNames")) {
        CtWheelPage out;
        out.name = Text(page.value(QStringLiteral("displayName")));
        out.screen = ScreenName(page.value(QStringLiteral("templateName")).toString());
        const QJsonObject parameters = page.value(QStringLiteral("parameters")).toObject();
        out.turn = Resolve(parameters.value(QStringLiteral("adjustment")), names);
        out.press = Resolve(parameters.value(QStringLiteral("actions")), names);
        result.wheelPages.push_back(out);
    }
    const QJsonArray round = layout.value(QStringLiteral("roundPage")).toObject().value(QStringLiteral("controls")).toArray();
    for (size_t i = 0; i < result.roundButtons.size(); ++i) result.roundButtons[i] = press(round, static_cast<qsizetype>(i));
    const QJsonArray square = layout.value(QStringLiteral("squarePage")).toObject().value(QStringLiteral("controls")).toArray();
    for (size_t i = 0; i < result.squareButtons.size(); ++i) result.squareButtons[i] = press(square, static_cast<qsizetype>(i));
    return result;
}

QString DefaultCtProfileFolder() {
    // GenericDataLocation is %LOCALAPPDATA% on Windows.
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QStringLiteral("/Logi/LogiPluginService/Applications/Loupedeck20");
}

std::optional<CtLayout> LoadCtProfile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > kMaxProfileBytes) return std::nullopt;
    auto layout = ParseCtProfile(file.readAll());
    if (layout) LoadCtIcons(*layout, QFileInfo(path).path() + QStringLiteral("/ActionIcons"));
    return layout;
}

std::vector<CtProfileFile> FindCtProfiles(const QString& folder) {
    std::vector<CtProfileFile> found;
    for (const QFileInfo& application : QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QDir profiles(application.filePath() + QStringLiteral("/Profiles"));
        for (const QFileInfo& profile : profiles.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QFileInfo info(profile.filePath() + QStringLiteral("/ProfileInfo.json"));
            if (!info.isFile()) continue;
            if (const auto layout = LoadCtProfile(info.filePath())) {
                found.push_back({info.filePath(), layout->profileName.isEmpty() ? profile.fileName() : layout->profileName, info.lastModified()});
            }
        }
    }
    std::sort(found.begin(), found.end(), [](const CtProfileFile& a, const CtProfileFile& b) { return a.modified > b.modified; });
    return found;
}

} // namespace hl2::gui
