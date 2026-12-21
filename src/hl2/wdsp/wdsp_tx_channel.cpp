#include "hl2/wdsp/wdsp_tx_channel.hpp"
#include "ps_correction_file.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

// Same "no WDSP headers, hand-declared extern C" approach as
// wdsp_channel.cpp (comm.h has no include guard - see that file's own
// remarks). OpenChannel/CloseChannel/fexchange2 are already declared
// there too - redeclaring identically here is fine (they resolve to the
// same linked symbols) and keeps this translation unit self-contained,
// matching that file's own established pattern rather than introducing
// a shared interop header neither file currently needs.
extern "C" {
void OpenChannel(
    int channel, int inSize, int dspSize, int inputSampleRate, int dspRate, int outputSampleRate,
    int type, int state, double tDelayUp, double tSlewUp, double tDelayDown, double tSlewDown, int bfo);
void CloseChannel(int channel);
// Real signature confirmed directly in this project's own vendored
// channel.c (WDSP) - state=0/dmode=1 triggers the blocking,
// cos^2-faded stop a known-good reference implementation uses on every
// key-up (see TxChannel::Stop's own header remarks). Returns the prior
// state, unused here.
int SetChannelState(int channel, int state, int dmode);
void fexchange2(int channel, float* iIn, float* qIn, float* iOut, float* qOut, int* error);
void SetTXAMode(int channel, int mode);
double GetTXAMeter(int channel, int mt);
void SetTXABandpassFreqs(int channel, double low, double high);
void SetTXABandpassNC(int channel, int nc);
void SetTXABandpassMP(int channel, int mp);
void SetTXAFMEmphMP(int channel, int mp);
void SetTXAFMMP(int channel, int mp);

// DSP internal buffer size, 2026-08-23 - real signature confirmed directly
// in this project's own vendored channel.c/channel.h (WDSP), same
// function RxChannel::SetDspBufferSize binds - channel.c's own real
// SetDSPBuffsize rebuilds only pre_main/post_main, leaving TxChannel's own
// Process()/BufferSize() I/O contract untouched. This is WDSP's internal
// DSP block size, DELIBERATELY distinct from the constructor's own
// bufferSize/dspSize split (see this class's own constructor remarks on
// the 2026-07-25 TX-audio-overspeed bug) - this setter only ever changes
// dsp_size live, never bufferSize.
void SetDSPBuffsize(int channel, int dsp_size);

// Signatures confirmed directly against this project's own vendored
// TXA.c/wcpAGC.c/cfcomp.c/compressor.c/osctrl.c (WDSP; originally verified against 2.00) - re-verified
// 2026-08-16 against those construction-time defaults directly (all
// confirmed exact: panel gain1=1.0, phrot 338Hz/8 stages, leveler off,
// ALC always-on with 1ms attack, CFC/compressor/CESSB all off by default).
void SetTXALevelerSt(int channel, int state);
// TX ALC on/off, 2026-09-04 (FreeDV plan) - the "always-on, no enable
// toggle" comment on wdsp_channel.hpp's SetAlcDecay was wrong: WDSP
// exposes exactly this real toggle, confirmed directly in this project's
// own vendored wcpAGC.c:570/wcpAGC.h:174. WDSP still creates ALC with
// run=1 at construction (that part of the old comment was correct) -
// this just makes it possible to turn back off after the fact.
void SetTXAALCSt(int channel, int state);
void SetTXALevelerAttack(int channel, int attackMs);
void SetTXALevelerDecay(int channel, int decayMs);
void SetTXALevelerHang(int channel, int hangMs);
void SetTXALevelerTop(int channel, double maxGainDb);
void SetTXAALCDecay(int channel, int decayMs);
void SetTXAALCMaxGain(int channel, double maxGainDb);
// Tier 5 secondary tuning knobs, 2026-08-15 - real signatures confirmed
// directly in this project's own vendored wcpAGC.c/bandpass.c/cfcomp.c.
void SetTXAALCAttack(int channel, int attackMs);
void SetTXAALCHang(int channel, int hangMs);
void SetTXABandpassWindow(int channel, int wintype);
void SetTXACFCOMPPosition(int channel, int position);
void SetTXAosctrlRun(int channel, int run);
void SetTXACompressorRun(int channel, int run);
void SetTXACompressorGain(int channel, double gainDb);
void SetTXACTCSSRun(int channel, int run);
void SetTXACTCSSFreq(int channel, double freqHz);
// FM Pre-Emphasis, 2026-08-16 - real signature confirmed in vendored emph.c.
// SetTXAFMEmphRun added as a patch to expose run control (standard FM voice
// pre-emphasis, frequency-dependent gain curve applied before TX).
void SetTXAFMEmphRun(int channel, int run);
void SetTXAFMPreEmphFreqs(int channel, double low, double high);
// FM TX audio filter - fmmod.c. Not TXA.c's SetTXAFMAFFilter, which also overwrites the pre-emphasis edges.
void SetTXAFMAFFreqs(int channel, double low, double high);
// FM transmit deviation, 2026-11-29 - fmmod.c. WDSP's own default is 5000 Hz.
void SetTXAFMDeviation(int channel, double deviation);
// AM Carrier Level, 2026-08-05 - real signature confirmed directly in
// this project's own vendored ammod.c.
void SetTXAAMCarrierLevel(int channel, double c_level);
void SetTXAPostGenRun(int channel, int run);
void SetTXAPostGenMode(int channel, int mode);
void SetTXAPostGenTTMag(int channel, double mag1, double mag2);
void SetTXAPostGenTTFreq(int channel, double freq1, double freq2);
void SetTXAPostGenToneMag(int channel, double mag);
void SetTXAPostGenToneFreq(int channel, double freq);
void SetTXAEQRun(int channel, int run);
void SetTXAEQProfile(int channel, int nfreqs, double* f, double* g);
void SetTXACFCOMPRun(int channel, int run);
void SetTXACFCOMPPeqRun(int channel, int run);
void SetTXACFCOMPprofile(int channel, int nfreqs, double* f, double* g, double* e);
void SetTXACFCOMPPrecomp(int channel, double precompDb);
void GetTXACFCOMPDisplayCompression(int channel, double* comp_values, int* ready);
void SetTXACFCOMPPrePeq(int channel, double prePeqDb);
void SetTXACFCOMPCompCurve(int channel, int deg, int r, int umethod);
void SetTXACFCOMPCompWeights(int channel, int nfreq, double* weights);
void GetTXACFCOMPCompDraw(int channel, double* x, double* y);
void SetTXACFCOMPPeqCurve(int channel, int deg, int r, int umethod);
void SetTXACFCOMPPeqWeights(int channel, int nfreq, double* weights);
void GetTXACFCOMPPeqDraw(int channel, double* x, double* y);
void SetTXAPHROTRun(int channel, int run);
void SetTXAPHROTCorner(int channel, double frequency);
void SetTXAPHROTNstages(int channel, int nstages);
void SetTXAPHROTReverse(int channel, int reverse);
void SetTXAPHROTAutoMode(int channel, int autoMode);
void SetTXAPHROTAutoReset(int channel);
void GetTXAPHROTAsymmetry(int channel, double* in_pos, double* in_neg, double* in_ratio,
    double* out_pos, double* out_neg, double* out_ratio, double* current_fc, double* auto_step);

// dexp.h/dexp.c - a completely separate id space from the TXA channel
// calls above (own pdexp[] array in WDSP), cross-checked directly
// against third_party/wdsp/Source/dexp.h/dexp.c (this project vendors
// the source, so these were read from the real declarations rather than
// dumpbin-reversed like the TXA exports above - dexp.h itself only
// __declspec(dllexport)'s create/destroy/flush/xdexp/SetDEXPSize/
// SetDEXPRate/SendAntiVOXData, but every PORT-tagged function in dexp.c
// is exported the same way the rest of this DLL's functions are, matching
// how SetTXALevelerSt etc. above are declared despite an identical lack
// of an explicit header prototype).
void create_dexp(
    int id, int run_dexp, int size, double* in, double* out, int rate,
    double dettau, double tattack, double tdecay, double thold, double exp_ratio, double hyst_ratio,
    double attack_thresh, int nc, int wtype, double lowcut, double highcut,
    int run_filt, int run_vox, int run_audelay, double audelay,
    void(__stdcall* pushvox)(int id, int active),
    int antivox_run, int antivox_size, int antivox_rate, double antivox_gain, double antivox_tau);
void destroy_dexp(int id);
void xdexp(int id);
void SetDEXPRun(int id, int run);
void SetDEXPDetectorTau(int id, double tau);
void SetDEXPAttackTime(int id, double time);
void SetDEXPReleaseTime(int id, double time);
void SetDEXPHoldTime(int id, double time);
void SetDEXPExpansionRatio(int id, double ratio);
void SetDEXPHysteresisRatio(int id, double ratio);
void SetDEXPAttackThreshold(int id, double thresh);
void SetDEXPLowCut(int id, double lowcut);
void SetDEXPHighCut(int id, double highcut);
void SetDEXPRunSideChannelFilter(int id, int run);
void SetDEXPRunAudioDelay(int id, int run);
void SetDEXPAudioDelay(int id, double delay);
void GetDEXPPeakSignal(int id, double* peak);

// patchpanel.c - real signature confirmed directly in this project's own
// vendored TXA.c (create_panel's own real gain1=1.0/inselect=2 call).
void SetTXAPanelGain1(int channel, double gain);

// PureSignal (calcc.c), 2026-08-14 - real signatures confirmed directly
// in this project's own vendored third_party/wdsp/Source/calcc.c (see
// TxChannel::SetPureSignalControl's own header remarks for the real
// scope/status of this feature).
void SetPSControl(int channel, int reset, int mancal, int automode, int turnon);
void SetPSRunCal(int channel, int run);
void SetPSLoopDelay(int channel, double delay);
void SetPSMoxDelay(int channel, double delay);
void SetPSHWPeak(int channel, double peak);
void SetPSFeedbackRate(int channel, int rate);
void pscc(int channel, int size, double* tx, double* rx);   // WDSP 2.1.1 guide section 6.3.20
void GetPSInfo(int channel, int* info);
void GetPSMaxTX(int channel, double* maxtx);
void GetPSDisp(int channel, double* x, double* ym, double* yc, double* ys, double* xm_cor, double* ym_cor, double* xa_cor, double* ya_cor,
               int* nsamps_out, int* cpts_out, double* phs_ref_deg_out);
void PSSaveCorr(int channel, char* filename);
void PSRestoreCorr(int channel, char* filename);
void SetPSMox(int channel, int mox);
double SetPSTXDelay(int channel, double delay);
}

namespace hl2::wdsp {

// WDSP's own real, hard-coded txa[] array size (third_party/wdsp/Source/
// comm.h's own `#define MAX_CHANNELS 32`) - see TxChannel::TxChannel's own
// remarks for the real bug this bounds check exists to prevent.
constexpr int kMaxChannels = 32;

// Internal WDSP TXA DSP-processing rate, 2026-08-24 - tried raising this
// to 96000 (matching the real reference C implementation's own hardcoded
// choice, cmaster.c's create_xmtr) to give CESSB/filter stages more
// Nyquist headroom, on the theory that every internal TXA stage already
// reads ch[channel].dsp_rate directly so this would benefit all of them
// with no other code changes needed. REVERTED same day: raising dsp_rate
// away from the input/output rate activates WDSP's own rsmpin/rsmpout
// resamplers (per TXAResCheck), and that genuinely broke TX output in
// this project's own unit tests - TUNE/Two-Tone/PanelGain1 all went
// completely silent (RMS exactly 0.0) even 1200+ Process() calls past the
// existing ~640-call cold-start warm-up this class's own tests already
// document. Root cause not yet understood (a resampler-priming
// interaction beyond the existing FIR-history warm-up, most likely) -
// not safe to test on real RF while unexplained. Left as a real,
// documented dead end so this isn't re-attempted blind; picking it back
// up needs understanding exactly why the resamplers stall out before
// trying again, not just re-flipping the number.
TxChannel::TxChannel(
    int channel, int sampleRate, int bufferSize, int dspSize,
    double tDelayUp, double tSlewUp, double tDelayDown, double tSlewDown)
    : _channel(channel), _sampleRate(sampleRate), _bufferSize(bufferSize), _zeroQ(static_cast<size_t>(bufferSize), 0.0f),
      _dexpIq(static_cast<size_t>(bufferSize) * 2, 0.0), _dexpScratch(static_cast<size_t>(bufferSize), 0.0f) {
    // Real memory-safety bug found 2026-09-27 (SIGSEGV, live-reproduced by
    // hl2::audio::ComputeFullChainSuggestedTxSettings's own unit tests -
    // see tx_mic_analysis.cpp's own kScratchChannelIndex remarks for the
    // full incident): WDSP's own vendored source hard-codes
    // `#define MAX_CHANNELS 32` and a fixed-size global `txa[MAX_CHANNELS]`
    // array (third_party/wdsp/Source/comm.h/TXA.c), indexed directly by
    // channel id with NO bounds check at all - an id >= 32 (or negative)
    // silently corrupts memory on every single WDSP call this class makes,
    // often not crashing until much later (it ran fine through simple
    // cases, only crashed on a real 10-band/10-node configuration), so it
    // can look like an unrelated, random, flaky bug far from its real
    // cause. Same real gap RxChannel's own constructor already closed
    // 2026-09-19 (kMaxExternalChannels, wdsp_channel.cpp) for a sibling
    // WDSP array - refuse the id up front, loudly, before anything is
    // created, instead of corrupting memory silently. The real app only
    // ever uses channel 1 for its own live TX.
    if (channel < 0 || channel >= kMaxChannels) {
        throw std::out_of_range("TxChannel: channel id " + std::to_string(channel) + " is outside WDSP's 0.." +
                                 std::to_string(kMaxChannels - 1) + " txa[] array");
    }

    // type=1 confirmed as TXA (transmit) directly in WDSP's own main.c
    // dispatch. state=1:
    // running. bufferSize and dspSize are passed through as the
    // genuinely separate in_size/dsp_size parameters channel.c's own
    // OpenChannel signature keeps apart - see this class's own
    // constructor remarks for why collapsing them was a real bug.
    //
    // bfo=1 ("block on output"), 2026-08-25 - real bug fix, found by
    // reading third_party/wdsp/Source/iobuffs.c directly: fexchange2's
    // r1/r2 ring buffer returns error=-2 and a ZERO-FILLED output block
    // whenever the internal DSP worker thread hasn't finished the next
    // dsp_size block yet (`if (a->bfo || doit) ... else { memset(out, 0,
    // ...); *error += -2; }`) - bfo=0 (this app's own value until now)
    // takes that early return; bfo=1 instead BLOCKS
    // (WaitForSingleObject on Sem_OutReady) until real processed output
    // is actually ready, so every call returns genuine phase-continuous
    // audio and the -2 gap can never happen at all. Cross-checked
    // against another SDR project, this project's own
    // hardware-confirmed-working reference on the SAME HL2,
    // docs/TX_ARCHITECTURAL_MAPPING.md:1564): their own OpenChannel call
    // notes this exact parameter as "the previously-wrong parameter, now
    // correct" after they hit the identical bug. Real user-visible
    // symptom this explains: TUNE's own comb-pattern spectral artifact
    // (evenly-spaced spurs around the carrier) traced to the "repeat the
    // last real buffer" workaround TxDspLoop used to paper over these
    // gaps with - splicing a stale 64-sample block into an otherwise
    // phase-continuous tone at a periodic cadence is exactly what
    // produces a periodic comb of spurs. That workaround is deleted now
    // that the root cause (bfo=0) is fixed instead of patched around.
    // Blocking here is safe: this only ever runs on TxDspLoop's own
    // dedicated pump thread (main_window.cpp), never on the WASAPI/ASIO
    // mic-capture driver callback thread itself - matches that other project's own
    // real architecture (a separate "cm_main TX" pump thread, never the
    // hardware capture callback, does the blocking WDSP exchange call).
    OpenChannel(
        channel, bufferSize, dspSize, sampleRate, sampleRate, sampleRate,
        /*type=*/1, /*state=*/1, tDelayUp, tSlewUp, tDelayDown, tSlewDown, /*bfo=*/1);

    // DEXP created in-place (in==out, both _dexpIq.data()) - see
    // SetDexpEnabled's own header remarks for the full story. Every
    // numeric default here is copied directly from a known-good
    // reference implementation's own native source (its create_dexp
    // call), not WDSP library defaults.
    create_dexp(
        channel, /*run_dexp=*/0, bufferSize, _dexpIq.data(), _dexpIq.data(), sampleRate,
        /*dettau=*/0.01, /*tattack=*/0.025, /*tdecay=*/0.100, /*thold=*/1.000,
        /*exp_ratio=*/4.000, /*hyst_ratio=*/0.750, /*attack_thresh=*/0.050,
        /*nc=*/256, /*wtype=*/0, /*lowcut=*/1000.0, /*highcut=*/2000.0,
        /*run_filt=*/0, /*run_vox=*/0, /*run_audelay=*/1, /*audelay=*/0.060,
        /*pushvox=*/nullptr,
        /*antivox_run=*/0, /*antivox_size=*/bufferSize, /*antivox_rate=*/sampleRate,
        /*antivox_gain=*/0.01, /*antivox_tau=*/0.01);
}

TxChannel::~TxChannel() {
    SetChannelState(_channel, 0, 1);   // WDSP 2.11: hosts must stop the channel (blocking) BEFORE tearing anything down, then close it
    destroy_dexp(_channel);
    CloseChannel(_channel);
}

void TxChannel::Start() { SetChannelState(_channel, 1, 0); }

void TxChannel::Stop(bool blocking) { SetChannelState(_channel, 0, blocking ? 1 : 0); }

void TxChannel::SetMode(TxMode mode) {
    _fmMode.store(mode == TxMode::Fm);
    SetTXAMode(_channel, static_cast<int>(mode));
}

void TxChannel::SetFilterBandwidth(double lowHz, double highHz) {
    SetTXABandpassFreqs(_channel, lowHz, highHz);
}

void TxChannel::SetFilterTaps(int taps) {
    SetTXABandpassNC(_channel, taps);
}

void TxChannel::SetDspBufferSize(int size) {
    SetDSPBuffsize(_channel, size);
}

void TxChannel::SetFilterLowLatency(bool lowLatency) {
    SetTXABandpassMP(_channel, lowLatency ? 1 : 0);
}

void TxChannel::SetFmFiltersLowDelay(bool minimumPhase) {
    SetTXAFMEmphMP(_channel, minimumPhase ? 1 : 0);
    SetTXAFMMP(_channel, minimumPhase ? 1 : 0);
}

IqBuffers TxChannel::Process(std::span<const float> micIn) {
    IqBuffers out;
    ProcessInto(micIn, out);
    return out;
}

void TxChannel::ProcessInto(std::span<const float> micIn, IqBuffers& out) {
    if (micIn.size() != static_cast<size_t>(_bufferSize))
        throw std::invalid_argument("TxChannel::Process: micIn size must equal the channel's bufferSize");

    out.I.resize(static_cast<size_t>(_bufferSize));
    out.Q.resize(static_cast<size_t>(_bufferSize));

    // DEXP always runs first, ahead of the whole TXA chain - mirrors
    // a known-good reference implementation's own real order (xdexp(tx)
    // before fexchange0). Q is always 0 in and stays exactly 0 out (DEXP only
    // ever applies a pointwise gain multiply). xdexp() is a harmless,
    // cheap passthrough when run_dexp is off (WDSP's own xdexp: "If DEXP
    // functionality is set to OFF, copy its input to overwrite its
    // output") - always calling it unconditionally, rather than branching
    // on enabled state here, matches this class's own established "trust
    // WDSP's own design" treatment of fexchange2's error -2 below.
    // TX DC block - see _dcBlockPrevIn/_dcBlockPrevOut's own header
    // remarks (wdsp_tx_channel.hpp) for the real hardware bug this fixes.
    // Applied here, ahead of DEXP/fexchange2, so nothing downstream ever
    // sees the raw mic signal's own DC bias.
    for (size_t i = 0; i < micIn.size(); i++) {
        float in = micIn[i];
        float outSample = in - _dcBlockPrevIn + 0.9975f * _dcBlockPrevOut;
        _dcBlockPrevIn = in;
        _dcBlockPrevOut = outSample;
        _dexpIq[2 * i] = static_cast<double>(outSample);
        _dexpIq[2 * i + 1] = 0.0;
    }
    xdexp(_channel);
    for (size_t i = 0; i < micIn.size(); i++) _dexpScratch[i] = static_cast<float>(_dexpIq[2 * i]);
    ApplyFmLowCut(_dexpScratch);   // ahead of the TXA chain, so its ALC still limits whatever comes out (CTCSS is added later)

    int error = 0;
    fexchange2(
        _channel,
        _dexpScratch.data(), _zeroQ.data(),
        out.I.data(), out.Q.data(),
        &error);
    // error is never inspected here - see this method's own doc comment
    // and the real 2026-08-01 fix this deliberately carries
    // forward: -2 ("not enough processed output ready yet") is WDSP's
    // own designed-in signal, always paired with output it has already
    // zero-filled correctly, not a failure to report. It's also the
    // ONLY error code this WDSP version's fexchange2 can ever produce
    // (confirmed by reading iobuffs.c directly) - matches RxChannel::
    // Process's own established treatment of this same status.
}

double TxChannel::GetMeter(TxaMeterType type) const {
    return GetTXAMeter(_channel, static_cast<int>(type));
}

double TxChannel::GetCfcLiveCompressionDb() const {
    std::array<double, 1025> bins{};
    int ready = 0;
    GetTXACFCOMPDisplayCompression(_channel, bins.data(), &ready);
    if (!ready) return _cfcLiveCompDb;
    // bins[i] is i/1024 of the way from 0 Hz to Nyquist.
    const double hzPerBin = (_sampleRate / 2.0) / 1024.0;
    double most = 0.0;
    for (int i = 0; i < 1025; ++i) {
        const double hz = i * hzPerBin;
        if (hz >= 300.0 && hz <= 3300.0) most = std::max(most, bins[static_cast<size_t>(i)]);
    }
    _cfcLiveCompDb = most;
    return most;
}

void TxChannel::SetLevelerEnabled(bool enabled) { SetTXALevelerSt(_channel, enabled ? 1 : 0); }
void TxChannel::SetAlcEnabled(bool enabled) { SetTXAALCSt(_channel, enabled ? 1 : 0); }
void TxChannel::SetLevelerAttack(int attackMs) { SetTXALevelerAttack(_channel, attackMs); }
void TxChannel::SetLevelerDecay(int decayMs) { SetTXALevelerDecay(_channel, decayMs); }
void TxChannel::SetLevelerHang(int hangMs) { SetTXALevelerHang(_channel, hangMs); }
void TxChannel::SetLevelerTop(double maxGainDb) { SetTXALevelerTop(_channel, maxGainDb); }

void TxChannel::SetAlcDecay(int decayMs) { SetTXAALCDecay(_channel, decayMs); }
void TxChannel::SetAlcMaxGain(double maxGainDb) { SetTXAALCMaxGain(_channel, maxGainDb); }

void TxChannel::SetAlcAttack(int attackMs) { SetTXAALCAttack(_channel, attackMs); }

void TxChannel::SetAlcHang(int hangMs) { SetTXAALCHang(_channel, hangMs); }

void TxChannel::SetBandpassWindow(int windowType) { SetTXABandpassWindow(_channel, windowType); }

void TxChannel::SetCfcPosition(bool postEq) { SetTXACFCOMPPosition(_channel, postEq ? 1 : 0); }

void TxChannel::SetCessbEnabled(bool enabled) { SetTXAosctrlRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetCompressorEnabled(bool enabled) { SetTXACompressorRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetCompressorGain(double gainDb) { SetTXACompressorGain(_channel, gainDb); }

void TxChannel::SetCtcssEnabled(bool enabled) { SetTXACTCSSRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetCtcssFreq(double freqHz) { SetTXACTCSSFreq(_channel, freqHz); }

void TxChannel::SetFmPreEmphasisEnabled(bool enabled) { SetTXAFMEmphRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetFmPreEmphasisFreqs(double lowHz, double highHz) { SetTXAFMPreEmphFreqs(_channel, lowHz, highHz); }

void TxChannel::SetFmTxAfFilter(double lowHz, double highHz) {
    _fmLowCutHz.store(lowHz);
    SetTXAFMAFFreqs(_channel, lowHz, highHz);
}

void TxChannel::ApplyFmLowCut(std::vector<float>& audio) {
    const double cutHz = _fmMode.load() ? _fmLowCutHz.load() : 0.0;
    if (cutHz <= 0.0) {
        _fmLowCutBuiltHz = 0.0;   // starts clean the next time it is used
        return;
    }
    if (cutHz != _fmLowCutBuiltHz) {
        constexpr double pi = 3.14159265358979323846;
        const double w = 2.0 * pi * cutHz / _sampleRate;
        for (size_t k = 0; k < _fmLowCut.size(); k++) {
            const double q = 1.0 / (2.0 * std::cos(pi * (2.0 * k + 1.0) / (4.0 * _fmLowCut.size())));
            const double alpha = std::sin(w) / (2.0 * q);
            const double a0 = 1.0 + alpha;
            HighPassSection& s = _fmLowCut[k];
            if (_fmLowCutBuiltHz == 0.0) s.z1 = s.z2 = 0.0;
            s.b0 = (1.0 + std::cos(w)) / (2.0 * a0);
            s.b1 = -2.0 * s.b0;
            s.a1 = -2.0 * std::cos(w) / a0;
            s.a2 = (1.0 - alpha) / a0;
        }
        _fmLowCutBuiltHz = cutHz;
    }
    for (float& sample : audio) {
        double v = sample;
        for (HighPassSection& s : _fmLowCut) {   // transposed direct form II; b2 equals b0 in a high-pass
            const double y = s.b0 * v + s.z1;
            s.z1 = s.b1 * v - s.a1 * y + s.z2;
            s.z2 = s.b0 * v - s.a2 * y;
            v = y;
        }
        sample = static_cast<float>(v);
    }
}
void TxChannel::SetFmDeviation(double deviationHz) { SetTXAFMDeviation(_channel, deviationHz); }

void TxChannel::SetAmCarrierLevelPercent(double percent) {
    // Real conversion formula confirmed directly in a known-good
    // reference implementation's own source (udTXAMCarrierLevel_ValueChanged)
    // - see this method's own header remarks.
    double cLevel = std::sqrt(percent / 100.0) * 0.5;
    SetTXAAMCarrierLevel(_channel, cLevel);
}

void TxChannel::SetTwoToneEnabled(bool enabled) {
    // PostGen ownership guard, audit finding 2026-08-29 - see
    // _postGenOwner's own header remarks. Enabling always claims
    // ownership outright (mode+run are shared registers, so this
    // correctly takes over from whatever the other mode had running,
    // turning "undefined which wins" into a deterministic "whichever
    // enable call came last wins, and is actually configured correctly").
    // Disabling only issues the real hardware RUN=0 command if THIS mode
    // is the one that currently owns the generator - disabling a mode
    // that was never the active owner must not silently stop the OTHER
    // mode's own generator out from under it.
    if (enabled) {
        SetTXAPostGenMode(_channel, 1);
        SetTXAPostGenRun(_channel, 1);
        _postGenOwner = PostGenOwner::TwoTone;
    } else if (_postGenOwner == PostGenOwner::TwoTone) {
        SetTXAPostGenRun(_channel, 0);
        _postGenOwner = PostGenOwner::None;
    }
}
void TxChannel::SetTwoToneFrequencies(double freq1Hz, double freq2Hz) { SetTXAPostGenTTFreq(_channel, freq1Hz, freq2Hz); }
void TxChannel::SetTwoToneMagnitudes(double mag1, double mag2) { SetTXAPostGenTTMag(_channel, mag1, mag2); }

void TxChannel::SetTuneToneEnabled(bool enabled) {
    // Same PostGen ownership guard as SetTwoToneEnabled above.
    if (enabled) {
        SetTXAPostGenMode(_channel, 0);
        SetTXAPostGenRun(_channel, 1);
        _postGenOwner = PostGenOwner::Tune;
    } else if (_postGenOwner == PostGenOwner::Tune) {
        SetTXAPostGenRun(_channel, 0);
        _postGenOwner = PostGenOwner::None;
    }
}
void TxChannel::SetTuneToneFrequency(double freqHz) { SetTXAPostGenToneFreq(_channel, freqHz); }
void TxChannel::SetTuneToneMagnitude(double mag) { SetTXAPostGenToneMag(_channel, mag); }

void TxChannel::SetEqEnabled(bool enabled) { SetTXAEQRun(_channel, enabled ? 1 : 0); }

void TxChannel::SetEqProfile(double preampDb, std::span<const double> frequenciesHz, std::span<const double> gainsDb) {
    if (frequenciesHz.size() != 10 || gainsDb.size() != 10)
        throw std::invalid_argument("TxChannel::SetEqProfile: must supply exactly 10 band frequencies and 10 band gains.");

    // Index 0 is WDSP's own internal preamp/anchor pair (F[0]=0.0,
    // G[0]=preamp) - confirmed directly in TXA.c's own create_eqp call
    // (default_F[0]=0.0) - handled internally so callers only think in
    // terms of "10 real bands".
    std::array<double, 11> f{};
    std::array<double, 11> g{};
    f[0] = 0.0;
    g[0] = preampDb;
    for (size_t i = 0; i < 10; i++) {
        f[i + 1] = frequenciesHz[i];
        g[i + 1] = gainsDb[i];
    }
    SetTXAEQProfile(_channel, 10, f.data(), g.data());
}

void TxChannel::SetCfcEnabled(bool enabled) { SetTXACFCOMPRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetCfcPostEqEnabled(bool enabled) { SetTXACFCOMPPeqRun(_channel, enabled ? 1 : 0); }

void TxChannel::SetCfcProfile(std::span<const double> frequenciesHz, std::span<const double> compDb, std::span<const double> postEqDb) {
    if (frequenciesHz.size() != compDb.size() || frequenciesHz.size() != postEqDb.size())
        throw std::invalid_argument("TxChannel::SetCfcProfile: frequency, compressor, and post-EQ spans must be the same length.");
    SetTXACFCOMPprofile(
        _channel, static_cast<int>(frequenciesHz.size()),
        const_cast<double*>(frequenciesHz.data()), const_cast<double*>(compDb.data()), const_cast<double*>(postEqDb.data()));
}

void TxChannel::SetCfcPrecomp(double precompDb) { SetTXACFCOMPPrecomp(_channel, precompDb); }
void TxChannel::SetCfcPrePeq(double prePeqDb) { SetTXACFCOMPPrePeq(_channel, prePeqDb); }

void TxChannel::InitCfcCompCurve() { SetTXACFCOMPCompCurve(_channel, /*deg=*/3, /*r=*/0, /*umethod=*/0); }
void TxChannel::SetCfcCompWeights(std::span<const double> weights) {
    SetTXACFCOMPCompWeights(_channel, static_cast<int>(weights.size()), const_cast<double*>(weights.data()));
}
void TxChannel::GetCfcCompCurve(std::span<double> x, std::span<double> y) {
    if (x.size() != 1024 || y.size() != 1024)
        throw std::invalid_argument("TxChannel::GetCfcCompCurve: x and y must each be exactly 1024 elements.");
    GetTXACFCOMPCompDraw(_channel, x.data(), y.data());
}

void TxChannel::InitCfcPostEqCurve() { SetTXACFCOMPPeqCurve(_channel, /*deg=*/3, /*r=*/0, /*umethod=*/0); }
void TxChannel::SetCfcPostEqWeights(std::span<const double> weights) {
    SetTXACFCOMPPeqWeights(_channel, static_cast<int>(weights.size()), const_cast<double*>(weights.data()));
}
void TxChannel::GetCfcPostEqCurve(std::span<double> x, std::span<double> y) {
    if (x.size() != 1024 || y.size() != 1024)
        throw std::invalid_argument("TxChannel::GetCfcPostEqCurve: x and y must each be exactly 1024 elements.");
    GetTXACFCOMPPeqDraw(_channel, x.data(), y.data());
}

void TxChannel::SetPhaseRotatorEnabled(bool enabled) { SetTXAPHROTRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetPhaseRotatorCorner(double frequencyHz) { SetTXAPHROTCorner(_channel, frequencyHz); }
void TxChannel::SetPhaseRotatorStages(int stages) { SetTXAPHROTNstages(_channel, stages); }
void TxChannel::SetPhaseRotatorReverse(bool reverse) { SetTXAPHROTReverse(_channel, reverse ? 1 : 0); }
void TxChannel::SetPhaseRotatorAutoMode(bool enabled) { SetTXAPHROTAutoMode(_channel, enabled ? 1 : 0); }

void TxChannel::ResetPhaseRotatorAuto() { SetTXAPHROTAutoReset(_channel); }

TxChannel::AsymmetryReadout TxChannel::GetPhaseRotatorAsymmetry() const {
    AsymmetryReadout r;
    GetTXAPHROTAsymmetry(_channel, &r.inPos, &r.inNeg, &r.inRatio, &r.outPos, &r.outNeg, &r.outRatio, &r.currentFc, &r.autoStep);
    return r;
}

void TxChannel::SetDexpEnabled(bool enabled) { SetDEXPRun(_channel, enabled ? 1 : 0); }
void TxChannel::SetDexpDetectorTau(double seconds) { SetDEXPDetectorTau(_channel, seconds); }
void TxChannel::SetDexpAttackTime(double seconds) { SetDEXPAttackTime(_channel, seconds); }
void TxChannel::SetDexpReleaseTime(double seconds) { SetDEXPReleaseTime(_channel, seconds); }
void TxChannel::SetDexpHoldTime(double seconds) { SetDEXPHoldTime(_channel, seconds); }
void TxChannel::SetDexpExpansionRatio(double ratio) { SetDEXPExpansionRatio(_channel, ratio); }
void TxChannel::SetDexpHysteresisRatio(double ratio) { SetDEXPHysteresisRatio(_channel, ratio); }
void TxChannel::SetDexpAttackThreshold(double threshold) { SetDEXPAttackThreshold(_channel, threshold); }
void TxChannel::SetDexpSideChannelFilterEnabled(bool enabled) { SetDEXPRunSideChannelFilter(_channel, enabled ? 1 : 0); }
void TxChannel::SetDexpSideChannelFilterEdges(double lowHz, double highHz) {
    SetDEXPLowCut(_channel, lowHz);
    SetDEXPHighCut(_channel, highHz);
}
void TxChannel::SetDexpLookAheadEnabled(bool enabled) { SetDEXPRunAudioDelay(_channel, enabled ? 1 : 0); }
void TxChannel::SetDexpLookAheadSeconds(double seconds) { SetDEXPAudioDelay(_channel, seconds); }
double TxChannel::GetDexpPeakSignal() const {
    double peak = 0.0;
    GetDEXPPeakSignal(_channel, &peak);
    return peak;
}

void TxChannel::SetPanelGain1(double linearGain) { SetTXAPanelGain1(_channel, linearGain); }

void TxChannel::SetPureSignalControl(bool reset, bool manualCal, bool autoMode, bool turnOn) {
    SetPSControl(_channel, reset ? 1 : 0, manualCal ? 1 : 0, autoMode ? 1 : 0, turnOn ? 1 : 0);
}

void TxChannel::SetPureSignalRunCal(bool run) { SetPSRunCal(_channel, run ? 1 : 0); }

void TxChannel::SetPureSignalLoopDelay(double delaySeconds) { SetPSLoopDelay(_channel, delaySeconds); }

void TxChannel::SetPureSignalMoxDelay(double delaySeconds) { SetPSMoxDelay(_channel, delaySeconds); }

void TxChannel::SetPureSignalHwPeak(double peak) { SetPSHWPeak(_channel, peak); }

void TxChannel::SetPureSignalFeedbackRate(int rateHz) { SetPSFeedbackRate(_channel, rateHz); }

} // namespace hl2::wdsp

namespace hl2::wdsp {

void TxChannel::FeedPureSignal(int size, double* txIq, double* rxIq) {
    if (size <= 0 || txIq == nullptr || rxIq == nullptr) return;
    pscc(_channel, size, txIq, rxIq);
}

std::array<int, 16> TxChannel::GetPureSignalInfo() const {
    std::array<int, 16> info{};
    GetPSInfo(_channel, info.data());
    return info;
}

void TxChannel::SetPureSignalMox(bool transmitting) { SetPSMox(_channel, transmitting ? 1 : 0); }

double TxChannel::SetPureSignalTxDelay(double delaySeconds) { return SetPSTXDelay(_channel, delaySeconds); }

TxChannel::PureSignalDisplay TxChannel::GetPureSignalDisplay() const {
    // WDSP writes as many points as its collector holds (about 4096) and 512 for each curve, without being told the room there is.
    constexpr size_t kSampleRoom = 16384, kCurveRoom = 512;
    PureSignalDisplay out;
    std::vector<double> x(kSampleRoom), ym(kSampleRoom), yc(kSampleRoom), ys(kSampleRoom);
    std::vector<double> xm(kCurveRoom), ymc(kCurveRoom), xa(kCurveRoom), yac(kCurveRoom);
    int samples = 0, points = 0;
    double reference = 0.0;
    GetPSDisp(_channel, x.data(), ym.data(), yc.data(), ys.data(), xm.data(), ymc.data(), xa.data(), yac.data(), &samples, &points, &reference);
    if (samples <= 0 || static_cast<size_t>(samples) > kSampleRoom || points <= 0 || static_cast<size_t>(points) > kCurveRoom) return out;
    x.resize(samples); ym.resize(samples); yc.resize(samples); ys.resize(samples);
    xm.resize(points); ymc.resize(points); xa.resize(points); yac.resize(points);
    out.level = std::move(x);
    out.gain = std::move(ym);
    out.phaseCos = std::move(yc);
    out.phaseSin = std::move(ys);
    out.gainCurveLevel = std::move(xm);
    out.gainCurve = std::move(ymc);
    out.phaseCurveLevel = std::move(xa);
    out.phaseCurveDeg = std::move(yac);
    out.phaseReferenceDeg = reference;
    return out;
}

bool TxChannel::SavePureSignalCorrection(const std::string& path) {
    if (path.empty() || path.size() > 255) return false;   // WDSP's own file name buffer is 256 bytes
    std::string copy = path;
    PSSaveCorr(_channel, copy.data());
    return true;
}

bool TxChannel::PureSignalCorrectionComplete(const std::string& path) { return IsPureSignalCorrectionComplete(path); }

bool TxChannel::RestorePureSignalCorrection(const std::string& path) {
    // Checked first: WDSP would go on to say a correction is applied even when the file could not be read.
    if (path.empty() || path.size() > 255 || !IsPureSignalCorrectionFile(path)) return false;
    std::string copy = path;
    SetPSControl(_channel, 1, 0, 0, 0);   // calibrating stops; the next line then holds what the file loads
    PSRestoreCorr(_channel, copy.data());
    return true;
}

double TxChannel::GetPureSignalMaxTx() const {
    double maxTx = 0.0;
    GetPSMaxTX(_channel, &maxTx);
    return maxTx;
}

} // namespace hl2::wdsp
