#include "hl2/tci/tci_command.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <stdexcept>

namespace hl2::tci {

namespace {
std::string Trim(const std::string& s) {
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string ToLower(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::vector<std::string> Split(const std::string& s, char delim) {
    std::vector<std::string> parts;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, delim)) parts.push_back(item);
    return parts;
}
} // namespace

bool TciCommand::ArgBool(size_t index) const {
    std::string v = ToLower(Trim(Args.at(index)));
    return v == "true";
}

int TciCommand::ArgInt(size_t index) const { return std::stoi(Trim(Args.at(index))); }

long long TciCommand::ArgLong(size_t index) const { return std::stoll(Trim(Args.at(index))); }

double TciCommand::ArgDouble(size_t index) const { return std::stod(Trim(Args.at(index))); }

TciCommand TciCommand::Parse(const std::string& body) {
    size_t colon = body.find(':');
    if (colon == std::string::npos) return TciCommand{ToLower(Trim(body)), {}};

    std::string name = ToLower(Trim(body.substr(0, colon)));
    std::vector<std::string> rawArgs = Split(body.substr(colon + 1), ',');
    std::vector<std::string> args;
    args.reserve(rawArgs.size());
    for (auto& a : rawArgs) args.push_back(Trim(a));
    return TciCommand{name, args};
}

std::string TciCommand::Format(const std::string& name) { return ToLower(name) + ";"; }

std::string TciCommand::Format(const std::string& name, const std::vector<std::string>& args) {
    if (args.empty()) return Format(name);
    std::string out = ToLower(name) + ":";
    for (size_t i = 0; i < args.size(); i++) {
        if (i > 0) out += ",";
        out += args[i];
    }
    out += ";";
    return out;
}

namespace TciMessage {
std::vector<TciCommand> ParseAll(const std::string& raw) {
    std::vector<TciCommand> commands;
    std::vector<std::string> parts = Split(raw, ';');
    for (auto& part : parts) {
        std::string trimmed = Trim(part);
        if (!trimmed.empty()) commands.push_back(TciCommand::Parse(trimmed));
    }
    return commands;
}
} // namespace TciMessage

} // namespace hl2::tci
