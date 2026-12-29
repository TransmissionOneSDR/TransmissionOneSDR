/* SPDX-License-Identifier: GPL-3.0-or-later
   Ported from dumpvdl2, Copyright (c) 2017-2023 Tomasz Lemiech <szpajder@gmail.com>. Changed 2026-12-22 for Transmission One SDR:
   one channel, C++, fed with 192 kHz samples, no glib or libacars. */
#include "hl2/vdl2/decoder.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <numbers>
#include <string>

#include "hl2/rx888/ddc.hpp"   // DesignLowPass

extern "C" {
void* init_rs_char(int symsize, int gfpoly, int fcr, int prim, int nroots, int pad);
void free_rs_char(void* rs);
int decode_rs_char(void* rs, unsigned char* data, int* erasurePositions, int erasures);
}

namespace hl2::vdl2 {

namespace {

constexpr int kSps = 10;                 // samples per symbol, at 105 kHz
constexpr int kPreamble = 16;            // symbols
constexpr int kSyncLength = kPreamble * kSps;
constexpr int kSyncSkip = 3;
constexpr float kSyncThreshold = 4.0f;
constexpr float kNoSync = 1000.0f;
constexpr int kRsData = 249, kRsBlock = 255, kRsParity = kRsBlock - kRsData;
constexpr int kHeaderBits = 25, kLengthBits = 17, kCheckBits = 5;
constexpr std::uint32_t kMaxBits = 0x3FFF, kMaxBitsCorrected = 0x1FFF;
constexpr float kPi = std::numbers::pi_v<float>;

constexpr std::uint32_t kH[kCheckBits] = {0b0000000011111111111110000, 0b0011111100001111111101000, 0b1100011100110000111100100,
                                          0b1101101101010011001100010, 0b0110100111100101010100001};
constexpr std::uint32_t kSyndrome[1 << kCheckBits] = {
    0b0000000000000000000000000, 0b0000000000000000000000001, 0b0000000000000000000000010, 0b0100000000000000000000100,
    0b0000000000000000000000100, 0b0100000000000000000000010, 0b1000000000000000000000000, 0b0100000000000000000000000,
    0b0000000000000000000001000, 0b0010000000000000000000000, 0b0001000000000000000000000, 0b0000100000000000000000000,
    0b0000010000000000000000000, 0b1000100000000000000000000, 0b0000001000000000000000000, 0b0000000100000000000000000,
    0b0000000000000000000010000, 0b0000000010000000000000000, 0b0100000000100000000000000, 0b0000000001000000000000000,
    0b0100000001000000000000000, 0b0000000000100000000000000, 0b0000000000010000000000000, 0b1000000010000000000000000,
    0b0000000000001000000000000, 0b0000000000000100000000000, 0b0000000000000010000000000, 0b0000000000000001000000000,
    0b0000000000000000100000000, 0b0000000000000000010000000, 0b0000000000000000001000000, 0b0000000000000000000100000};

int ParityOctets(std::uint32_t blockLength) {
    return blockLength < 3 ? 0 : blockLength < 31 ? 2 : blockLength < 68 ? 4 : 6;
}

std::uint32_t Reverse(std::uint32_t v, int bits) {
    std::uint32_t r = 0;
    for (int i = 0; i < bits; ++i) r |= ((v >> i) & 1u) << (bits - 1 - i);
    return r;
}

// Row by row into the Reed-Solomon blocks, as dumpvdl2's deinterleave().
bool Deinterleave(const std::vector<std::uint8_t>& in, std::uint32_t rows, std::vector<std::array<std::uint8_t, kRsBlock>>& out,
                  std::uint32_t width, std::uint32_t offset) {
    const auto length = static_cast<std::uint32_t>(in.size());
    if (rows == 0 || width == 0 || width + offset > kRsBlock || length > rows * width) return false;
    std::uint32_t last = length % width;
    if (last == 0) last = width;
    if (rows > 1 && length - last < (rows - 1) * width) return false;
    last += offset;
    std::uint32_t row = 0, column = offset;
    for (std::uint32_t i = 0; i < length; ++i) {
        if (row == rows - 1 && column >= last) {
            out[row][column] = 0;
            row = 0;
            ++column;
        }
        out[row++][column] = in[i];
        if (row == rows) {
            row = 0;
            ++column;
        }
    }
    return true;
}

// The link's frame check: the register left after the data and its two check octets.
bool CheckFrame(const std::vector<std::uint8_t>& frame) {
    std::uint16_t crc = 0xFFFF;
    for (const std::uint8_t byte : frame) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = static_cast<std::uint16_t>((crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1);
    }
    return crc == 0xF0B8;
}

} // namespace

struct Decoder::Impl {
    // 192 kHz -> 105 kHz: up 35, filter, down 64.
    static constexpr int kUp = 35, kDown = 64;
    std::vector<float> taps;
    std::size_t perPhase = 0;
    std::vector<std::complex<float>> history;
    std::size_t at = 0;
    int phase = 0;
    double mix = 0.0;

    // Frame synchronisation and symbols.
    std::array<float, kSyncLength> sync{};
    int syncAt = 0;
    int clock = 0;
    bool inBurst = false;
    float error[3] = {kNoSync, kNoSync, kNoSync};
    float previousStep = 0.0f, step = 0.0f, previousPhi = 0.0f;

    // The burst.
    std::vector<std::uint8_t> bits;
    std::uint16_t lfsr = 0x6959;
    bool haveHeader = false;
    std::size_t wantedBits = kHeaderBits;
    std::uint32_t dataBits = 0, dataOctets = 0, blocks = 0, lastBlock = 0, parityOctets = 0;

    void* rs = init_rs_char(8, 0x187, 120, 1, kRsParity, 0);
    std::uint64_t frames = 0;

    Impl() {
        taps = hl2::rx888::DesignLowPass(192000.0 * kUp, 8000.0, 17000.0, 50.0);
        perPhase = (taps.size() + kUp - 1) / kUp;
        taps.resize(perPhase * kUp, 0.0f);
        history.assign(perPhase * 2, {});
    }
    ~Impl() { free_rs_char(rs); }

    void Reset() {
        bits.clear();
        lfsr = 0x6959;
        haveHeader = false;
        wantedBits = kHeaderBits;
        clock = 0;
        inBurst = false;
        error[1] = error[2] = kNoSync;
    }

    bool GotSync() {
        static constexpr int kEighths[kPreamble] = {0, 3, -3, 1, 1, 2, 0, 4, -3, 4, -2, 3, 1, -2, -3, 0};
        float values[kPreamble];
        float mean = 0.0f, unwrap = 0.0f, previous = 0.0f;
        for (int i = 0; i < kPreamble; ++i) {
            const float current = sync[static_cast<std::size_t>((syncAt + (i + 1) * kSps) % kSyncLength)] - static_cast<float>(kEighths[i]) * kPi / 4.0f;
            if (i) {
                const float difference = current - previous;
                if (difference > kPi) unwrap -= 2.0f * kPi;
                else if (difference < -kPi) unwrap += 2.0f * kPi;
            }
            previous = current;
            values[i] = current + unwrap;
            mean += values[i];
        }
        mean /= kPreamble;
        // A frequency offset makes the error climb steadily: take the slope out.
        float slope = 0.0f, spread = 0.0f;
        for (int i = 0; i < kPreamble; ++i) {
            const float x = static_cast<float>(i) - (kPreamble - 1) / 2.0f;
            slope += x * (values[i] - mean);
            spread += x * x;
        }
        slope /= spread;
        error[0] = 0.0f;
        for (int i = 0; i < kPreamble; ++i) {
            const float e = values[i] - mean - slope * (static_cast<float>(i) - (kPreamble - 1) / 2.0f);
            error[0] += e * e;
        }
        if (error[1] < kSyncThreshold && error[0] > error[1]) {   // just past the best match
            const float x = static_cast<float>(clock), d = kSyncSkip;
            const float denominator = d * 2 * d * (-d);
            const float y1 = error[2], y2 = error[1], y3 = error[0];
            const float a = (x * (y2 - y1) + (x - d) * (y1 - y3) + (x - 2 * d) * (y3 - y2)) / denominator;
            const float b = (x * x * (y1 - y2) + (x - d) * (x - d) * (y3 - y1) + (x - 2 * d) * (x - 2 * d) * (y2 - y3)) / denominator;
            const float vertex = std::clamp(-b / (2 * a), static_cast<float>(-kSps), static_cast<float>(kSps));
            clock = -static_cast<int>(std::lround(vertex));
            const int point = ((syncAt - clock) % kSyncLength + kSyncLength) % kSyncLength;
            previousPhi = sync[static_cast<std::size_t>(point)];
            step = previousStep;
            error[1] = error[2] = kNoSync;
            return true;
        }
        error[2] = error[1];
        error[1] = error[0];
        previousStep = slope;
        return false;
    }

    void Sample(std::complex<float> z, std::vector<hl2::acars::Message>& out) {
        if (!inBurst) {
            syncAt = (syncAt + 1) % kSyncLength;
            sync[static_cast<std::size_t>(syncAt)] = std::arg(z);
            if (++clock < kSyncSkip) return;
            clock = 0;
            if (GotSync()) inBurst = true;
            return;
        }
        if (++clock < kSps) return;
        clock = 0;
        const float phi = std::arg(z);
        const int symbol = (static_cast<int>(std::lround((phi - previousPhi - step) / (kPi / 4.0f))) % 8 + 8) % 8;
        previousPhi = phi;
        static constexpr std::uint8_t kGray[8] = {0, 1, 3, 2, 6, 7, 5, 4};
        for (int b = 2; b >= 0; --b) {
            const std::uint8_t scramble = (lfsr ^ (lfsr >> 14)) & 1;
            lfsr = static_cast<std::uint16_t>((lfsr >> 1) | (scramble << 14));
            bits.push_back(static_cast<std::uint8_t>(((kGray[symbol] >> b) & 1) ^ scramble));
        }
        if (bits.size() < wantedBits) return;
        if (!haveHeader) {
            if (!Header()) Reset();
        } else {
            Data(out);
            Reset();
        }
    }

    bool Header() {
        std::uint32_t header = 0;
        for (int i = 0; i < kHeaderBits; ++i) header |= static_cast<std::uint32_t>(bits[static_cast<std::size_t>(i)]) << (kHeaderBits - 1 - i);
        constexpr std::uint32_t kUsed = ~(~0u << (kLengthBits + kCheckBits));
        header &= kUsed;
        std::uint32_t syndrome = 0;
        for (int i = 0; i < kCheckBits; ++i) syndrome |= (static_cast<std::uint32_t>(std::popcount(header & kH[i])) & 1u) << (kCheckBits - 1 - i);
        header ^= kSyndrome[syndrome];
        if ((header & kUsed) != header) return false;
        dataBits = Reverse((header >> kCheckBits) & ~(~0u << kLengthBits), kLengthBits);
        if ((syndrome != 0 && dataBits > kMaxBitsCorrected) || dataBits > kMaxBits) return false;
        dataOctets = (dataBits + 7) / 8;
        blocks = dataOctets / kRsData;
        parityOctets = blocks * kRsParity;
        lastBlock = dataOctets % kRsData;
        if (lastBlock) ++blocks;
        parityOctets += static_cast<std::uint32_t>(ParityOctets(lastBlock));
        if (!lastBlock) lastBlock = kRsData;
        if (parityOctets == 0) return false;
        wantedBits = kHeaderBits + 8 * static_cast<std::size_t>(dataOctets + parityOctets);
        haveHeader = true;
        return true;
    }

    std::uint8_t Octet(std::size_t& from) const {   // lowest bit first
        std::uint8_t value = 0;
        for (int i = 0; i < 8; ++i) value |= static_cast<std::uint8_t>(bits[from++] << i);
        return value;
    }

    void Data(std::vector<hl2::acars::Message>& out) {
        std::size_t from = kHeaderBits;
        std::vector<std::uint8_t> data(dataOctets), parity(parityOctets);
        for (auto& v : data) v = Octet(from);
        for (auto& v : parity) v = Octet(from);
        std::vector<std::array<std::uint8_t, kRsBlock>> table(blocks);
        if (!Deinterleave(data, blocks, table, kRsData, 0)) return;
        const std::uint32_t parityRows = ParityOctets(lastBlock) == 0 ? blocks - 1 : blocks;
        if (!Deinterleave(parity, parityRows, table, kRsParity, kRsData)) return;

        std::vector<std::uint8_t> stream;   // corrected data, as bits
        for (std::uint32_t r = 0; r < blocks; ++r) {
            const int sent = r == blocks - 1 ? ParityOctets(lastBlock) : kRsParity;
            if (sent) {   // the parity octets that were not sent are known to be missing
                int erasures[kRsParity];
                const int missing = kRsParity - sent;
                for (int i = 0; i < missing; ++i) erasures[i] = kRsData + sent + i;
                if (decode_rs_char(rs, table[r].data(), missing ? erasures : nullptr, missing) < 0) return;
            }
            const std::uint32_t octets = r == blocks - 1 ? lastBlock : kRsData;
            for (std::uint32_t i = 0; i < octets; ++i)
                for (int b = 0; b < 8; ++b) stream.push_back((table[r][i] >> b) & 1u);
        }
        if (dataBits < stream.size()) stream.resize(dataBits);

        // Frames between 01111110 flags, with the 0 the sender put after five 1s taken out again.
        std::vector<std::uint8_t> frameBits;
        int ones = 0;
        for (const std::uint8_t bit : stream) {
            if (bit) {
                if (++ones > 6) return;
                frameBits.push_back(1);
                continue;
            }
            if (ones == 5) {
                ones = 0;
                continue;
            }
            frameBits.push_back(0);
            if (ones == 6) {   // a flag: its eight bits are at the end of frameBits
                frameBits.resize(frameBits.size() >= 8 ? frameBits.size() - 8 : 0);
                if (!frameBits.empty() && frameBits.size() % 8 == 0) Frame(frameBits, out);
                frameBits.clear();
            }
            ones = 0;
        }
    }

    void Frame(const std::vector<std::uint8_t>& frameBits, std::vector<hl2::acars::Message>& out) {
        std::vector<std::uint8_t> frame(frameBits.size() / 8);
        for (std::size_t i = 0; i < frameBits.size(); ++i) frame[i / 8] |= static_cast<std::uint8_t>(frameBits[i] << (i % 8));
        if (frame.size() < 11 || !CheckFrame(frame)) return;
        ++frames;
        frame.resize(frame.size() - 2);
        // Two four-octet addresses, the control octet, then for ACARS: FF FF 01.
        if ((frame[8] & 1) != 0 || frame.size() < 9 + 3 + 12 || frame[9] != 0xFF || frame[10] != 0xFF || frame[11] != 0x01) return;
        const std::uint32_t source = Reverse((frame[4] >> 1) | (static_cast<std::uint32_t>(frame[5]) << 6) | (static_cast<std::uint32_t>(frame[6]) << 13)
                                                 | (static_cast<std::uint32_t>(frame[7] & 0xFE) << 20),
                                             28);
        const std::uint8_t* body = frame.data() + 12;   // mode, registration, acknowledgement, label, block, STX, text
        const std::size_t length = frame.size() - 12;
        std::size_t end = length;
        for (std::size_t i = 12; i < length; ++i)
            if ((body[i] & 0x7F) == 0x03 || (body[i] & 0x7F) == 0x17) end = i;
        const auto text = [body, length](std::size_t a, std::size_t b) {
            std::string s;
            for (std::size_t i = a; i < b && i < length; ++i) {
                const char c = static_cast<char>(body[i] & 0x7F);
                s += c >= 32 && c < 127 ? c : ' ';
            }
            return s;
        };
        hl2::acars::Message m;
        m.aircraft = text(1, 8);
        m.aircraft.erase(0, m.aircraft.find_first_not_of(". "));
        if (((source >> 24) & 7) == 1) {   // sent by an aircraft: add its 24-bit address
            static constexpr char kHex[] = "0123456789ABCDEF";
            std::string address;
            for (int shift = 20; shift >= 0; shift -= 4) address += kHex[(source >> shift) & 15];
            m.aircraft += (m.aircraft.empty() ? "" : " ") + address;
        }
        m.label = text(9, 11);
        if (length > 13 && (body[12] & 0x7F) == 0x02) m.text = text(13, end);
        out.push_back(std::move(m));
    }
};

Decoder::Decoder() : _impl(std::make_unique<Impl>()) {}
Decoder::~Decoder() = default;
std::uint64_t Decoder::Frames() const { return _impl->frames; }

void Decoder::Feed(std::span<const hl2::protocol2::IqSampleF> samples, std::vector<hl2::acars::Message>& out) {
    Impl& s = *_impl;
    const std::size_t n = s.perPhase;
    for (const auto& sample : samples) {
        // Bring the channel down from +50 kHz.
        const std::complex<float> turn = std::polar(1.0f, static_cast<float>(-s.mix));
        s.mix += 2.0 * std::numbers::pi * kOffsetHz / 192000.0;
        if (s.mix > 2.0 * std::numbers::pi) s.mix -= 2.0 * std::numbers::pi;
        s.history[s.at] = s.history[s.at + n] = std::complex<float>(sample.i, sample.q) * turn;
        s.at = (s.at + 1) % n;
        for (; s.phase < Impl::kUp; s.phase += Impl::kDown) {
            std::complex<float> sum{};
            const std::complex<float>* newest = &s.history[s.at + n - 1];
            for (std::size_t t = 0; t < n; ++t) sum += s.taps[t * Impl::kUp + static_cast<std::size_t>(s.phase)] * newest[-static_cast<std::ptrdiff_t>(t)];
            s.Sample(sum * static_cast<float>(Impl::kUp), out);
        }
        s.phase -= Impl::kUp;
    }
}

} // namespace hl2::vdl2
