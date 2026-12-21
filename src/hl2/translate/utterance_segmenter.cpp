#include "hl2/translate/utterance_segmenter.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::translate {

namespace {
double FrameDb(std::span<const float> frame) {
    double sum = 0.0;
    for (float s : frame) sum += static_cast<double>(s) * s;
    const double mean = frame.empty() ? 0.0 : sum / static_cast<double>(frame.size());
    // A NaN/inf sample (a broken audio source) must read as silence: a NaN level would poison the noise floor for good, after which no speech is ever detected.
    if (!std::isfinite(mean)) return -120.0;
    return 10.0 * std::log10(mean + 1e-12);
}
} // namespace

UtteranceSegmenter::UtteranceSegmenter(const SegmenterParams& params) : _p(params) {
    _frameSamples = std::max<std::size_t>(1, static_cast<std::size_t>(_p.sampleRateHz * _p.frameMs / 1000.0));
    auto frames = [this](double ms) { return static_cast<std::size_t>(std::ceil(ms / _p.frameMs)); };
    _preRollFrames = frames(_p.preRollMs);
    _hangoverFrames = std::max<std::size_t>(1, frames(_p.hangoverMs));
    _minSpeechFrames = std::max<std::size_t>(1, frames(_p.minSpeechMs));
    _maxFrames = std::max<std::size_t>(1, frames(_p.maxUtteranceSec * 1000.0));
    _longFrames = std::max<std::size_t>(1, frames(_p.longUtteranceSec * 1000.0));
    _longHangoverFrames = std::max<std::size_t>(1, frames(_p.longHangoverMs));
    _cutSearchFrames = std::max<std::size_t>(1, frames(_p.cutSearchSec * 1000.0));
    _partial.reserve(_frameSamples);
}

void UtteranceSegmenter::Reset() {
    _partial.clear();
    _preRoll.clear();
    _utterance.clear();
    _pending.clear();
    _frameDbs.clear();
    _inSpeech = false;
    _aboveStart = 0;
    _silentFrames = 0;
    _speechFrames = 0;
    _frameCount = 0;
    _floorDb = -80.0;
    _floorInitialised = false;
}

void UtteranceSegmenter::Push(std::span<const float> pcm, std::vector<std::vector<float>>& out) {
    for (float sample : pcm) {
        _partial.push_back(sample);
        if (_partial.size() == _frameSamples) {
            ProcessFrame(_partial, out);
            _partial.clear();
        }
    }
}

void UtteranceSegmenter::Flush(std::vector<std::vector<float>>& out) {
    if (_inSpeech) CloseUtterance(out);
    _pending.clear();
    _aboveStart = 0;
    _partial.clear();
    // Without this, stale pre-roll frames captured before the flush would
    // get spliced onto the front of the NEXT utterance (see ProcessFrame's
    // own unconditional _preRoll drain) once segmentation resumes.
    _preRoll.clear();
}

void UtteranceSegmenter::ProcessFrame(std::span<const float> frame, std::vector<std::vector<float>>& out) {
    const double db = FrameDb(frame);
    if (!_floorInitialised) {
        _floorDb = db;
        _floorInitialised = true;
    }

    const double startThreshold = std::max(_floorDb + _p.startAboveFloorDb, _p.minAbsoluteDb);
    const double endThreshold = std::max(_floorDb + _p.endAboveFloorDb, _p.minAbsoluteDb);

    if (!_inSpeech) {
        // Noise floor: drops at once to any quieter frame, rises only slowly (so speech cannot drag it up).
        if (db < _floorDb) {
            _floorDb = db;
        } else {
            _floorDb += _p.floorRiseDbPerSec * (_p.frameMs / 1000.0);
            _floorDb = std::min(_floorDb, db);
        }

        if (db > startThreshold) {
            _pending.emplace_back(frame.begin(), frame.end());
            if (++_aboveStart >= _p.startFrames) {
                // Confirmed: begin the utterance with the pre-roll, then the loud frames that confirmed it.
                _inSpeech = true;
                _frameDbs.clear();
                _utterance.clear();
                _frameCount = 0;
                for (const auto& quiet : _preRoll) {
                    _utterance.insert(_utterance.end(), quiet.begin(), quiet.end());
                    _frameDbs.push_back(static_cast<float>(FrameDb(quiet)));
                    ++_frameCount;
                }
                _preRoll.clear();
                for (const auto& loud : _pending) {
                    _utterance.insert(_utterance.end(), loud.begin(), loud.end());
                    _frameDbs.push_back(static_cast<float>(FrameDb(loud)));
                    ++_frameCount;
                }
                _speechFrames = _pending.size();
                _pending.clear();
                _aboveStart = 0;
                _silentFrames = 0;
            }
        } else {
            // A brief blip that did not last: treat its frames as ordinary background.
            for (auto& blip : _pending) {
                _preRoll.push_back(std::move(blip));
                if (_preRoll.size() > _preRollFrames) _preRoll.pop_front();
            }
            _pending.clear();
            _aboveStart = 0;
            _preRoll.emplace_back(frame.begin(), frame.end());
            if (_preRoll.size() > _preRollFrames) _preRoll.pop_front();
        }
        return;
    }

    // In speech.
    _utterance.insert(_utterance.end(), frame.begin(), frame.end());
    ++_frameCount;
    _frameDbs.push_back(static_cast<float>(db));
    if (db > endThreshold) {
        ++_speechFrames;
        _silentFrames = 0;
    } else {
        ++_silentFrames;
    }
    const std::size_t hangover = _frameCount >= _longFrames ? _longHangoverFrames : _hangoverFrames;
    if (_silentFrames >= hangover) {
        CloseUtterance(out);
    } else if (_frameCount >= _maxFrames) {
        SplitAtQuietest(out);
    }
}

void UtteranceSegmenter::CloseUtterance(std::vector<std::vector<float>>& out) {
    // Keep only a short tail of the trailing silence.
    const std::size_t keepTail = std::min<std::size_t>(_silentFrames, 4) * _frameSamples;
    const std::size_t trailing = _silentFrames * _frameSamples;
    if (trailing > keepTail && _utterance.size() >= trailing - keepTail) _utterance.resize(_utterance.size() - (trailing - keepTail));

    if (_speechFrames >= _minSpeechFrames) out.push_back(std::move(_utterance));
    _utterance = {};
    _inSpeech = false;
    _silentFrames = 0;
    _frameDbs.clear();
    _speechFrames = 0;
    _frameCount = 0;
    _preRoll.clear();
}

void UtteranceSegmenter::SplitAtQuietest(std::vector<std::vector<float>>& out) {
    // Cut where the talker was quietest during the last few seconds (never in the final few frames, so the next utterance is not
    // a sliver): the cut falls in a breath or between words, and the speech carries straight on into the next utterance.
    const std::size_t n = _frameDbs.size();
    const std::size_t guard = 5;
    std::size_t first = n > _cutSearchFrames ? n - _cutSearchFrames : 0;
    std::size_t cut = n - 1;
    if (n > guard + 1 && first < n - guard) {
        float lowest = 1e9f;
        cut = first;
        for (std::size_t i = first; i < n - guard; ++i) {
            // Average over three frames so a single dip is not mistaken for a pause.
            const float level = (_frameDbs[i] + _frameDbs[i > 0 ? i - 1 : i] + _frameDbs[i + 1]) / 3.0f;
            if (level < lowest) { lowest = level; cut = i; }
        }
    }
    const std::size_t head = std::min(_utterance.size(), (cut + 1) * _frameSamples);
    std::vector<float> firstPart(_utterance.begin(), _utterance.begin() + static_cast<std::ptrdiff_t>(head));
    std::vector<float> rest(_utterance.begin() + static_cast<std::ptrdiff_t>(head), _utterance.end());
    std::vector<float> restDbs(_frameDbs.begin() + static_cast<std::ptrdiff_t>(std::min(_frameDbs.size(), cut + 1)), _frameDbs.end());

    if (_speechFrames >= _minSpeechFrames) out.push_back(std::move(firstPart));
    _utterance = std::move(rest);
    _frameDbs = std::move(restDbs);
    _frameCount = _frameDbs.size();
    _speechFrames = _frameCount; // the rest is the continuation of speech
    _silentFrames = 0;
}

} // namespace hl2::translate
