#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hl2::swl {

/// One scheduled shortwave broadcast from the EiBi schedule (eibispace.de, a free list of international broadcasters).
struct EibiEntry {
    double khz = 0.0;
    int startMinute = 0;      ///< UTC minute of day the broadcast starts (0..1439).
    int endMinute = 0;        ///< UTC minute of day it ends (1..1440); not after start when it runs past midnight.
    uint8_t dayMask = 0x7F;   ///< Bit 0 = Monday ... bit 6 = Sunday; all set = every day.
    int seasonStart = 0;      ///< MMDD the schedule line starts applying, 0 = always.
    int seasonStop = 0;       ///< MMDD it stops, 0 = always.
    std::string country;      ///< ITU country code of the transmitter, e.g. "CHN".
    std::string station;
    std::string language;     ///< EiBi language code, e.g. "E".
    std::string target;       ///< Target area code, e.g. "NAm".
};

/// Readable name for an EiBi language code: "E" -> "English", "-CW" -> "Morse code", "F,E" -> "French, English". Codes that are not
/// known are kept as they are, so nothing is ever hidden.
[[nodiscard]] std::string LanguageName(std::string_view code);

/// Parses the EiBi CSV ("kHz;Time(UTC);Days;ITU;Station;Lng;Target;Remarks;P;Start;Stop"). Lines that do not parse (the header,
/// blank lines, damaged rows) are skipped.
[[nodiscard]] std::vector<EibiEntry> ParseEibiCsv(std::string_view text);

/// True when `entry` should be on the air at this UTC moment. `weekdayMonday0` is 0 for Monday ... 6 for Sunday, `month`/`day`
/// the UTC calendar date, `minuteOfDay` 0..1439.
[[nodiscard]] bool IsOnAir(const EibiEntry& entry, int weekdayMonday0, int month, int day, int minuteOfDay);

/// File name of the schedule for the season in force on this date: "sked-a26.csv" for the summer season (last Sunday of March to
/// last Sunday of October) or "sked-b26.csv" for the winter one (the "b" file carries the year the season began in).
[[nodiscard]] std::string EibiSeasonFileName(int year, int month, int day);

} // namespace hl2::swl
