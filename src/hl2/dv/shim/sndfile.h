/* dsd can read and write sound files; we never do. */
#pragma once
typedef struct SNDFILE_tag SNDFILE;
typedef struct { int unused; } SF_INFO;
#define sf_read_short(file, data, count) 0
#define sf_write_short(file, data, count) 0
