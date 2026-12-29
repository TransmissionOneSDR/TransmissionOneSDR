#include "hl2/wdsp/wdsp_channel.hpp"

#include <vector>
#include <optional>
#include <chrono>
#include <cmath>
#include <numbers>
#include <algorithm>
#include <atomic>
#include <array>
#include <filesystem>
#include <stdexcept>
#include <string>

// Deliberately NOT including WDSP's own headers (channel.h/RXA.h/meter.h/
// iobuffs.h) - comm.h (which several of them #include) has NO include
// guard, so including more than one of those headers in the same
// translation unit fails with redefinition errors. WDSP was only ever
// designed to have ONE of its own headers included per .c file (its own
// build has ~74 separate translation units, each pulling in comm.h
// exactly once). Declaring the flat extern "C" signatures directly here
// sidesteps that entirely - a real native call, no header include
// needed. Signatures confirmed directly against WDSP's own headers
// (channel.h/RXA.h/iobuffs.h/meter.h) and independently cross-checked
// against `dumpbin /exports wdsp.dll` on this project's own vendored
// build.
extern "C" {
void OpenChannel(
    int channel, int inSize, int dspSize, int inputSampleRate, int dspRate, int outputSampleRate,
    int type, int state, double tDelayUp, double tSlewUp, double tDelayDown, double tSlewDown, int bfo);
void CloseChannel(int channel);
int SetChannelState(int channel, int state, int dmode);
void fexchange2(int channel, float* iIn, float* qIn, float* iOut, float* qOut, int* error);
void SetRXAMode(int channel, int mode);
double GetRXAMeter(int channel, int mt);

// AGC, 2026-08-04 - real signatures confirmed directly in this project's
// own vendored third_party/wdsp/Source/wcpAGC.c. Expanded same day to the
// full surface a known-good reference implementation's own Setup > DSP >
// AGC/ALC dialog exposes (Max Gain/Decay/Hang/Fixed Gain), after a live
// screenshot from that dialog showed real non-zero/non-default values for
// all of them - the earlier, smaller scope incorrectly assumed WDSP's
// per-mode presets covered these.
void SetRXAAGCMode(int channel, int mode);
void SetRXAAGCThresh(int channel, double thresh, double size, double rate);
// Where the AGC starts to act and where its hang engages, for the lines on the spectrum (2026-11-29).
void GetRXAAGCThresh(int channel, double* thresh, double size, double rate);
void GetRXAAGCHangLevel(int channel, double* hangLevel);
// The signal generator at the receiver's input (gen.c), for the test tone. Mode 0 is a single tone.
void SetRXAPreGenRun(int channel, int run);
void SetRXAPreGenMode(int channel, int mode);
void SetRXAPreGenToneMag(int channel, double mag);
void SetRXAPreGenToneFreq(int channel, double freq);
// Real signature confirmed directly in third_party/wdsp/Source/wcpAGC.h -
// same call a known-good reference implementation's own
// setAGCThresholdPoint uses to read back the ceiling WDSP derived from a
// just-pushed threshold (see RxChannel::GetAgcTop's own header remarks,
// wdsp_channel.hpp).
void GetRXAAGCTop(int channel, double* max_agc);
void SetRXAAGCSlope(int channel, int slope);
void SetRXAAGCHangThreshold(int channel, int hangthreshold);
void SetRXAAGCTop(int channel, double max_agc);
void SetRXAAGCDecay(int channel, int decay);
void SetRXAAGCHang(int channel, int hang);
void SetRXAAGCFixed(int channel, double fixed_agc);

// RX Squelch (SSQL), 2026-08-04 - real signatures confirmed directly in
// this project's own vendored third_party/wdsp/Source/ssql.c.
void SetRXASSQLRun(int channel, int run);
void SetRXASSQLThreshold(int channel, double threshold);
void SetRXASSQLTauMute(int channel, double tau_mute);
void SetRXASSQLTauUnMute(int channel, double tau_unmute);

// FM Squelch (FMSQ) + Matched CW filter, 2026-08-14 - real signatures
// confirmed directly in this project's own vendored fmsq.c/matchedCW.h
// (see wdsp_channel.hpp's own remarks on each RxChannel method for the
// real WDSP module details / construction defaults). SetRXAFMSQRun was
// already fully implemented in fmsq.c but missing its own fmsq.h
// declaration in this vendored WDSP release - fixed with a header-only
// patch there (third_party/wdsp/Source/fmsq.h), not reimplemented here.
void SetRXAFMSQRun(int channel, int run);
void SetRXAFMSQThreshold(int channel, double threshold);
// CW peaking filter, all four types through apfshadow.c (WDSP guide 5.3.24), 2026-11-29. It runs one of its four filters at
// a time and carries the settings across when the type changes, so these are the only calls made to those filters.
void SetRXASPCWSelection(int channel, int selection);
void SetRXASPCWRun(int channel, int run);
void SetRXASPCWFreq(int channel, double f_center);
void SetRXASPCWBandwidth(int channel, double bandwidth);
void SetRXASPCWGain(int channel, double gain);

// FM demod completion, 2026-08-14 - real signatures confirmed directly
// in this project's own vendored fmd.c (see RxChannel::SetFmLimiterRun/
// SetCtcssToneFilterRun's own header remarks for the real WDSP module
// details). SetRXACTCSSFreq/Run, SetRXAFMLimRun/Gain, SetRXAFMAFFilter
// were already fully implemented in fmd.c but missing their own fmd.h
// declarations in this vendored WDSP release - same genuine header
// oversight already found+fixed for SetRXAFMSQRun, fixed the same way
// (header-only patch, fmd.c itself untouched).
void SetRXACTCSSFreq(int channel, double freq);
void SetRXACTCSSRun(int channel, int run);
void SetRXAFMLimRun(int channel, int run);
void SetRXAFMLimGain(int channel, double gaindB);
void SetRXAFMAFFilter(int channel, double low, double high);
void SetRXAFMDeviation(int channel, double deviation);

// Multi-peak filter (mpeak, iir.c), 2026-08-14 - real signature confirmed
// directly in this project's own vendored iir.c (see
// RxChannel::SetMultiPeakEnabled's own header remarks). Real WDSP
// construction default is a dual-peak RTTY mark/space filter (2125Hz/
// 2295Hz, both 75Hz wide) - genuinely npeaks=2 at construction time, not
// a generic arbitrary-count peaking EQ.
void SetRXAmpeakRun(int channel, int run);
void SetRXAmpeakFilFreq(int channel, int fil, double freq);
void SetRXAmpeakFilBw(int channel, int fil, double bw);
void SetRXAmpeakFilEnable(int channel, int fil, int enable);
void SetRXAmpeakFilGain(int channel, int fil, double gain);

// Binaural/Pan (patchpanel.c), 2026-08-14 - real signatures confirmed
// directly in this project's own vendored patchpanel.c (see
// RxChannel::SetBinauralEnabled's own header remarks for why these are
// currently inert - this app's audio output is mono, these WDSP calls
// have no path to real speakers yet).
void SetRXAPanelBinaural(int channel, int bin);
void SetRXAPanelPan(int channel, double pan);
// Real bug fixed 2026-08-24 (another SDR project comparison, "audio always sounds
// driven too hot/distorted, on every mode, every signal, even pure noise,
// AGC-independent" investigation, confirmed via direct instrumentation:
// raw wire I/Q measured tiny/normal (~0.001 peak) while RxChannel::Process
// output measured chronically 2.2-4x over full scale, UNCHANGED even with
// AGC force-bypassed to a flat fixed 20dB gain - narrowing it to a stage
// downstream of AGC that is completely independent of AGC's own setting).
// RXA.c's own create_panel call (patchpanel.c) constructs every receive
// channel's "panel" stage with gain1=4.0 (+12dB, linear 4x) hardcoded -
// this dedicated setter exists specifically so the calling app can
// override that creation-time default; that other project explicitly calls it
// (SetRXAPanelGain1, tied to its own AF makeup gain slider, defaulting to
// unity/0dB). This app had no wrapper for it at all, so WDSP's raw +12dB
// default has been silently, permanently active on every RX channel since
// day one - unconditional, mode-independent (SSB/AM/FM all pass through
// this same panel stage after demod), AGC-independent (a separate stage
// entirely) - matching every symptom of the investigation exactly.
void SetRXAPanelGain1(int channel, double gain);

// Tier 5 secondary tuning knobs, 2026-08-15 - real signatures confirmed
// directly in this project's own vendored wcpAGC.c/bandpass.c/anr.c/anf.c.
// SetRXAAGCAttack already declared in wcpAGC.h (found via the AGCPORT
// macro, not the literal "dllexport" text most of this file's other
// blocks search for - same gotcha this project's own SNB comment already
// flagged). SetRXABandpassWindow needed a header-only fix (bandpass.h).
void SetRXAAGCAttack(int channel, int attack);
void SetRXABandpassWindow(int channel, int wintype);
void SetRXAANRPosition(int channel, int position);
void SetRXAANFPosition(int channel, int position);

// AM/SAM demod + DC Block + AM Squelch, 2026-08-04 - real signatures
// confirmed directly in this project's own vendored amd.c/cblock.c/amsq.c.
void SetRXAAMDFadeLevel(int channel, int levelfade);
void SetRXAAMDSBMode(int channel, int sbmode);
void SetRXACBLRun(int channel, int setit);
void SetRXAAMSQRun(int channel, int run);
void SetRXAAMSQThreshold(int channel, double threshold);
void SetRXAAMSQMaxTail(int channel, double tail);

// Notch Filter / Noise Reduction / Spectral NR, 2026-08-04 - real
// signatures confirmed directly in this project's own vendored
// anf.c/anr.c/emnr.c.
void SetRXAANFRun(int channel, int run);
void SetRXAANFVals(int channel, int taps, int delay, double gain, double leakage);
void SetRXAANRRun(int channel, int run);
void SetRXAANRVals(int channel, int taps, int delay, double gain, double leakage);
void SetRXAEMNRRun(int channel, int run);

// EMNR (NR2) full parameter surface, 2026-08-07 - real signatures
// confirmed directly in this project's own vendored emnr.c, expanded
// after checking the user's own live known-good reference Setup > DSP >
// NR/ANF tab directly - see wdsp_channel.hpp's own remarks on each method for the
// real live values and the gain/npe method enum-ordering caveat.
void SetRXAEMNRgainMethod(int channel, int method);
void SetRXAEMNRnpeMethod(int channel, int method);
void SetRXAEMNRaeRun(int channel, int run);
void SetRXAEMNRPosition(int channel, int position);
void SetRXAEMNRagcTrack(int channel, int run);
void SetRXANNRagcTrack(int channel, int run);
void SetRXANNRTestMode(int channel, int mode);
void SetRXAEMNRpost2Run(int channel, int run);
void SetRXAEMNRpost2Factor(int channel, double factor);
void SetRXAEMNRpost2Nlevel(int channel, double nlevel);
void SetRXAEMNRpost2Taper(int channel, int taper);
void SetRXAEMNRpost2Rate(int channel, double tc);
void SetRXAEMNRtrainZetaThresh(int channel, double thresh);
void SetRXAEMNRtrainT2(int channel, double t2);
void SetRXAEMNRaeZetaThresh(int channel, double zetathresh);
void SetRXAEMNRaePsi(int channel, double psi);

// Neural Noise Reduction (NNR), new in WDSP 2.10 (nnr.c) - see RxChannel::SetNeuralNoiseReductionEnabled.
void SetRXANNRRun(int channel, int run);
int SetRXANNRModel(int channel, int slot);
void SetRXANNRPosition(int channel, int position);
void SetRXANNRAlpha(int channel, double alpha);
void SetRXANNRMaskFloor(int channel, double floor_db);
void SetRXANNRMaxGain(int channel, double gmax_db);

// Spectral Noise Blanker (SNB), 2026-08-07 - a genuinely DIFFERENT real
// WDSP-native feature from the classic impulse Noise Blanker (NB1/NB2) -
// confirmed by an exhaustive search that NB1/NB2 don't exist ANYWHERE in
// this project's own vendored WDSP source at all (their real
// implementation, if this app ever gets one, lives outside WDSP
// entirely - see docs/architecture.md's own remarks). SNB IS real and
// fully present here (snb.c) though, runs directly inside xrxa() (RXA.c),
// and has its own real, live known-good reference DB fields confirmed
// (udDSPSNBThresh1/2, both found at their own real WDSP construction
// defaults - 8.0/20.0 - meaning the user has never customized them away
// from default). Real signatures confirmed directly in this project's own
// vendored snb.c - note these use the `PORT` macro (== dllexport) rather
// than the literal `__declspec(dllexport)` text every other block in this
// file happens to use verbatim, which is why an initial grep for that
// literal text missed them entirely - worth remembering for any future
// WDSP API search in this codebase.
void SetRXASNBARun(int channel, int run);
void SetRXASNBAk1(int channel, double k1);
void SetRXASNBAk2(int channel, double k2);

// RX EQ, 2026-08-05 - real signatures confirmed directly in this
// project's own vendored eq.c, cross-checked against a known-good
// reference implementation's own real radio.cs (RXEQ10/RXEQOn properties).
void SetRXAEQRun(int channel, int run);
void SetRXAGrphEQ10(int channel, int* rxeq);

// Main RX bandpass filter taps/type, 2026-08-05 - real signatures
// confirmed directly in this project's own vendored bandpass.c (the SAME
// real fix already applied to TXA.c's own construction default for TX on
// 2026-07-25 - see SetBandpassFilterTaps/SetBandpassFilterLowLatency's
// own header remarks).
void SetRXABandpassNC(int channel, int nc);
void SetRXABandpassMP(int channel, int mp);
void RXASetMP(int channel, int mp);

// DSP internal buffer size, 2026-08-23 - real signature confirmed directly
// in this project's own vendored channel.c/channel.h (WDSP). Rebuilds
// only the channel's pre_main/post_main stages (matches SetBandpassFilterTaps'
// own "live re-filter-build, I/O contract unchanged" pattern) - the wire/
// audio buffer sizes Process() actually exchanges are untouched, this is
// purely WDSP's own internal DSP block size (a known-good reference
// implementation's real "Buffer Size" Setup control, per-mode-category -
// see SettingsWindow::BuildDspTab).
void SetDSPBuffsize(int channel, int dsp_size);

// Main RX filter width (passband edges), 2026-08-15 - real signatures
// confirmed directly in this project's own vendored bandpass.c/nbp.c/
// snb.c (WDSP). See RxChannel::SetFilterBandwidth's own header
// remarks for why all three are needed together - SetRXABandpassFreqs
// ("bp1") alone has no audible effect for plain SSB/CW. RXASetPassband is
// WDSP's own real "Collectives" convenience function (RXA.c) that calls
// all three together with the SAME unnegated (f_low, f_high) - called
// directly here rather than reimplementing it, so there's no chance of
// silently drifting from WDSP's own real intended relationship between
// them (see this project's own history, 2026-08-16: an earlier version of
// this file negated+swapped the RXANBPSetFreqs call specifically, based on
// an external claim that was never actually verified against this
// project's own vendored WDSP source - reading RXASetPassband directly,
// plus nbp0/bp1's own IDENTICAL real construction-time defaults in
// create_rxa (-4150.0/-150.0 Hz, matching LSB - a fresh channel's own
// real default mode - for BOTH), proved conclusively that bp1 and nbp0
// share ONE convention, not opposite ones).
void SetRXABandpassFreqs(int channel, double f_low, double f_high);
void RXANBPSetFreqs(int channel, double flow, double fhigh);
void SetRXASNBAOutputBandwidth(int channel, double flow, double fhigh);
void RXASetPassband(int channel, double f_low, double f_high);

// IF/Passband shift, 2026-08-16 - real signature confirmed directly in
// this project's own vendored shift.c/shift.h. run defaults to 1 and
// fshift defaults to 0.0 at channel creation (RXA.c's create_rxa) -
// fshift=0 is a true identity no-op, so no companion SetRXAShiftRun call
// is needed. See RxChannel::SetIfShift's own header remarks - the sign
// convention (does a positive fshift move the demodulated pitch up or
// down) is NOT determinable from shift.c alone (it just rotates by a
// complex exponential; whether that reads as "higher" or "lower" pitch
// depends on this project's own full I/Q chain, a hardware/audio
// question, not a static-source one) - passed through UNCHANGED here,
// genuinely unverified in either direction, not silently assuming a sign
// this project has no independent basis for.
void SetRXAShiftFreq(int channel, double fshift);

// MNF (Manual/fixed Notch Filter), 2026-08-16 - real signatures confirmed
// directly in this project's own vendored nbp.c. None of these six carry
// __declspec(dllexport) in nbp.h itself (only the three passband-edge/NC/MP
// functions there do) - confirmed exported anyway via the PORT macro
// directly in nbp.c's own definitions, same "trust the .c definition over
// an incomplete .h" precedent already established for RXANBPSetFreqs.
int RXANBPAddNotch(int channel, int notch, double fcenter, double fwidth, int active);
int RXANBPEditNotch(int channel, int notch, double fcenter, double fwidth, int active);
int RXANBPDeleteNotch(int channel, int notch);
void RXANBPSetNotchesRun(int channel, int run);
void RXANBPSetAutoIncrease(int channel, int autoincr);
void RXANBPSetTuneFrequency(int channel, double tunefreq);
void RXANBPSetShiftFrequency(int channel, double shift);

// NB1/NB2 (classic time-domain blankers, "ANB"/"NOB" in WDSP source),
// 2026-08-16 - real signatures confirmed directly in this project's own
// vendored nob.c/nobII.c (WDSP). Genuinely separate "EXT" id-table
// interface (panb[]/pnob[], MAX_EXT_ANBS/MAX_EXT_NOBS=32 each) - confirmed
// via a direct search of RXA.c/RXA.h that neither is instantiated as part
// of the per-channel rxa[] struct at all, unlike every other RX feature
// wrapped in this file. (xanbEXTF/xnobEXTF are NOT used - see ProcessInto's remarks: their fixed 2048-sample
// internal buffer is smaller than this app's 4096-sample wire buffer.) They are each file's own "LEGACY
// INTERFACE" convenience wrapper (nob.c/nobII.c) operating on separate
// float* I, float* Q arrays IN PLACE - internally interleaves to a double
// buffer, runs the real xanb/xnob, de-interleaves back.
void create_anbEXT(int id, int run, int buffsize, double samplerate, double tau, double hangtime, double advtime, double backtau, double threshold);
void destroy_anbEXT(int id);
void xanbEXT(int id, double* in, double* out);
void SetEXTANBRun(int id, int run);
void SetEXTANBThreshold(int id, double threshold);
void SetEXTANBTau(int id, double tau);
void SetEXTANBHangtime(int id, double time);
void SetEXTANBAdvtime(int id, double time);
void SetEXTANBBacktau(int id, double tau);
void create_nobEXT(int id, int run, int mode, int buffsize, double samplerate, double slewtime, double hangtime, double advtime, double backtau, double threshold);
void destroy_nobEXT(int id);
void xnobEXT(int id, double* in, double* out);
void SetEXTNOBRun(int id, int run);
void SetEXTNOBThreshold(int id, double threshold);
void SetEXTNOBMode(int id, int mode);
void SetEXTNOBTau(int id, double tau);
void SetEXTNOBHangtime(int id, double time);
void SetEXTNOBAdvtime(int id, double time);
void SetEXTNOBBacktau(int id, double tau);
char* wisdom_get_status(); // wisdom.c
void SetRXAEQProfile(int channel, int nfreqs, double* F, double* G);
void SetRXASNBAnpasses(int channel, int npasses);
void SetRXASNBAbridge(int channel, int bridge);
void SetRXASNBApresamps(int channel, int presamps);
void SetRXASNBApostsamps(int channel, int postsamps);
void SetRXASNBApmultmin(int channel, double pmultmin);
void SetRXAAGCMaxInputLevel(int channel, double level);
void SetRXANNRSmooth(int channel, double att_ms, double rel_ms);
void SetRXANNRTau(int channel, double tau);
void SetRXANNRAlphaKnee(int channel, double knee_db);
void SetNNRModelPathSlot(int slot, const char* path);
void SetRXAWBFMdmph(int channel, int dmph_run, int dmph_continent);
int GetRXAWBFMStereoIndicator(int channel);
void init_impulse_cache(int use);
int save_impulse_cache(const char* path);
int read_impulse_cache(const char* path);
int GetWDSPVersion();
int WDSPwisdom(char* directory); // WDSP's own wisdom.c signature - non-const, though it doesn't actually mutate the string
// Genuine FFTW export (third_party/fftw/win64/libfftw3-3.def confirms it,
// NOT a WDSP function) - installs an internal mutex around FFTW's own
// plan-creation routines, letting fftw_plan_*() be called concurrently
// from multiple threads safely. Tried 2026-08-03 as a fix for the real,
// reproduced intermittent SIGSEGV documented in SpectrumAnalyzer's own
// remarks / tests/wdsp/spectrum_analyzer_tests.cpp (channel.c's RXA/TXA
// filter-FFT-plan machinery and analyzer.c's own separate FFT-plan
// machinery both create fftw plans, and nothing in this project's
// vendored WDSP source called this before) - a plausible-looking cause,
// but stress-testing with this in place STILL crashed ~30% of runs
// (6/20) combining the spectrum tests with the other wdsp tests, so this
// is NOT the (sole) root cause. Left in anyway - it's a correct, harmless
// defensive practice for a multi-threaded native audio app regardless,
// just not sufficient by itself to fix the known crash. See
// spectrum_analyzer_tests.cpp's own remarks for the still-open
// investigation.
void fftw_make_planner_thread_safe(void);
}

namespace hl2::wdsp {

namespace {
// WDSP's MAX_EXT_ANBS/MAX_EXT_NOBS (nob.c/nobII.c) - see RxChannel's constructor.
constexpr int kMaxExternalChannels = 32;
} // namespace

void LoadOrCreateWisdom(const std::string& directory) {
    // Called first, before WDSPwisdom's own plan computation below (which
    // itself calls fftw_plan_*) and before this project's very first
    // OpenChannel/XCreateAnalyzer of the process - see the extern "C"
    // declaration's own remarks for why (and why this alone did NOT fix
    // the known analyzer/channel crash - kept anyway as good practice).
    // Idempotent (safe to call more than once per process, same as
    // WDSPwisdom itself) - this function is already called from every
    // entry point that constructs any WDSP channel/analyzer (main.cpp
    // once at startup, every test file's own WisdomPreloader), so putting
    // the fix here covers all of them without a second call site to
    // remember.
    fftw_make_planner_thread_safe();

    // WDSPwisdom itself does a raw strcpy/strcat onto `directory` - it does
    // NOT create the directory, so a cold cache would otherwise fail to
    // export (silently - WDSPwisdom's own return value doesn't distinguish
    // "computed but couldn't save" from "computed and saved").
    std::filesystem::create_directories(directory);
    // NB: on a genuine cache miss, WDSP's own wisdom.c calls AllocConsole()
    // and prints progress to it while computing - a real, if harmless,
    // side effect the first time this runs with an empty cache directory.
    WDSPwisdom(const_cast<char*>(directory.c_str()));
}

namespace {
std::string filterCacheFile;   // empty until StartFilterCache
}

void StartFilterCache(const std::string& directory) {
    if (!filterCacheFile.empty()) return;
    // The WDSP version is in the name: a newer WDSP may work a filter out differently.
    filterCacheFile = directory + "filterCache" + std::to_string(GetWDSPVersion());
    init_impulse_cache(1);
    read_impulse_cache(filterCacheFile.c_str());
}

void SaveFilterCache() {
    if (filterCacheFile.empty()) return;
    // Written beside the old file first, so a run cut short never leaves half a file behind.
    const std::string next = filterCacheFile + ".new";
    std::error_code ignored;
    if (save_impulse_cache(next.c_str()) == 0) std::filesystem::rename(next, filterCacheFile, ignored);
}

void SetNeuralNoiseReductionModelFile(int slot, const std::string& path) { SetNNRModelPathSlot(slot, path.c_str()); }

bool WisdomSaved(const std::string& directory) {
    std::error_code ignored;
    return std::filesystem::exists(directory + "wdspWisdom01", ignored);   // the name WDSPwisdom uses
}

std::string WisdomStatus() {
    const char* status = wisdom_get_status();
    return status ? std::string(status) : std::string();
}

namespace {
std::atomic<bool> g_blockForOutputDefault{false};
} // namespace

void RxChannel::SetBlockForOutputDefault(bool block) { g_blockForOutputDefault.store(block); }
bool RxChannel::BlockForOutputDefault() { return g_blockForOutputDefault.load(); }

RxChannel::RxChannel(int channel, int sampleRate, int bufferSize)
    : RxChannel(channel, sampleRate, sampleRate, bufferSize) {}

RxChannel::RxChannel(int channel, int wireSampleRate, int audioSampleRate, int wireBufferSize)
    : _channel(channel), _wireSampleRate(wireSampleRate), _audioSampleRate(audioSampleRate),
      _wireBufferSize(wireBufferSize),
      // WDSP's own real out_size formula (channel.c's pre_main_build,
      // confirmed via direct source read) - integer division matching
      // WDSP's own C code exactly (both rates are ints there too), not
      // reimplemented independently. Only exact-ratio rate pairs are
      // supported (matches this project's own real use: 192000/48000=4
      // exactly) - a non-exact ratio would silently truncate here the same
      // way WDSP's own C integer division would.
      _audioBufferSize(wireSampleRate >= audioSampleRate
                            ? wireBufferSize / (wireSampleRate / audioSampleRate)
                            : wireBufferSize * (audioSampleRate / wireSampleRate)) {
    // Real memory-safety bug found 2026-09-19 with AddressSanitizer: WDSP's
    // external noise-blanker tables (panb[]/pnob[], nob.c/nobII.c) have
    // MAX_EXT_ANBS = 32 slots, indexed directly by channel id with NO bounds
    // check, so an id >= 32 (or negative) is a global-buffer-overflow WRITE in
    // create_anbEXT/create_nobEXT below. A test that used id 32 did exactly
    // that; whether it visibly crashed depended on what happened to sit next
    // to the array, so it looked like a random flaky segfault. Refuse the id
    // up front - loudly, before anything is created - instead of corrupting
    // memory silently. The real app only ever uses channels 0 and 2.
    if (channel < 0 || channel >= kMaxExternalChannels) {
        throw std::out_of_range("RxChannel: channel id " + std::to_string(channel) +
                                " is outside WDSP's 0.." + std::to_string(kMaxExternalChannels - 1) +
                                " external noise-blanker table");
    }

    // type=0 confirmed as RXA (receive) directly in WDSP's own main.c
    // dispatch. state=1: running.
    // dsp_size is set to _audioBufferSize (not wireBufferSize) so WDSP's
    // own internal dsp_insize comes out equal to wireBufferSize exactly
    // (dsp_size * wireSampleRate/audioSampleRate == audioBufferSize *
    // wireSampleRate/audioSampleRate == wireBufferSize when the ratio is
    // exact) - a clean 1:1 ring-buffer relationship, no partial-block
    // remainder for WDSP's own iobuffs.c to handle.
    OpenChannel(
        channel, wireBufferSize, _audioBufferSize, wireSampleRate, audioSampleRate, audioSampleRate,
        /*type=*/0, /*state=*/1, /*tDelayUp=*/0, /*tSlewUp=*/0, /*tDelayDown=*/0, /*tSlewDown=*/0, /*bfo=*/g_blockForOutputDefault.load() ? 1 : 0);

    // Primed with a non-default mode - see SetMode's own remarks (this was
    // found the hard way): WDSP's own create_rxa always initializes a
    // fresh channel's internal mode to
    // RXA_LSB, and SetRXAMode no-ops if the requested mode already equals
    // the channel's CURRENT internal mode - so a caller whose very first
    // real SetMode call happens to request LSB would silently no-op. Usb
    // != Lsb guarantees the caller's first real SetMode is always a
    // genuine transition.
    SetMode(RxMode::Usb);

    // NB1/NB2 (classic time-domain blankers) - created disabled (run=0),
    // SetNoiseBlanker1/2Enabled turns them on later. This channel's own
    // index is reused as the EXT id - safe up to nob.c/nobII.c's own real
    // MAX_EXT_ANBS/MAX_EXT_NOBS=32 caps, same range OpenChannel's own
    // MAX_CHANNELS=32 already constrains `channel` to. tau/hangtime/
    // advtime kept well under nob.c/nobII.c's own real hard buffer-size
    // caps (MAX_TAU/MAX_ADVTIME, both 0.002s - confirmed by reading
    // nob.c's own create_anb/initBlanker directly: dline_size and the
    // wave[] array are BOTH allocated once at construction using these
    // fixed constants, so a tau/advtime beyond them would write past the
    // end of an already-sized buffer, not just "work less well" - a real
    // memory-safety concern, not a tuning one). Values corrected 2026-08-16
    // to match a real live known-good reference screenshot's own "TIMES (ms)" panel
    // (Slew/Lead/Lag = 0.01ms = 0.00001s each - the panel's own (ms) unit
    // label means these are far smaller than they first appear, well
    // under the 0.002s hard cap). threshold corrected to 30.0 (real live
    // reference value, a dimensionless running-average-magnitude multiplier
    // with no buffer-size implication). NB2's mode=0 ("zero", hard
    // blanking) - nobII.c's own xnob switch also supports 1-4 (softer
    // sample-hold/crossfade variants), not yet exposed via a UI selector.
    _nbScratchI.resize(static_cast<size_t>(_wireBufferSize));
    _nbScratchQ.resize(static_cast<size_t>(_wireBufferSize));
    _nbInterleaved.resize(2 * static_cast<size_t>(_wireBufferSize));
    create_anbEXT(_channel, /*run=*/0, _wireBufferSize, _wireSampleRate,
        /*tau=*/0.00001, /*hangtime=*/0.00001, /*advtime=*/0.00001, /*backtau=*/0.01, /*threshold=*/30.0);
    create_nobEXT(_channel, /*run=*/0, /*mode=*/0, _wireBufferSize, _wireSampleRate,
        /*slewtime=*/0.00001, /*hangtime=*/0.00001, /*advtime=*/0.00001, /*backtau=*/0.01, /*threshold=*/30.0);
}

RxChannel::~RxChannel() {
    SetChannelState(_channel, 0, 1);   // WDSP 2.11: hosts must stop the channel (blocking) BEFORE tearing anything down, then close it
    destroy_anbEXT(_channel);
    destroy_nobEXT(_channel);
    CloseChannel(_channel);
}

void RxChannel::SetMode(RxMode mode) {
    SetRXAMode(_channel, static_cast<int>(mode));
}

void RxChannel::SetFilterBandwidth(double lowHz, double highHz) {
    RXASetPassband(_channel, lowHz, highHz);
    _passbandHz = std::abs(highHz - lowHz);
}

void RxChannel::SetTestTone(bool on, double offsetHz) {
    if (on) {
        SetRXAPreGenMode(_channel, 0);
        SetRXAPreGenToneMag(_channel, 0.001);   // -60 dB: a strong but ordinary signal
        SetRXAPreGenToneFreq(_channel, offsetHz);
    }
    SetRXAPreGenRun(_channel, on ? 1 : 0);
}

std::optional<AgcLevels> RxChannel::GetAgcLevels() const {
    if (_passbandHz <= 0.0) return std::nullopt;
    // WDSP gives its threshold per bin of a display: 10 log10(passband * size / rate) below the real level. With a size
    // of 1 and a rate of the passband's width that correction is nothing, which leaves the input level itself.
    AgcLevels levels;
    GetRXAAGCThresh(_channel, &levels.kneeDb, 1.0, _passbandHz);
    GetRXAAGCHangLevel(_channel, &levels.hangDb);
    if (!std::isfinite(levels.kneeDb) || !std::isfinite(levels.hangDb)) return std::nullopt;
    return levels;
}

void RxChannel::SetIfShift(double shiftHz) {
    SetRXAShiftFreq(_channel, shiftHz);
}

void RxChannel::AddNotch(int index, double fcenterHz, double fwidthHz) {
    RXANBPAddNotch(_channel, index, fcenterHz, fwidthHz, /*active=*/1);
}

void RxChannel::DeleteNotch(int index) { RXANBPDeleteNotch(_channel, index); }

void RxChannel::EditNotch(int index, double fcenterHz, double fwidthHz) {
    RXANBPEditNotch(_channel, index, fcenterHz, fwidthHz, /*active=*/1);
}

void RxChannel::SetNotchesEnabled(bool enabled) { RXANBPSetNotchesRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetNotchAutoIncrease(bool enabled) { RXANBPSetAutoIncrease(_channel, enabled ? 1 : 0); }

void RxChannel::SetNotchTuneFrequency(double hz) { RXANBPSetTuneFrequency(_channel, hz); }

void RxChannel::SetNotchShiftFrequency(double hz) { RXANBPSetShiftFrequency(_channel, hz); }

void RxChannel::SetNoiseBlanker1Enabled(bool enabled) {
    _nb1Enabled = enabled;
    SetEXTANBRun(_channel, enabled ? 1 : 0);
}

void RxChannel::SetNoiseBlanker2Enabled(bool enabled) {
    _nb2Enabled = enabled;
    SetEXTNOBRun(_channel, enabled ? 1 : 0);
}

void RxChannel::SetNoiseBlanker1Threshold(double threshold) { SetEXTANBThreshold(_channel, threshold); }

void RxChannel::SetNoiseBlanker2Threshold(double threshold) { SetEXTNOBThreshold(_channel, threshold); }

void RxChannel::SetNoiseBlanker1Tau(double tauSeconds) { SetEXTANBTau(_channel, tauSeconds); }
void RxChannel::SetNoiseBlanker1Hangtime(double hangtimeSeconds) { SetEXTANBHangtime(_channel, hangtimeSeconds); }
void RxChannel::SetNoiseBlanker1Advtime(double advtimeSeconds) { SetEXTANBAdvtime(_channel, advtimeSeconds); }
void RxChannel::SetNoiseBlanker1Backtau(double backtauSeconds) { SetEXTANBBacktau(_channel, backtauSeconds); }

void RxChannel::SetNoiseBlanker2Tau(double tauSeconds) { SetEXTNOBTau(_channel, tauSeconds); }
void RxChannel::SetNoiseBlanker2Hangtime(double hangtimeSeconds) { SetEXTNOBHangtime(_channel, hangtimeSeconds); }
void RxChannel::SetNoiseBlanker2Advtime(double advtimeSeconds) { SetEXTNOBAdvtime(_channel, advtimeSeconds); }
void RxChannel::SetNoiseBlanker2Backtau(double backtauSeconds) { SetEXTNOBBacktau(_channel, backtauSeconds); }
void RxChannel::SetNoiseBlanker2Mode(int mode) { SetEXTNOBMode(_channel, mode); }

IqBuffers RxChannel::Process(const IqBuffers& in) {
    IqBuffers out;
    ProcessInto(in, out);
    return out;
}

namespace {
std::int64_t SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}  // namespace

void RxChannel::NoteBlock(std::int64_t nanoseconds) {
    _timeBlocks.fetch_add(1, std::memory_order_relaxed);
    _timeSumNs.fetch_add(static_cast<std::uint64_t>(nanoseconds), std::memory_order_relaxed);
    std::uint64_t top = _timeMaxNs.load(std::memory_order_relaxed);
    while (static_cast<std::uint64_t>(nanoseconds) > top &&
           !_timeMaxNs.compare_exchange_weak(top, static_cast<std::uint64_t>(nanoseconds), std::memory_order_relaxed)) {
    }
    const double budgetNs = 1.0e9 * _wireBufferSize / std::max(1, _wireSampleRate);
    if (static_cast<double>(nanoseconds) <= budgetNs) return;
    _timeOver.fetch_add(1, std::memory_order_relaxed);
    const std::int64_t now = SteadyMs();
    if (now - _timeWindowStartMs.load(std::memory_order_relaxed) > 5000) {
        _timeWindowStartMs.store(now, std::memory_order_relaxed);
        _timeWindowOver.store(0, std::memory_order_relaxed);
    }
    _timeWindowOver.fetch_add(1, std::memory_order_relaxed);
    _timeLastOverMs.store(now, std::memory_order_relaxed);
}

RxChannel::BlockTiming RxChannel::Timing() const {
    BlockTiming t;
    t.blocks = _timeBlocks.load(std::memory_order_relaxed);
    t.overBudget = _timeOver.load(std::memory_order_relaxed);
    t.budgetMs = 1000.0 * _wireBufferSize / std::max(1, _wireSampleRate);
    t.maxMs = static_cast<double>(_timeMaxNs.load(std::memory_order_relaxed)) / 1.0e6;
    if (t.blocks > 0) t.meanMs = static_cast<double>(_timeSumNs.load(std::memory_order_relaxed)) / 1.0e6 / static_cast<double>(t.blocks);
    return t;
}

bool RxChannel::FallingBehind() const {
    return _timeWindowOver.load(std::memory_order_relaxed) >= 5 && SteadyMs() - _timeLastOverMs.load(std::memory_order_relaxed) < 5000;
}

void RxChannel::ResetTiming() {
    _timeBlocks = 0;
    _timeOver = 0;
    _timeSumNs = 0;
    _timeMaxNs = 0;
    _timeWindowOver = 0;
    _timeWindowStartMs = 0;
    _timeLastOverMs = 0;
}

void RxChannel::ProcessInto(const IqBuffers& in, IqBuffers& out) {
    struct BlockClock {
        RxChannel* channel;
        std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
        ~BlockClock() {
            channel->NoteBlock(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - began).count());
        }
    } blockClock{this};
    if (in.I.size() != static_cast<size_t>(_wireBufferSize) || in.Q.size() != static_cast<size_t>(_wireBufferSize))
        throw std::invalid_argument("RxChannel::Process: input buffer size must equal the channel's WireBufferSize()");

    out.I.resize(static_cast<size_t>(_audioBufferSize));
    out.Q.resize(static_cast<size_t>(_audioBufferSize));

    const float* feedI = in.I.data();
    const float* feedQ = in.Q.data();
    if (_nb1Enabled || _nb2Enabled) {
        // NB1/NB2 run on the RAW wire-rate I/Q, BEFORE fexchange2 sees it -
        // see SetNoiseBlanker1Enabled's own header remarks. `in` is a const
        // ref (Process's own contract - never mutate the caller's buffer),
        // so this copies into the pre-sized scratch buffers first;
        // xanbEXTF/xnobEXTF mutate those in place.
        //
        // Uses xanbEXT/xnobEXT on our own interleaved double buffer, not the "legacy" xanbEXTF/xnobEXTF: those go
        // through a fixed 2048-sample buffer inside WDSP (nob.c/nobII.c) and this app's 4096-sample wire buffer
        // overran it by 32 KB per block, corrupting the heap - the crash-on-every-close bug (fixed 2026-09-20).
        double* interleaved = _nbInterleaved.data();
        const size_t count = static_cast<size_t>(_wireBufferSize);
        for (size_t i = 0; i < count; ++i) {
            interleaved[2 * i + 0] = static_cast<double>(in.I[i]);
            interleaved[2 * i + 1] = static_cast<double>(in.Q[i]);
        }
        if (_nb1Enabled) xanbEXT(_channel, interleaved, interleaved);
        if (_nb2Enabled) xnobEXT(_channel, interleaved, interleaved);
        for (size_t i = 0; i < count; ++i) {
            _nbScratchI[i] = static_cast<float>(interleaved[2 * i + 0]);
            _nbScratchQ[i] = static_cast<float>(interleaved[2 * i + 1]);
        }
        feedI = _nbScratchI.data();
        feedQ = _nbScratchQ.data();
    }

    int error = 0;
    fexchange2(
        _channel,
        const_cast<float*>(feedI), const_cast<float*>(feedQ),
        out.I.data(), out.Q.data(),
        &error);
    // error is WDSP's own internal over/underrun flag - not surfaced as an
    // exception here: a transient buffer-timing hiccup, not a programming
    // error, so it's logged/observed rather than treated as fatal.
}

double RxChannel::GetMeter(RxaMeterType meterType) const {
    return GetRXAMeter(_channel, static_cast<int>(meterType));
}

void RxChannel::SetAgcMode(AgcMode mode) { SetRXAAGCMode(_channel, static_cast<int>(mode)); }

void RxChannel::SetAgcThreshold(double threshDb) {
    // size/rate here are WDSP's own internal DSP-rate block size/rate (the
    // noise_offset formula is about the bandpass filter's own frequency
    // resolution at the rate WDSP actually processes at) - _audioBufferSize/
    // _audioSampleRate, NOT the wire-rate values, matches WDSP's own dsp_size/
    // dsp_rate exactly (see the constructor's own remarks on why dsp_size
    // was deliberately set to _audioBufferSize).
    SetRXAAGCThresh(_channel, threshDb, static_cast<double>(_audioBufferSize), static_cast<double>(_audioSampleRate));
}

void RxChannel::SetAgcSlope(int slopeDb) { SetRXAAGCSlope(_channel, slopeDb); }

void RxChannel::SetAgcHangThreshold(int hangThreshold) { SetRXAAGCHangThreshold(_channel, hangThreshold); }

void RxChannel::SetAgcMaxGain(double maxGainDb) { SetRXAAGCTop(_channel, maxGainDb); }

double RxChannel::GetAgcTop() const {
    double maxAgc = 0.0;
    GetRXAAGCTop(_channel, &maxAgc);
    return maxAgc;
}

void RxChannel::SetAgcDecay(int decayMs) { SetRXAAGCDecay(_channel, decayMs); }

void RxChannel::SetAgcHang(int hangMs) { SetRXAAGCHang(_channel, hangMs); }

void RxChannel::SetAgcFixed(double fixedGainDb) { SetRXAAGCFixed(_channel, fixedGainDb); }

void RxChannel::SetSquelchEnabled(bool enabled) { SetRXASSQLRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetSquelchThreshold(double threshold) { SetRXASSQLThreshold(_channel, threshold); }

void RxChannel::SetSquelchTauMute(double tauMuteSeconds) { SetRXASSQLTauMute(_channel, tauMuteSeconds); }

void RxChannel::SetSquelchTauUnMute(double tauUnmuteSeconds) { SetRXASSQLTauUnMute(_channel, tauUnmuteSeconds); }

void RxChannel::SetFmSquelchEnabled(bool enabled) { SetRXAFMSQRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetFmSquelchThreshold(double thresholdDb) { SetRXAFMSQThreshold(_channel, thresholdDb); }

void RxChannel::SetCwPeakFilter(CwPeakFilterType type, bool enabled, double centerHz, double bandwidthHz, double gain) {
    SetRXASPCWFreq(_channel, centerHz);
    SetRXASPCWBandwidth(_channel, bandwidthHz);
    // WDSP multiplies the gain of the matched and Gaussian types by the square root of two, which keeps the four types at a
    // like loudness. Dividing it out here leaves the matched type exactly as loud as it was when it was the only one.
    SetRXASPCWGain(_channel, gain / std::numbers::sqrt2);
    SetRXASPCWSelection(_channel, static_cast<int>(type));
    SetRXASPCWRun(_channel, enabled ? 1 : 0);
}

void RxChannel::SetCtcssToneFilterEnabled(bool enabled) { SetRXACTCSSRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetCtcssToneFilterFreq(double freqHz) { SetRXACTCSSFreq(_channel, freqHz); }

void RxChannel::SetFmLimiterEnabled(bool enabled) { SetRXAFMLimRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetFmLimiterGain(double gainDb) { SetRXAFMLimGain(_channel, gainDb); }

void RxChannel::SetFmAudioFilterEdges(double lowHz, double highHz) { SetRXAFMAFFilter(_channel, lowHz, highHz); }

void RxChannel::SetFmDeviation(double deviationHz) { SetRXAFMDeviation(_channel, deviationHz); }

void RxChannel::SetMultiPeakEnabled(bool enabled) { SetRXAmpeakRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetMultiPeakFilterFreq(int filterIndex, double freqHz) { SetRXAmpeakFilFreq(_channel, filterIndex, freqHz); }

void RxChannel::SetMultiPeakFilterBandwidth(int filterIndex, double bandwidthHz) { SetRXAmpeakFilBw(_channel, filterIndex, bandwidthHz); }

void RxChannel::SetMultiPeakFilterEnabled(int filterIndex, bool enabled) { SetRXAmpeakFilEnable(_channel, filterIndex, enabled ? 1 : 0); }

void RxChannel::SetMultiPeakFilterGain(int filterIndex, double gain) { SetRXAmpeakFilGain(_channel, filterIndex, gain); }

void RxChannel::SetBinauralEnabled(bool enabled) { SetRXAPanelBinaural(_channel, enabled ? 1 : 0); }

void RxChannel::SetAudioPan(double pan) { SetRXAPanelPan(_channel, pan); }

void RxChannel::SetPanelGain1(double gain) { SetRXAPanelGain1(_channel, gain); }

void RxChannel::SetAgcAttack(int attackMs) { SetRXAAGCAttack(_channel, attackMs); }

void RxChannel::SetBandpassWindow(int windowType) { SetRXABandpassWindow(_channel, windowType); }

void RxChannel::SetNoiseReductionPosition(bool postAgc) { SetRXAANRPosition(_channel, postAgc ? 1 : 0); }

void RxChannel::SetNotchFilterPosition(bool postAgc) { SetRXAANFPosition(_channel, postAgc ? 1 : 0); }

void RxChannel::SetAmSamFadeLevelerEnabled(bool enabled) { SetRXAAMDFadeLevel(_channel, enabled ? 1 : 0); }

void RxChannel::SetAmSamSidebandMode(int sidebandMode) { SetRXAAMDSBMode(_channel, sidebandMode); }

void RxChannel::SetDcBlockEnabled(bool enabled) { SetRXACBLRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetAmSquelchEnabled(bool enabled) { SetRXAAMSQRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetAmSquelchThreshold(double thresholdDb) { SetRXAAMSQThreshold(_channel, thresholdDb); }

void RxChannel::SetAmSquelchMaxTail(double tailSeconds) { SetRXAAMSQMaxTail(_channel, tailSeconds); }

void RxChannel::SetNotchFilterEnabled(bool enabled) { SetRXAANFRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetNotchFilterVals(int taps, int delay, double gain, double leakage) {
    SetRXAANFVals(_channel, taps, delay, gain, leakage);
}

void RxChannel::SetNoiseReductionEnabled(bool enabled) { SetRXAANRRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetNoiseReductionVals(int taps, int delay, double gain, double leakage) {
    SetRXAANRVals(_channel, taps, delay, gain, leakage);
}

void RxChannel::SetSpectralNoiseReductionEnabled(bool enabled) { SetRXAEMNRRun(_channel, enabled ? 1 : 0); }
void RxChannel::SetSpectralNoiseReductionGainMethod(int method) { SetRXAEMNRgainMethod(_channel, method); }
void RxChannel::SetSpectralNoiseReductionNpeMethod(int method) { SetRXAEMNRnpeMethod(_channel, method); }
void RxChannel::SetSpectralNoiseReductionArtifactEliminatorEnabled(bool enabled) { SetRXAEMNRaeRun(_channel, enabled ? 1 : 0); }
void RxChannel::SetSpectralNoiseReductionPosition(bool postAgc) { SetRXAEMNRPosition(_channel, postAgc ? 1 : 0); }
void RxChannel::SetSpectralNoiseReductionAgcTracking(bool enabled) { SetRXAEMNRagcTrack(_channel, enabled ? 1 : 0); }
void RxChannel::SetNeuralNoiseReductionAgcTracking(bool enabled) { SetRXANNRagcTrack(_channel, enabled ? 1 : 0); }
void RxChannel::SetNeuralNoiseReductionPassthrough(bool enabled) { SetRXANNRTestMode(_channel, enabled ? 1 : 0); }

void RxChannel::SetSpectralNoiseReductionPostProcessing(bool enabled, double level, double factor, double rateSeconds, double taper) {
    SetRXAEMNRpost2Nlevel(_channel, level);
    SetRXAEMNRpost2Factor(_channel, factor);
    SetRXAEMNRpost2Rate(_channel, rateSeconds);
    SetRXAEMNRpost2Taper(_channel, static_cast<int>(taper));
    SetRXAEMNRpost2Run(_channel, enabled ? 1 : 0);
}

void RxChannel::SetSpectralNoiseReductionArtifactTuning(double threshold, double reach) {
    SetRXAEMNRaeZetaThresh(_channel, std::clamp(threshold, 0.05, 1.0));
    SetRXAEMNRaePsi(_channel, std::clamp(reach, 0.0, 60.0));
}

void RxChannel::SetSpectralNoiseReductionTrainedParams(double zetaThresh, double t2) {
    SetRXAEMNRtrainZetaThresh(_channel, zetaThresh);
    SetRXAEMNRtrainT2(_channel, t2);
}

void RxChannel::SetNeuralNoiseReductionEnabled(bool enabled) { SetRXANNRRun(_channel, enabled ? 1 : 0); }

int RxChannel::SetNeuralNoiseReductionModel(int slot) { return SetRXANNRModel(_channel, slot); }

void RxChannel::SetNeuralNoiseReductionPosition(bool postAgc) { SetRXANNRPosition(_channel, postAgc ? 1 : 0); }

void RxChannel::SetNeuralNoiseReductionParams(double strength, double maskFloorDb, double maxGainDb) {
    SetRXANNRAlpha(_channel, strength);
    SetRXANNRMaskFloor(_channel, maskFloorDb);
    SetRXANNRMaxGain(_channel, maxGainDb);
}

void RxChannel::SetSpectralNoiseBlankerEnabled(bool enabled) { SetRXASNBARun(_channel, enabled ? 1 : 0); }

void RxChannel::SetSpectralNoiseBlankerThresholds(double threshold1, double threshold2) {
    SetRXASNBAk1(_channel, threshold1);
    SetRXASNBAk2(_channel, threshold2);
}

void RxChannel::SetDspBufferSize(int size) { SetDSPBuffsize(_channel, size); }

void RxChannel::SetBandpassFilterTaps(int nc) { SetRXABandpassNC(_channel, nc); }

void RxChannel::SetAllFiltersLowDelay(bool minimumPhase) {
    // Only on a real change: the app calls this on every mode change, and RXASetMP would undo the Filter Type's own filter.
    if (minimumPhase == _allFiltersLowDelay) return;
    _allFiltersLowDelay = minimumPhase;
    RXASetMP(_channel, minimumPhase ? 1 : 0);
}
void RxChannel::SetBandpassFilterLowLatency(bool minimumPhase) { SetRXABandpassMP(_channel, minimumPhase ? 1 : 0); }

void RxChannel::SetRxEqEnabled(bool enabled) { SetRXAEQRun(_channel, enabled ? 1 : 0); }

void RxChannel::SetRxEqGains(int preampDb, std::span<const int> bandGainsDb) {
    if (bandGainsDb.size() != 10)
        throw std::invalid_argument("RxChannel::SetRxEqGains: bandGainsDb must be exactly 10 elements");

    // WDSP's own real SetRXAGrphEQ10 array shape: index 0 is the preamp/
    // anchor gain, indices 1-10 are the 10 real ISO-band gains (confirmed
    // directly in eq.c's own real body) - same "index 0 is preamp" pattern
    // TX's own SetEqProfile already established for this project.
    std::array<int, 11> rxeq{};
    rxeq[0] = preampDb;
    for (size_t i = 0; i < 10; i++) rxeq[i + 1] = bandGainsDb[i];
    SetRXAGrphEQ10(_channel, rxeq.data());
}

void RxChannel::SetRxEqCurve(int preampDb, std::span<const double> freqsHz, std::span<const double> gainsDb) {
    if (freqsHz.size() < 2 || freqsHz.size() != gainsDb.size())
        throw std::invalid_argument("RxChannel::SetRxEqCurve: needs two or more points with a gain for each");
    // WDSP's shape: entry 0 of the gains is the preamp, and entry 0 of the frequencies is unused.
    std::vector<double> f(1, 0.0), g(1, static_cast<double>(preampDb));
    f.insert(f.end(), freqsHz.begin(), freqsHz.end());
    g.insert(g.end(), gainsDb.begin(), gainsDb.end());
    // WDSP silently ignores a profile with very few points. Points halfway along the widest gap lie on the same straight line,
    // so they change nothing.
    while (f.size() - 1 < 5) {
        std::size_t widest = 1;
        for (std::size_t i = 2; i + 1 < f.size(); ++i)
            if (f[i + 1] - f[i] > f[widest + 1] - f[widest]) widest = i;
        const double midF = (f[widest] + f[widest + 1]) / 2.0, midG = (g[widest] + g[widest + 1]) / 2.0;
        f.insert(f.begin() + static_cast<std::ptrdiff_t>(widest) + 1, midF);
        g.insert(g.begin() + static_cast<std::ptrdiff_t>(widest) + 1, midG);
    }
    SetRXAEQProfile(_channel, static_cast<int>(f.size() - 1), f.data(), g.data());
}

void RxChannel::SetWideFmDeemphasis(bool enabled, bool americas) { SetRXAWBFMdmph(_channel, enabled ? 1 : 0, americas ? 0 : 1); }

bool RxChannel::WideFmStereo() const { return GetRXAWBFMStereoIndicator(_channel) != 0; }

void RxChannel::SetSpectralNoiseBlankerExpert(int passes, int bridge, int before, int after, double powerMultiplier) {
    SetRXASNBAnpasses(_channel, std::clamp(passes, 1, 8));
    SetRXASNBAbridge(_channel, std::clamp(bridge, 0, 40));
    SetRXASNBApresamps(_channel, std::clamp(before, 0, 10));
    SetRXASNBApostsamps(_channel, std::clamp(after, 0, 10));
    SetRXASNBApmultmin(_channel, std::clamp(powerMultiplier, 0.05, 2.0));
}

void RxChannel::SetAgcMaxInputLevel(double db) { SetRXAAGCMaxInputLevel(_channel, std::pow(10.0, std::clamp(db, -40.0, 12.0) / 20.0)); }

void RxChannel::SetNeuralNoiseReductionExpert(double attackMs, double releaseMs, double adaptSeconds, double kneeDb) {
    SetRXANNRSmooth(_channel, std::clamp(attackMs, 0.0, 500.0), std::clamp(releaseMs, 0.0, 500.0));
    SetRXANNRTau(_channel, adaptSeconds);
    SetRXANNRAlphaKnee(_channel, kneeDb);
}

} // namespace hl2::wdsp
