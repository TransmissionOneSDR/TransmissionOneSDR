#include "hl2/audio/rx_assist.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::audio {

WhistleTracker::Changes WhistleTracker::Update(std::span<const double> seenHz) {
    const auto same = [](double a, double b) { return std::abs(a - b) <= kSameHz; };
    std::vector<bool> heard(_tracks.size(), false);
    for (const double hz : seenHz) {
        if (std::any_of(_suppressed.begin(), _suppressed.end(), [&](double s) { return same(s, hz); })) continue;
        size_t k = 0;
        while (k < _tracks.size() && !same(_tracks[k].hz, hz)) ++k;
        if (k == _tracks.size()) {
            _tracks.push_back({hz});
            heard.push_back(true);
        } else {
            heard[k] = true;
            if (!_tracks[k].notched) _tracks[k].hz = hz; // the newest sighting is where the notch will go
        }
    }

    Changes changes;
    std::vector<Track> kept;
    size_t notched = 0;
    for (size_t k = 0; k < _tracks.size(); ++k) {
        Track track = _tracks[k];
        if (heard[k]) {
            ++track.seen;
            track.missed = 0;
        } else if (!track.notched || ++track.missed >= kAbsences) {
            if (track.notched) changes.remove.push_back(track.hz);
            continue;
        }
        if (track.notched) ++notched;
        kept.push_back(track);
    }
    for (Track& track : kept) {
        if (track.notched || track.seen < kSightings || notched >= kMost) continue;
        track.notched = true;
        ++notched;
        changes.add.push_back(track.hz);
    }
    _tracks = std::move(kept);
    return changes;
}

void WhistleTracker::Suppress(double hz) {
    Forget(hz);
    _suppressed.push_back(hz);
}

void WhistleTracker::Forget(double hz) {
    std::erase_if(_tracks, [hz](const Track& t) { return std::abs(t.hz - hz) <= kSameHz; });
}

void WhistleTracker::Reset() {
    _tracks.clear();
    _suppressed.clear();
}

bool AutoSquelchLevel::Update(double noiseDb) {
    if (!std::isfinite(noiseDb)) return false;
    const double wanted = noiseDb + kMarginDb;
    if (_set && std::abs(wanted - _thresholdDb) < kStepDb) return false;
    _set = true;
    _thresholdDb = wanted;
    return true;
}

void AutoNrDecider::Reset() {
    _known = false;
    _kind = AutoNrKind::None;
    _fresh = true;
    _pending = false;
}

void AutoNrDecider::SetNeuralAllowed(bool allowed) {
    _neuralAllowed = allowed;
    if (!allowed && _kind == AutoNrKind::Neural) _kind = _haveSnr && _lastSnrDb > _offAbove ? AutoNrKind::None : AutoNrKind::Nr2;
    if (!allowed && _pendingKind == AutoNrKind::Neural) _pending = false;
}

AutoNrKind AutoNrDecider::Wanted(double snrDb, AutoNrKind from) const {
    switch (from) {
    case AutoNrKind::None:
        if (_neuralAllowed && snrDb < _neuralBelow) return AutoNrKind::Neural;
        return snrDb < _onBelow ? AutoNrKind::Nr2 : AutoNrKind::None;
    case AutoNrKind::Nr2:
        if (_neuralAllowed && snrDb < _neuralBelow) return AutoNrKind::Neural;
        return snrDb > _offAbove ? AutoNrKind::None : AutoNrKind::Nr2;
    case AutoNrKind::Neural:
        if (snrDb > _offAbove) return AutoNrKind::None;
        return snrDb > _neuralOffAbove ? AutoNrKind::Nr2 : AutoNrKind::Neural;
    }
    return from;
}

void AutoNrDecider::SetLimits(double nr2OnBelow, double nr2OffAbove, double neuralOnBelow, double neuralOffAbove) {
    constexpr double kGap = 1.0;
    _neuralBelow = neuralOnBelow;
    _neuralOffAbove = std::max(neuralOffAbove, _neuralBelow + kGap);
    _onBelow = std::max(nr2OnBelow, _neuralOffAbove);
    _offAbove = std::max(nr2OffAbove, _onBelow + kGap);
}

double AutoNrDecider::NeuralStrengthFactor() const {
    if (!_haveSnr) return 1.0;
    return std::clamp(1.0 + (_neuralBelow - _lastSnrDb) / 20.0, 0.8, 1.4);
}

bool AutoNrDecider::Update(double snrDb) {
    if (!std::isfinite(snrDb)) return false;
    _lastSnrDb = snrDb;
    _haveSnr = true;
    if (_fresh) {
        const bool first = !_known;
        const AutoNrKind before = _kind;
        _known = true;
        _fresh = false;
        _kind = snrDb < (_onBelow + _offAbove) / 2.0 ? AutoNrKind::Nr2 : AutoNrKind::None;
        if (_neuralAllowed && snrDb < (_neuralBelow + _neuralOffAbove) / 2.0) _kind = AutoNrKind::Neural;
        return first || _kind != before;
    }
    const AutoNrKind wanted = Wanted(snrDb, _kind);
    if (wanted == _kind) {
        _pending = false;
        return false;
    }
    if (!_pending || _pendingKind != wanted) {
        _pending = true;
        _pendingKind = wanted;
        return false;
    }
    _pending = false;
    _kind = wanted;
    return true;
}

} // namespace hl2::audio
