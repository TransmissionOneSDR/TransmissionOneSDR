#pragma once

#include <string>
#include <vector>

#include "hl2/logbook/qso_repository.hpp"

// ADIF import/export, 2026-09-06 - the universal QSO interchange format
// (LoTW/eQSL/Club Log/every other logging program reads and writes it).
// Deliberately free functions operating on plain Qso structs, not part of
// QsoRepository itself - this is a text-format concern, entirely
// independent of how/where the rows are stored.
namespace hl2::logbook {

/// Serializes to real ADIF 3.1.4 text (a minimal <EOH>-terminated header
/// naming this app as PROGRAMID, then one <EOR>-terminated record per QSO).
/// Only fields this app's own Qso struct actually has are written - no
/// invented data for fields ADIF defines but this app doesn't track
/// (STATION_CALLSIGN, GRIDSQUARE, etc.). q.cbChannel round-trips via an
/// APP-defined field (APP_NNSDR_CBCHANNEL) per ADIF's own convention for
/// program-specific data - other programs correctly ignore it.
[[nodiscard]] std::string ExportAdif(const std::vector<Qso>& qsos);

/// Parses ADIF text into Qso structs (id/createdAt left at their defaults -
/// this is a pure text->struct conversion, no database access). Tolerant of
/// both header-bearing and headerless files (a real, allowed ADIF shape -
/// see this .cpp's own remarks), mixed-case field/enum names, and CRLF or
/// LF line endings. Records missing CALL or QSO_DATE are dropped rather
/// than surfaced as an error - a single malformed record from a
/// hand-edited or third-party file shouldn't sink an otherwise-good batch
/// import. MODE=SSB with a SUBMODE field is translated to this app's own
/// USB/LSB convention for interop with strict-ADIF exporters (this app's
/// own ExportAdif never emits SUBMODE - see its own remarks - so this path
/// only ever fires for files written by OTHER programs).
[[nodiscard]] std::vector<Qso> ImportAdif(const std::string& adifText);

} // namespace hl2::logbook
