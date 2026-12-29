#include "wspr_rx_controller.hpp"

#include <chrono>
#include <cmath>
#include <fstream>

#include "hl2/wspr/wspr_decoder.hpp"

namespace hl2::gui {

namespace {
// 120 seconds (2 minutes) - WSPR's own slot period (see this file's own
// header remarks). Epoch 0 is an even minute, so this stays aligned to
// real even-UTC-minute WSPR slot boundaries without any extra offset,
// same reasoning as Ft8RxController's own SlotStart.
int64_t SlotStart(int64_t epochSeconds, bool wspr15 = false) {
    const int64_t length = wspr15 ? 900 : 120;   // WSPR-15 slots start on the quarter hours, which epoch 0 also is
    return (epochSeconds / length) * length;
}

} // namespace

WsprRxController::WsprRxController(int inputSampleRateHz) : _resampler(inputSampleRateHz, kDecodeSampleRateHz) {
    _thread = std::thread([this] { RxLoop(); });
}

WsprRxController::~WsprRxController() {
    _stopping.store(true);
    _queueCv.notify_all();
    if (_thread.joinable()) _thread.join();
}

void WsprRxController::PushAudio(const float* samples, size_t count) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
    PushAudioImpl(samples, count, now, /*source=*/0);
}

void WsprRxController::PushAudio(const float* samples, size_t count, int64_t nowEpochMillis) {
    PushAudioImpl(samples, count, nowEpochMillis, /*source=*/0);
}

void WsprRxController::PushAudioFromSource(const float* samples, size_t count, int source) {
    const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
    PushAudioImpl(samples, count, now, source);
}

void WsprRxController::PushAudioFromSource(const float* samples, size_t count, int source, int64_t nowEpochMillis) {
    PushAudioImpl(samples, count, nowEpochMillis, source);
}

void WsprRxController::PushAudioImpl(const float* samples, size_t count, int64_t nowEpochMillis, int source) {
    const bool wspr15 = _wspr15.load();
    const int64_t nowSlot = SlotStart(nowEpochMillis / 1000, wspr15);
    const double dialNow = _dialMhz.load();

    std::vector<float> resampled;
    _resampler.Process(std::span<const float>(samples, count), resampled);

    std::vector<float> finishedBuffer;
    int64_t finishedSlot = -1;
    double finishedDial = 0.0;
    bool finishedWspr15 = false;
    {
        std::lock_guard lock(_bufferMutex);
        if (_currentSlotEpochSeconds < 0) {
            // First ever call: just start tracking the current slot, no
            // prior buffer to finalize (it would be a meaningless partial
            // slot with no defined start).
            _currentSlotEpochSeconds = nowSlot;
            _currentSlotSource = source;
            _slotDialMhz = dialNow;
            _slotWspr15 = wspr15;
        } else if (nowSlot != _currentSlotEpochSeconds) {
            if (!_discardCurrentSlot) {
                finishedBuffer = std::move(_slotBuffer);
                finishedSlot = _currentSlotEpochSeconds;
                finishedDial = _slotDialMhz;
                finishedWspr15 = _slotWspr15;
            }
            _discardCurrentSlot = false;
            _slotBuffer.clear();
            _currentSlotEpochSeconds = nowSlot;
            _currentSlotSource = source;
            _slotDialMhz = dialNow;
            _slotWspr15 = wspr15;
        } else if (source != _currentSlotSource) {
            // Source switched mid-slot (e.g. MainWindow's "Use RX2"
            // toggle) - discard whatever this slot had accumulated from
            // the OLD source rather than appending this call's audio
            // onto it, which would otherwise splice two receivers' audio
            // into one decode attempt. Not finalized/queued for decode:
            // an incomplete, abandoned slot, same as if nothing had been
            // pushed for it yet.
            _slotBuffer.clear();
            _currentSlotSource = source;
        }
        _slotBuffer.insert(_slotBuffer.end(), resampled.begin(), resampled.end());
    }

    if (finishedSlot >= 0) FinalizeSlot(finishedSlot, std::move(finishedBuffer), finishedDial, finishedWspr15);
}

void WsprRxController::FinalizeSlot(int64_t finishedSlotEpochSeconds, std::vector<float> samples, double dialMhz, bool wspr15) {
    if (samples.empty()) return; // nothing accumulated (e.g. controller just started)
    std::lock_guard lock(_queueMutex);
    _completedSlots.push_back(CompletedSlot{finishedSlotEpochSeconds, std::move(samples), dialMhz, wspr15});
    _queueCv.notify_one();
}

void WsprRxController::SetDecodeCallback(std::function<void(std::vector<WsprDecode>)> callback) {
    std::lock_guard lock(_callbackMutex);
    _onDecode = std::move(callback);
}

void WsprRxController::SetCallListFile(const std::string& path) {
    std::lock_guard lock(_hashMutex);
    _callListPath = path;
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        const auto space = line.find(' ');
        const std::string call = line.substr(0, space);
        const std::string locator = space == std::string::npos ? std::string{} : line.substr(space + 1);
        if (!call.empty() && call.size() <= 12) _hashes.Remember(call, locator);
    }
}

void WsprRxController::SetWspr15(bool wspr15) {
    if (_wspr15.exchange(wspr15) == wspr15) return;
    std::lock_guard lock(_bufferMutex);
    _slotBuffer.clear();
    _discardCurrentSlot = false;
    _currentSlotEpochSeconds = -1;   // start tracking afresh on the new slot grid
}

void WsprRxController::SetDialFrequencyMhz(double mhz) {
    const double previous = _dialMhz.exchange(mhz);
    if (previous == mhz) return;
    // A retune part-way through a slot: what has been recorded is a mixture of two frequencies, so it must not be decoded and filed
    // under either. Forget it and wait for the next slot to begin.
    std::lock_guard lock(_bufferMutex);
    if (_currentSlotEpochSeconds < 0 || _slotDialMhz == 0.0) {
        _slotDialMhz = mhz;
        return;
    }
    if (std::fabs(_slotDialMhz - mhz) <= 1e-6) return;
    // Where in the slot the move happened decides what it costs. In the first few seconds nothing of a signal has arrived yet, so the
    // slot simply belongs to the new frequency. In the last few seconds the transmissions are over (they end about 112 s into a 2-minute
    // slot, 886 s into a 15-minute one), so the slot keeps the frequency it began on - this is when band hopping moves. In between, what
    // is recorded is a mixture of two frequencies, so it is forgotten rather than decoded and filed under either.
    const size_t seconds = _slotBuffer.size() / kDecodeSampleRateHz;
    const size_t slotSeconds = _slotWspr15 ? 900 : 120;
    if (seconds < 3) {
        _slotDialMhz = mhz;
    } else if (seconds + 6 < slotSeconds) {
        _slotBuffer.clear();
        _slotDialMhz = mhz;
        _discardCurrentSlot = true;
    }
}

void WsprRxController::SetFrequencySearchRange(double minHz, double maxHz, double stepHz) {
    _freqMinHz.store(minHz);
    _freqMaxHz.store(maxHz);
    _freqStepHz.store(stepHz);
}

void WsprRxController::SetTimeSearchWindow(double windowSeconds, double stepSeconds) {
    _timeWindowSeconds.store(windowSeconds);
    _timeStepSeconds.store(stepSeconds);
}

void WsprRxController::RxLoop() {
    while (true) {
        CompletedSlot slot;
        {
            std::unique_lock lock(_queueMutex);
            _queueCv.wait(lock, [this] { return !_completedSlots.empty() || _stopping.load(); });
            if (_stopping.load()) return;   // no one wants what is still waiting, and whoever is closing us is waiting
            if (_completedSlots.empty()) continue;
            slot = std::move(_completedSlots.front());
            _completedSlots.pop_front();
        }

        // Decoding (the sync search in particular) happens here, off the
        // audio callback and off PushAudio's own caller, same reasoning as
        // Ft8RxController::RxLoop - a slow decode (this one can genuinely
        // take several seconds; see this file's own header remarks) never
        // risks audio underruns, it just means this slot's result arrives
        // a little later.
        hl2::wspr::WsprDecoderOptions options;
        options.wspr15 = slot.wspr15;
        options.osdDepth = _deepDepth.load();
        if (!slot.wspr15) {
            options.minOffsetHz = _freqMinHz.load() - 1500.0;
            options.maxOffsetHz = _freqMaxHz.load() - 1500.0;
        }   // WSPR-15 always searches its whole 37 Hz sub-band
        std::vector<hl2::wspr::WsprSlotDecode> decoded;
        {
            std::lock_guard lock(_hashMutex);
            const size_t known = _hashes.Size();
            decoded = hl2::wspr::DecodeWsprSlot(slot.samples, _hashes, options);
            if (!_callListPath.empty() && _hashes.Size() != known) {
                std::ofstream out(_callListPath, std::ios::trunc);
                for (const auto& call : _hashes.Calls()) {
                    const std::string locator = _hashes.Locator(call);
                    out << call << (locator.empty() ? "" : " " + locator) << "\n";
                }
            }
        }

        std::function<void(std::vector<WsprDecode>)> callback;
        {
            std::lock_guard lock(_callbackMutex);
            callback = _onDecode;
        }
        if (!callback) continue;
        std::vector<WsprDecode> out;
        out.reserve(decoded.size());
        for (const auto& d : decoded) {
            out.push_back(WsprDecode{slot.epochSeconds, d.message, d.centerHz, d.snrDb, d.driftHz, d.dtSeconds, slot.dialMhz, slot.wspr15, d.deepDecode});
        }
        callback(std::move(out));
    }
}

} // namespace hl2::gui
