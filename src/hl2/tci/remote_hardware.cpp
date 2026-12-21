#include "hl2/tci/remote_hardware.hpp"

#include <cstdlib>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>


namespace hl2::tci {

namespace {

QString Q(const std::string& s) { return QString::fromStdString(s); }

std::optional<long long> IntArg(const TciCommand& c, size_t i) {
    if (i >= c.Args.size() || c.Args[i].empty()) return std::nullopt;
    char* end = nullptr;
    const long long v = std::strtoll(c.Args[i].c_str(), &end, 10);
    return (end != c.Args[i].c_str() && *end == '\0') ? std::optional<long long>(v) : std::nullopt;
}

} // namespace

std::string EncodeHardwareState(const HardwareState& s) {
    QJsonObject antenna;
    antenna["connected"] = s.antenna.connected;
    antenna["auto"] = s.antenna.autoMode;
    antenna["wifi"] = Q(s.antenna.wifi);
    QJsonArray labels, active;
    for (const auto& l : s.antenna.labels) labels.append(Q(l));
    for (bool a : s.antenna.active) active.append(a);
    antenna["labels"] = labels;
    antenna["active"] = active;

    QJsonObject amp;
    amp["connected"] = s.amp.connected;
    amp["operate"] = s.amp.operate;
    amp["tx"] = s.amp.tx;
    amp["band"] = s.amp.band;
    amp["gain"] = s.amp.gain;
    amp["frequency"] = Q(s.amp.frequency);
    amp["forward"] = Q(s.amp.forward);
    amp["supply"] = Q(s.amp.supply);

    QJsonObject rot;
    rot["connected"] = s.rotator.connected;
    rot["demo"] = s.rotator.demo;
    rot["known"] = s.rotator.azimuthKnown;
    rot["az"] = s.rotator.azimuthDeg;
    rot["hasTarget"] = s.rotator.hasTarget;
    rot["target"] = s.rotator.targetDeg;

    QJsonObject root;
    root["type"] = "hardware";
    root["antenna"] = antenna;
    root["amp"] = amp;
    root["rot"] = rot;
    return std::string("nn_json:") + QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
}

std::optional<HardwareCommand> ParseHardwareCommand(const TciCommand& c) {
    if (c.Name == "nn_rot_go") {
        const auto v = IntArg(c, 0);
        if (!v || *v < 0 || *v > 359) return std::nullopt;
        return HardwareCommand{HardwareAction::RotatorGo, static_cast<int>(*v)};
    }
    if (c.Name == "nn_rot_stop") return HardwareCommand{HardwareAction::RotatorStop, 0};
    return std::nullopt;
}

} // namespace hl2::tci
