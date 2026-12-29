/*
 * Copyright (C) 2010 DSD Author
 * GPG Key ID: 0x3F1D7FD0 (74EF 430D F7F2 0A48 FCE6  F630 FAA2 635D 3F1D 7FD0)
 *
 * Permission to use, copy, modify, and/or distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND ISC DISCLAIMS ALL WARRANTIES WITH
 * REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY
 * AND FITNESS.  IN NO EVENT SHALL ISC BE LIABLE FOR ANY SPECIAL, DIRECT,
 * INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
 * LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE
 * OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
 * PERFORMANCE OF THIS SOFTWARE.
 */
/* Extracted from dsd's dsd_main.c and dsd_audio.c (the rest of those files is the command-line program and the Unix sound devices),
   then the loop that runs it inside the application. */
#include <setjmp.h>
#define _MAIN /* dsd_main.c holds the interleave tables */
#include "dsd.h"
#include "dstar_const.h"
#ifndef HL2_NO_DMR
#include "dmr_const.h"
#endif
#include "p25p1_check_nid.h"
#include "dv_core.h"

int exitflag = 0;

void
noCarrier (dsd_opts * opts, dsd_state * state)
{
  state->dibit_buf_p = state->dibit_buf + 200;
  memset (state->dibit_buf, 0, sizeof (int) * 200);
  if (opts->mbe_out_f != NULL)
    {
      closeMbeOutFile (opts, state);
    }
  state->jitter = -1;
  state->lastsynctype = -1;
  state->carrier = 0;
  state->max = 15000;
  state->min = -15000;
  state->center = 0;
  state->err_str[0] = 0;
  sprintf (state->fsubtype, "              ");
  sprintf (state->ftype, "             ");
  state->errs = 0;
  state->errs2 = 0;
  state->lasttg = 0;
  state->lastsrc = 0;
  state->lastp25type = 0;
  state->repeat = 0;
  state->nac = 0;
  state->numtdulc = 0;
  sprintf (state->slot0light, " slot0 ");
  sprintf (state->slot1light, " slot1 ");
  state->firstframe = 0;
  if (opts->audio_gain == (float) 0)
    {
      state->aout_gain = 25;
    }
  memset (state->aout_max_buf, 0, sizeof (float) * 200);
  state->aout_max_buf_p = state->aout_max_buf;
  state->aout_max_buf_idx = 0;
  sprintf (state->algid, "________");
  sprintf (state->keyid, "________________");
  mbe_initMbeParms (state->cur_mp, state->prev_mp, state->prev_mp_enhanced);
}

void
initOpts (dsd_opts * opts)
{

  opts->onesymbol = 10;
  opts->mbe_in_file[0] = 0;
  opts->mbe_in_f = NULL;
  opts->errorbars = 1;
  opts->datascope = 0;
  opts->symboltiming = 0;
  opts->verbose = 2;
  opts->p25enc = 0;
  opts->p25lc = 0;
  opts->p25status = 0;
  opts->p25tg = 0;
  opts->scoperate = 15;
  sprintf (opts->audio_in_dev, "/dev/audio");
  opts->audio_in_fd = -1;
#ifdef USE_PORTAUDIO
  opts->audio_in_pa_stream = NULL;
#endif
  sprintf (opts->audio_out_dev, "/dev/audio");
  opts->audio_out_fd = -1;
#ifdef USE_PORTAUDIO
  opts->audio_out_pa_stream = NULL;
#endif
  opts->split = 0;
  opts->playoffset = 0;
  opts->mbe_out_dir[0] = 0;
  opts->mbe_out_file[0] = 0;
  opts->mbe_out_path[0] = 0;
  opts->mbe_out_f = NULL;
  opts->audio_gain = 0;
  opts->audio_out = 1;
  opts->wav_out_file[0] = 0;
  opts->wav_out_f = NULL;
  //opts->wav_out_fd = -1;
  opts->serial_baud = 115200;
  sprintf (opts->serial_dev, "/dev/ttyUSB0");
  opts->resume = 0;
  opts->frame_dstar = 0;
  opts->frame_x2tdma = 1;
  opts->frame_p25p1 = 1;
  opts->frame_nxdn48 = 0;
  opts->frame_nxdn96 = 1;
  opts->frame_dmr = 1;
  opts->frame_provoice = 0;
  opts->mod_c4fm = 1;
  opts->mod_qpsk = 1;
  opts->mod_gfsk = 1;
  opts->uvquality = 3;
  opts->inverted_x2tdma = 1;    // most transmitter + scanner + sound card combinations show inverted signals for this
  opts->inverted_dmr = 0;       // most transmitter + scanner + sound card combinations show non-inverted signals for this
  opts->mod_threshold = 26;
  opts->ssize = 36;
  opts->msize = 15;
  opts->playfiles = 0;
  opts->delay = 0;
  opts->use_cosine_filter = 1;
  opts->unmute_encrypted_p25 = 0;
}

void
initState (dsd_state * state)
{

  int i, j;

  state->dibit_buf = malloc (sizeof (int) * 1000000);
  state->dibit_buf_p = state->dibit_buf + 200;
  memset (state->dibit_buf, 0, sizeof (int) * 200);
  state->repeat = 0;
  state->audio_out_buf = malloc (sizeof (short) * 1000000);
  memset (state->audio_out_buf, 0, 100 * sizeof (short));
  state->audio_out_buf_p = state->audio_out_buf + 100;
  state->audio_out_float_buf = malloc (sizeof (float) * 1000000);
  memset (state->audio_out_float_buf, 0, 100 * sizeof (float));
  state->audio_out_float_buf_p = state->audio_out_float_buf + 100;
  state->audio_out_idx = 0;
  state->audio_out_idx2 = 0;
  state->audio_out_temp_buf_p = state->audio_out_temp_buf;
  //state->wav_out_bytes = 0;
  state->center = 0;
  state->jitter = -1;
  state->synctype = -1;
  state->min = -15000;
  state->max = 15000;
  state->lmid = 0;
  state->umid = 0;
  state->minref = -12000;
  state->maxref = 12000;
  state->lastsample = 0;
  for (i = 0; i < 128; i++)
    {
      state->sbuf[i] = 0;
    }
  state->sidx = 0;
  for (i = 0; i < 1024; i++)
    {
      state->maxbuf[i] = 15000;
    }
  for (i = 0; i < 1024; i++)
    {
      state->minbuf[i] = -15000;
    }
  state->midx = 0;
  state->err_str[0] = 0;
  sprintf (state->fsubtype, "              ");
  sprintf (state->ftype, "             ");
  state->symbolcnt = 0;
  state->rf_mod = 0;
  state->numflips = 0;
  state->lastsynctype = -1;
  state->lastp25type = 0;
  state->offset = 0;
  state->carrier = 0;
  for (i = 0; i < 25; i++)
    {
      for (j = 0; j < 16; j++)
        {
          state->tg[i][j] = 48;
        }
    }
  state->tgcount = 0;
  state->lasttg = 0;
  state->lastsrc = 0;
  state->nac = 0;
  state->errs = 0;
  state->errs2 = 0;
  state->mbe_file_type = -1;
  state->optind = 0;
  state->numtdulc = 0;
  state->firstframe = 0;
  sprintf (state->slot0light, " slot0 ");
  sprintf (state->slot1light, " slot1 ");
  state->aout_gain = 25;
  memset (state->aout_max_buf, 0, sizeof (float) * 200);
  state->aout_max_buf_p = state->aout_max_buf;
  state->aout_max_buf_idx = 0;
  state->samplesPerSymbol = 10;
  state->symbolCenter = 4;
  sprintf (state->algid, "________");
  sprintf (state->keyid, "________________");
  state->currentslot = 0;
  state->cur_mp = malloc (sizeof (mbe_parms));
  state->prev_mp = malloc (sizeof (mbe_parms));
  state->prev_mp_enhanced = malloc (sizeof (mbe_parms));
  mbe_initMbeParms (state->cur_mp, state->prev_mp, state->prev_mp_enhanced);
  state->p25kid = 0;

  state->debug_audio_errors = 0;
  state->debug_header_errors = 0;
  state->debug_header_critical_errors = 0;

  state->last_dibit = 0;

#ifdef TRACE_DSD
  state->debug_sample_index = 0;
  state->debug_label_file = NULL;
  state->debug_label_dibit_file = NULL;
  state->debug_label_imbe_file = NULL;
#endif

  initialize_p25_heuristics(&state->p25_heuristics);
}

void
processAudio (dsd_opts * opts, dsd_state * state)
{

  int i, n;
  float aout_abs, max, gainfactor, gaindelta, maxbuf;

  if (opts->audio_gain == (float) 0)
    {
      // detect max level
      max = 0;
      state->audio_out_temp_buf_p = state->audio_out_temp_buf;
      for (n = 0; n < 160; n++)
        {
          aout_abs = fabsf (*state->audio_out_temp_buf_p);
          if (aout_abs > max)
            {
              max = aout_abs;
            }
          state->audio_out_temp_buf_p++;
        }
      *state->aout_max_buf_p = max;
      state->aout_max_buf_p++;
      state->aout_max_buf_idx++;
      if (state->aout_max_buf_idx > 24)
        {
          state->aout_max_buf_idx = 0;
          state->aout_max_buf_p = state->aout_max_buf;
        }

      // lookup max history
      for (i = 0; i < 25; i++)
        {
          maxbuf = state->aout_max_buf[i];
          if (maxbuf > max)
            {
              max = maxbuf;
            }
        }

      // determine optimal gain level
      if (max > (float) 0)
        {
          gainfactor = ((float) 30000 / max);
        }
      else
        {
          gainfactor = (float) 50;
        }
      if (gainfactor < state->aout_gain)
        {
          state->aout_gain = gainfactor;
          gaindelta = (float) 0;
        }
      else
        {
          if (gainfactor > (float) 50)
            {
              gainfactor = (float) 50;
            }
          gaindelta = gainfactor - state->aout_gain;
          if (gaindelta > ((float) 0.05 * state->aout_gain))
            {
              gaindelta = ((float) 0.05 * state->aout_gain);
            }
        }
      gaindelta /= (float) 160;
    }
  else
    {
      gaindelta = (float) 0;
    }

  if(opts->audio_gain >= 0)
    {
      // adjust output gain
      state->audio_out_temp_buf_p = state->audio_out_temp_buf;
      for (n = 0; n < 160; n++)
        {
          *state->audio_out_temp_buf_p = (state->aout_gain + ((float) n * gaindelta)) * (*state->audio_out_temp_buf_p);
          state->audio_out_temp_buf_p++;
        }
      state->aout_gain += ((float) 160 * gaindelta);
    }

  // copy audio data to output buffer and upsample if necessary
  state->audio_out_temp_buf_p = state->audio_out_temp_buf;
  if (opts->split == 0)
    {
      for (n = 0; n < 160; n++)
        {
          upsample (state, *state->audio_out_temp_buf_p);
          state->audio_out_temp_buf_p++;
          state->audio_out_float_buf_p += 6;
          state->audio_out_idx += 6;
          state->audio_out_idx2 += 6;
        }
      state->audio_out_float_buf_p -= (960 + opts->playoffset);
      // copy to output (short) buffer
      for (n = 0; n < 960; n++)
        {
          if (*state->audio_out_float_buf_p >  32767.0F)
            {
              *state->audio_out_float_buf_p = 32767.0F;
            }
          else if (*state->audio_out_float_buf_p < -32768.0F)
            {
              *state->audio_out_float_buf_p = -32768.0F;
            }
          *state->audio_out_buf_p = (short) *state->audio_out_float_buf_p;
          state->audio_out_buf_p++;
          state->audio_out_float_buf_p++;
        }
      state->audio_out_float_buf_p += opts->playoffset;
    }
  else
    {
      for (n = 0; n < 160; n++)
        {
          if (*state->audio_out_temp_buf_p > 32767.0F)
            {
              *state->audio_out_temp_buf_p = 32767.0F;
            }
          else if (*state->audio_out_temp_buf_p < -32768.0F)
            {
              *state->audio_out_temp_buf_p = -32768.0F;
            }
          *state->audio_out_buf_p = (short) *state->audio_out_temp_buf_p;
          state->audio_out_buf_p++;
          state->audio_out_temp_buf_p++;
          state->audio_out_idx++;
          state->audio_out_idx2++;
        }
    }
}

void writeSynthesizedVoice (dsd_opts * opts, dsd_state * state) { (void)opts; (void)state; }

void playSynthesizedVoice (dsd_opts * opts, dsd_state * state)
{
  if (state->audio_out_idx > opts->delay)
    {
      write (opts->audio_out_fd, (state->audio_out_buf_p - state->audio_out_idx), (state->audio_out_idx * 2));
      state->audio_out_idx = 0;
    }
  if (state->audio_out_idx2 >= 800000)
    {
      state->audio_out_float_buf_p = state->audio_out_float_buf + 100;
      state->audio_out_buf_p = state->audio_out_buf + 100;
      memset (state->audio_out_float_buf, 0, 100 * sizeof (float));
      memset (state->audio_out_buf, 0, 100 * sizeof (short));
      state->audio_out_idx2 = 0;
    }
}

/* The parts of dsd for other systems (P25, NXDN, ProVoice, X2-TDMA) are not built: their sync patterns are never looked for. */
void printFrameInfo (dsd_opts * opts, dsd_state * state);
void processHDU (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processLDU1 (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processLDU2 (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processTDU (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processTDULC (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processNXDNVoice (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processNXDNData (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processProVoice (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processX2TDMAdata (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processX2TDMAvoice (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }

#ifdef HL2_NO_DMR
/* DMR voice is left out of this build: these stand in for its files, which the shared code still names. DMR frames are never
   looked for, so none of them is called. */
void processDMRvoice (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void processDMRdata (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void mbe_processAmbe2450Dataf (float *aout_buf, int *errs, int *errs2, char *err_str, char ambe_d[49], mbe_parms * cur_mp, mbe_parms * prev_mp,
                               mbe_parms * prev_mp_enhanced, int uvquality)
{ (void)aout_buf; (void)errs; (void)errs2; (void)err_str; (void)ambe_d; (void)cur_mp; (void)prev_mp; (void)prev_mp_enhanced; (void)uvquality; }
void mbe_processAmbe3600x2450Framef (float *aout_buf, int *errs, int *errs2, char *err_str, char ambe_fr[4][24], char ambe_d[49],
                                     mbe_parms * cur_mp, mbe_parms * prev_mp, mbe_parms * prev_mp_enhanced, int uvquality)
{ (void)aout_buf; (void)errs; (void)errs2; (void)err_str; (void)ambe_fr; (void)ambe_d; (void)cur_mp; (void)prev_mp; (void)prev_mp_enhanced; (void)uvquality; }
#endif

/* ---- the loop ---- */
static dv_callbacks gCallbacks;
static jmp_buf gStop;

int
comp (const void *a, const void *b)
{
  if (*((const int *) a) == *((const int *) b))
    return 0;
  else if (*((const int *) a) < *((const int *) b))
    return -1;
  else
    return 1;
}

/* Saving and playing AMBE files and scanning are not used. */
void openMbeOutFile (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void closeMbeOutFile (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void openMbeInFile (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void saveImbe4400Data (dsd_opts * o, dsd_state * s, char * d) { (void)o; (void)s; (void)d; }
void saveAmbe2450Data (dsd_opts * o, dsd_state * s, char * d) { (void)o; (void)s; (void)d; }
int readImbe4400Data (dsd_opts * o, dsd_state * s, char * d) { (void)o; (void)s; (void)d; return 1; }
int readAmbe2450Data (dsd_opts * o, dsd_state * s, char * d) { (void)o; (void)s; (void)d; return 1; }
/* dsd's D-STAR callsign header reader is GPL version 2 only, which cannot be part of this program, so it is left out. */
void dstar_header_decode (int buffer[660]) { (void)buffer; }
void resumeScan (dsd_opts * o, dsd_state * s) { (void)o; (void)s; }
void cleanupAndExit (dsd_opts * o, dsd_state * s) { (void)o; (void)s; longjmp (gStop, 1); }
int check_NID (char* code, int* nac, char* duid, unsigned char parity) { (void)code; (void)nac; (void)duid; (void)parity; return 0; }

static dsd_opts gOpts;
static dsd_state gState;

int dv_read (void* buffer, int bytes)
{
  if (!gCallbacks.next_sample (gCallbacks.context, (short*) buffer)) longjmp (gStop, 1);
  return bytes;
}

int dv_write (const void* buffer, int bytes)
{
  gCallbacks.audio (gCallbacks.context, (const short*) buffer, bytes / 2);
  return bytes;
}

static void recalibrate (void)
{
  gState.center = (gState.max + gState.min) / 2;
  gState.umid = ((gState.max - gState.center) * 5 / 8) + gState.center;
  gState.lmid = ((gState.min - gState.center) * 5 / 8) + gState.center;
}

void dv_run (dv_mode mode, int inverted, const dv_callbacks* callbacks)
{
  gCallbacks = *callbacks;
  initOpts (&gOpts);
  initState (&gState);
  gOpts.frame_p25p1 = 0;
  gOpts.frame_x2tdma = 0;
  gOpts.frame_nxdn48 = 0;
  gOpts.frame_nxdn96 = 0;
  gOpts.frame_provoice = 0;
  gOpts.frame_dmr = mode == DV_DMR;
  gOpts.frame_dstar = mode == DV_DSTAR;
  gOpts.mod_c4fm = mode == DV_DMR;
  gOpts.mod_qpsk = 0;
  gOpts.mod_gfsk = mode == DV_DSTAR;
  gState.rf_mod = mode == DV_DSTAR ? 2 : 0;
  gOpts.inverted_dmr = inverted;
  gOpts.errorbars = 0;
  gOpts.verbose = 0;
  gOpts.audio_in_type = 0;
  gOpts.audio_out_type = 0;
  if (setjmp (gStop) == 0)
    {
      for (;;)
        {
          noCarrier (&gOpts, &gState);
          gCallbacks.sync (gCallbacks.context, -1);
          gState.synctype = getFrameSync (&gOpts, &gState);
          recalibrate ();
          while (gState.synctype != -1)
            {
              gCallbacks.sync (gCallbacks.context, gState.synctype);
              processFrame (&gOpts, &gState);
              gState.synctype = getFrameSync (&gOpts, &gState);
              recalibrate ();
            }
        }
    }
  free (gState.dibit_buf);
  free (gState.audio_out_buf);
  free (gState.audio_out_float_buf);
  free (gState.cur_mp);
  free (gState.prev_mp);
  free (gState.prev_mp_enhanced);
}
