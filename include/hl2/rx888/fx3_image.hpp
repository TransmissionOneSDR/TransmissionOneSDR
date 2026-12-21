#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The RX-888's FX3 USB chip starts with no program (USB id 04B4:00F3); the host sends it the firmware image "SDDC_FX3.img" through the
// chip's ROM bootloader, after which it restarts as 04B4:00F1. This file reads the image and turns it into the bootloader's control
// transfers. Cypress image layout: "CY", an image-control byte, an image-type byte (0xB0 = plain binary with checksum), then sections of
// [length in 32-bit words][load address][data] ended by a zero length, the program's entry address, and a 32-bit checksum (sum of all section data words).
// NOT yet tried against a real RX-888: written from the published image format and the common open loaders; the first real upload will tell.
namespace hl2::rx888 {

struct Fx3Section {
    std::uint32_t address = 0;
    std::vector<std::uint8_t> data;
};

struct Fx3Image {
    std::vector<Fx3Section> sections;
    std::uint32_t entry = 0;
};

[[nodiscard]] std::optional<Fx3Image> ParseFx3Image(std::span<const std::uint8_t> file, std::string* error = nullptr);

/// One vendor control transfer to the bootloader (bRequest 0xA0, host to device): the target address is split over wValue (low 16 bits) and wIndex
/// (high 16 bits). The last one has no data and jumps to the program's entry address.
struct BootTransfer {
    std::uint16_t value = 0;
    std::uint16_t index = 0;
    std::vector<std::uint8_t> data;
};
constexpr std::uint8_t kBootloaderRequest = 0xA0;
constexpr size_t kBootChunkBytes = 4096;

[[nodiscard]] std::vector<BootTransfer> BuildBootTransfers(const Fx3Image& image);

} // namespace hl2::rx888
