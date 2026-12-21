#pragma once

#include <string>
#include <vector>

#include "hl2/logbook/qso_repository.hpp"

// CSV import/export of the logbook, 2026-11-07 (user: "import csv option to
// download and upload my cb radio logs"). Plain free functions on Qso
// structs, like adif.hpp - no database access.
namespace hl2::logbook {

/// One header row plus one line per QSO (UTF-8 with BOM so Excel opens it
/// correctly). Columns: Date, Time UTC, Call, Freq MHz, Band, Mode, RST Sent,
/// RST Rcvd, Power W, CB Channel, Name, Grid, Country, Comment, QSL Sent,
/// QSL Rcvd, Time Off. Date is YYYY-MM-DD, time HH:MM:SS.
[[nodiscard]] std::string ExportCsv(const std::vector<Qso>& qsos);

struct CsvImportResult {
    std::vector<Qso> qsos;
    int rowsRead = 0;       ///< data rows seen (blank lines not counted)
    int rowsSkipped = 0;    ///< rows without a usable call or date
    bool dayFirst = true;   ///< how ambiguous dd/mm vs mm/dd dates were read
    std::string problem;    ///< non-empty when no QSOs could be read (why)
};

/// Reads a CSV written by this program or by another logger/spreadsheet.
/// The first row must be a header; columns are found by name (Call/Callsign,
/// Date/QSO Date, Time/Time On, Freq/Frequency (MHz or kHz), Band, Mode,
/// RST Sent/RST Rcvd, Channel/CB Channel, Name, Comment/Notes, ...).
/// Delimiter (comma, semicolon, tab), quotes, BOM and CRLF are handled.
/// Dates may be YYYYMMDD, YYYY-MM-DD, dd/mm/yyyy or mm/dd/yyyy (an
/// ambiguous file is read day-first); a combined date+time column works.
/// A row with a CB channel but no frequency gets the standard 40-channel
/// frequency and band 11M; band is otherwise derived from the frequency.
[[nodiscard]] CsvImportResult ImportCsv(const std::string& csvText);

/// Standard 40-channel CB frequency in MHz (1-40), 0 when out of range.
[[nodiscard]] double CbChannelMhz(int channel);

/// ADIF-style band name ("11M", "20M"...) for a frequency in kHz, or "".
[[nodiscard]] std::string BandForKhz(double khz);

} // namespace hl2::logbook
