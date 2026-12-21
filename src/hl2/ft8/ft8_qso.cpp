#include "hl2/ft8/ft8_qso.hpp"

#include "hl2/ft8/ft4_modulator.hpp"
#include "hl2/ft8/ft4_symbols.hpp"
#include "hl2/ft8/ft4_whitening.hpp"
#include "hl2/ft8/ft8_crc.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"
#include "hl2/ft8/ft8_modulator.hpp"
#include "hl2/ft8/ft8_symbols.hpp"

namespace hl2::ft8 {

StandardMessageFields BuildCqMessage(const std::string& myCall, const std::string& myGrid) {
    StandardMessageFields f;
    f.call1 = "CQ";
    f.call2 = myCall;
    f.gridOrReport = myGrid;
    return f;
}

StandardMessageFields BuildReplyMessage(const std::string& theirCall, const std::string& myCall,
                                          const std::string& myGrid) {
    StandardMessageFields f;
    f.call1 = theirCall;
    f.call2 = myCall;
    f.gridOrReport = myGrid;
    return f;
}

StandardMessageFields BuildReportMessage(const std::string& theirCall, const std::string& myCall,
                                            const std::string& report) {
    StandardMessageFields f;
    f.call1 = theirCall;
    f.call2 = myCall;
    f.gridOrReport = report;
    return f;
}

StandardMessageFields BuildRogerReportMessage(const std::string& theirCall, const std::string& myCall,
                                                  const std::string& report) {
    StandardMessageFields f;
    f.call1 = theirCall;
    f.call2 = myCall;
    f.ackR = true;
    f.gridOrReport = report;
    return f;
}

StandardMessageFields BuildRrrMessage(const std::string& theirCall, const std::string& myCall) {
    StandardMessageFields f;
    f.call1 = theirCall;
    f.call2 = myCall;
    f.gridOrReport = "RRR";
    return f;
}

StandardMessageFields Build73Message(const std::string& theirCall, const std::string& myCall) {
    StandardMessageFields f;
    f.call1 = theirCall;
    f.call2 = myCall;
    f.gridOrReport = "73";
    return f;
}

std::string FormatFt8Message(const StandardMessageFields& fields) {
    std::string out = fields.call1;
    if (fields.call1SlashR) out += "/R";
    out += " " + fields.call2;
    if (fields.call2SlashR) out += "/R";
    if (fields.ackR) out += " R";
    if (!fields.gridOrReport.empty()) out += (fields.ackR ? "" : " ") + fields.gridOrReport;
    return out;
}

std::optional<std::vector<float>> SynthesizeMessageAudio(const StandardMessageFields& fields, float baseFrequencyHz,
                                                            float sampleRateHz) {
    const auto packed = PackStandardMessage(fields);
    if (!packed) return std::nullopt;
    const auto codeword = EncodeLdpc174(AppendCrc14(*packed));
    const auto txSymbols = BuildTransmittedSymbols(CodewordToSymbols(codeword));
    return GenerateFt8Audio(txSymbols, baseFrequencyHz, sampleRateHz);
}

std::optional<std::vector<float>> SynthesizeFt4MessageAudio(const StandardMessageFields& fields,
                                                                float baseFrequencyHz, float sampleRateHz) {
    const auto packed = PackStandardMessage(fields);
    if (!packed) return std::nullopt;
    const auto codeword = EncodeLdpc174(AppendCrc14(Ft4Whiten(*packed)));
    const auto txSymbols = Ft4BuildTransmittedSymbols(Ft4CodewordToSymbols(codeword));
    return GenerateFt4Audio(txSymbols, baseFrequencyHz, sampleRateHz);
}

} // namespace hl2::ft8
