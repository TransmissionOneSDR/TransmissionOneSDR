#include "hl2/wdsp/radio_extras.hpp"

#include <cmath>
#include <numbers>
#include <stdexcept>

extern "C" {
void create_divEXT(int id, int run, int nr, int size);
void destroy_divEXT(int id);
void xdivEXT(int id, int nsamples, double** in, double* out);
void SetEXTDIVOutput(int id, int output);
void SetEXTDIVRotate(int id, int nr, double* Irotate, double* Qrotate);
void create_eerEXT(int id, int run, int size, int rate, double mgain, double pgain, int rundelays, double mdelay, double pdelay, int amiq);
void destroy_eerEXT(int id);
void xeerEXTF(int id, float* inI, float* inQ, float* outI, float* outQ, float* outMI, float* outMQ, int mox, int size);
}

namespace hl2::wdsp {

DiversityMixer::DiversityMixer(int id, int receivers) : _id(id), _receivers(receivers) {
    if (id < 0 || id > 3 || receivers < 2 || receivers > 4) throw std::invalid_argument("DiversityMixer: id 0-3, 2 to 4 receivers");
    create_divEXT(_id, 1, _receivers, kMaxBlock);
    SetEXTDIVOutput(_id, _receivers);   // the sum of them all, rather than one on its own
    SetEXTDIVRotate(_id, _receivers, _i.data(), _q.data());
}

DiversityMixer::~DiversityMixer() { destroy_divEXT(_id); }

void DiversityMixer::SetRotation(int receiver, double gain, double phaseDegrees) {
    if (receiver < 0 || receiver >= _receivers) throw std::invalid_argument("DiversityMixer: no such receiver");
    const double radians = phaseDegrees * std::numbers::pi / 180.0;
    _i[receiver] = gain * std::cos(radians);
    _q[receiver] = gain * std::sin(radians);
    SetEXTDIVRotate(_id, _receivers, _i.data(), _q.data());
}

std::vector<double> DiversityMixer::Process(std::span<const std::vector<double>> inputs) {
    if (static_cast<int>(inputs.size()) != _receivers) throw std::invalid_argument("DiversityMixer: one block per receiver");
    const std::size_t length = inputs[0].size();
    if (length == 0 || length % 2 != 0 || length > 2u * kMaxBlock) throw std::invalid_argument("DiversityMixer: bad block length");
    std::array<std::vector<double>, 4> copies;
    std::array<double*, 4> pointers{};
    for (int r = 0; r < _receivers; ++r) {
        if (inputs[r].size() != length) throw std::invalid_argument("DiversityMixer: blocks differ in length");
        copies[r] = inputs[r];
        pointers[r] = copies[r].data();
    }
    std::vector<double> out(length, 0.0);
    xdivEXT(_id, static_cast<int>(length / 2), pointers.data(), out.data());
    return out;
}

EerSplitter::EerSplitter(int id, int sampleRate) : _id(id) {
    if (id < 0 || id > 1 || sampleRate <= 0) throw std::invalid_argument("EerSplitter: id 0 or 1 and a sample rate");
    create_eerEXT(_id, 1, kMaxBlock, sampleRate, 1.0, 1.0, 0, 0.0, 0.0, 0);   // last: 0 = phase only
}

EerSplitter::~EerSplitter() { destroy_eerEXT(_id); }

EerSplitter::Result EerSplitter::Process(std::span<const float> i, std::span<const float> q) {
    if (i.empty() || i.size() != q.size() || i.size() > kMaxBlock) throw std::invalid_argument("EerSplitter: bad block");
    std::vector<float> inI(i.begin(), i.end()), inQ(q.begin(), q.end());
    Result r{std::vector<float>(i.size()), std::vector<float>(i.size()), std::vector<float>(i.size()), std::vector<float>(i.size())};
    xeerEXTF(_id, inI.data(), inQ.data(), r.phaseI.data(), r.phaseQ.data(), r.modulationI.data(), r.modulationQ.data(), 1, static_cast<int>(i.size()));
    return r;
}

}  // namespace hl2::wdsp
