#pragma once

#include <atomic>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

#include "hl2/hf/navtex.hpp"
#include "hl2/hf/weather_fax.hpp"

// What the Weather Fax and NAVTEX window listens with. The receive thread feeds it RX1's audio; the window collects what came out.
namespace hl2::hf {

class Listener {
public:
    enum class Mode { Off, Fax, Navtex };

    /// Changing mode starts that decoder afresh; asking for the mode it is in leaves it running.
    void SetMode(Mode mode) {
        std::lock_guard lock(_mutex);
        if (mode == _mode.load()) return;
        _fax = mode == Mode::Fax ? std::make_unique<WeatherFax>() : nullptr;
        _navtex = mode == Mode::Navtex ? std::make_unique<NavtexDecoder>() : nullptr;
        if (_fax) _fax->SetSlantPpm(_ppm);
        _mode = mode;
    }
    void SetSlantPpm(double ppm) {
        std::lock_guard lock(_mutex);
        _ppm = ppm;
        if (_fax) _fax->SetSlantPpm(ppm);
    }
    void Feed(std::span<const float> audio) {
        if (_mode.load(std::memory_order_relaxed) == Mode::Off) return;
        std::lock_guard lock(_mutex);
        if (_fax) _fax->Process(audio, _lines);
        if (_navtex) _navtex->Process(audio, _text);
        if (_lines.size() > 600) _lines.erase(_lines.begin(), _lines.begin() + 100);   // nobody collecting
    }
    void Take(std::vector<std::vector<std::uint8_t>>& lines, std::string& text, bool& locked) {
        std::lock_guard lock(_mutex);
        lines.swap(_lines);
        _lines.clear();
        text.swap(_text);
        _text.clear();
        locked = _navtex && _navtex->Locked();
    }

private:
    std::mutex _mutex;
    std::atomic<Mode> _mode{Mode::Off};
    std::unique_ptr<WeatherFax> _fax;
    std::unique_ptr<NavtexDecoder> _navtex;
    std::vector<std::vector<std::uint8_t>> _lines;
    std::string _text;
    double _ppm = 0.0;
};

} // namespace hl2::hf
