#include "hl2/rx888/fx3_image.hpp"

#include <algorithm>
#include <string>

namespace hl2::rx888 {

namespace {

std::uint32_t ReadU32(std::span<const std::uint8_t> d, size_t pos) {
    return static_cast<std::uint32_t>(d[pos]) | (static_cast<std::uint32_t>(d[pos + 1]) << 8) | (static_cast<std::uint32_t>(d[pos + 2]) << 16) |
           (static_cast<std::uint32_t>(d[pos + 3]) << 24);
}

bool Fail(std::string* error, const std::string& what) {
    if (error) *error = what;
    return false;
}

} // namespace

std::optional<Fx3Image> ParseFx3Image(std::span<const std::uint8_t> file, std::string* error) {
    if (file.size() < 16 || file[0] != 'C' || file[1] != 'Y') {
        Fail(error, "Not an FX3 firmware image (no CY header)");
        return std::nullopt;
    }
    if (file[3] != 0xB0 && file[3] != 0xB2) {   // 0xB0 and 0xB2 are the two firmware-binary-with-checksum types in the Cypress format
        Fail(error, "This FX3 image type is not a firmware binary with checksum (type byte " + std::to_string(file[3]) + ")");
        return std::nullopt;
    }
    Fx3Image image;
    size_t pos = 4;
    std::uint32_t checksum = 0;
    while (true) {
        if (pos + 4 > file.size()) {
            Fail(error, "The firmware image ends in the middle of a section header");
            return std::nullopt;
        }
        const std::uint32_t words = ReadU32(file, pos);
        pos += 4;
        if (words == 0) break;   // the end marker; the entry address follows
        if (pos + 4 > file.size() || words > (file.size() - pos) / 4) {
            Fail(error, "A firmware section is longer than the file");
            return std::nullopt;
        }
        Fx3Section section;
        section.address = ReadU32(file, pos);
        pos += 4;
        const size_t bytes = static_cast<size_t>(words) * 4;
        if (pos + bytes > file.size()) {
            Fail(error, "A firmware section is longer than the file");
            return std::nullopt;
        }
        section.data.assign(file.begin() + static_cast<std::ptrdiff_t>(pos), file.begin() + static_cast<std::ptrdiff_t>(pos + bytes));
        for (size_t i = 0; i < bytes; i += 4) checksum += ReadU32(file, pos + i);
        pos += bytes;
        image.sections.push_back(std::move(section));
    }
    if (pos + 8 > file.size()) {
        Fail(error, "The firmware image has no entry address or checksum");
        return std::nullopt;
    }
    image.entry = ReadU32(file, pos);
    const std::uint32_t stored = ReadU32(file, pos + 4);
    if (stored != checksum) {
        Fail(error, "The firmware image checksum does not match (damaged file?)");
        return std::nullopt;
    }
    if (image.sections.empty()) {
        Fail(error, "The firmware image has no sections");
        return std::nullopt;
    }
    return image;
}

std::vector<BootTransfer> BuildBootTransfers(const Fx3Image& image) {
    std::vector<BootTransfer> transfers;
    for (const Fx3Section& section : image.sections) {
        for (size_t offset = 0; offset < section.data.size(); offset += kBootChunkBytes) {
            const size_t n = std::min(kBootChunkBytes, section.data.size() - offset);
            const std::uint32_t address = section.address + static_cast<std::uint32_t>(offset);
            transfers.push_back({static_cast<std::uint16_t>(address & 0xFFFF), static_cast<std::uint16_t>(address >> 16),
                                 std::vector<std::uint8_t>(section.data.begin() + static_cast<std::ptrdiff_t>(offset),
                                                           section.data.begin() + static_cast<std::ptrdiff_t>(offset + n))});
        }
    }
    transfers.push_back({static_cast<std::uint16_t>(image.entry & 0xFFFF), static_cast<std::uint16_t>(image.entry >> 16), {}});   // run it
    return transfers;
}

} // namespace hl2::rx888
