#include "plugin.hpp"
#include "widgets/Knobs.hpp"
#include "widgets/PanelTheme.hpp"
#include <cmath>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>
#include <memory>
#include <osdialog.h>

// ============================================================================
// Shared Widgets
// ============================================================================

struct theKICKTextLabel : TransparentWidget {
    std::string text;
    float fontSize;
    NVGcolor color;
    bool bold;

    theKICKTextLabel(Vec pos, Vec size, std::string text, float fontSize = 8.f,
                     NVGcolor color = nvgRGB(255, 255, 255), bool bold = true) {
        box.pos = pos;
        box.size = size;
        this->text = text;
        this->fontSize = fontSize;
        this->color = color;
        this->bold = bold;
    }

    void draw(const DrawArgs &args) override {
        nvgFontSize(args.vg, fontSize);
        nvgFontFaceId(args.vg, APP->window->uiFont->handle);
        nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

        if (bold) {
            nvgFillColor(args.vg, color);
            nvgText(args.vg, box.size.x / 2.f, box.size.y / 2.f, text.c_str(), NULL);
            nvgStrokeColor(args.vg, color);
            nvgStrokeWidth(args.vg, 0.3f);
            nvgText(args.vg, box.size.x / 2.f, box.size.y / 2.f, text.c_str(), NULL);
        } else {
            nvgFillColor(args.vg, color);
            nvgText(args.vg, box.size.x / 2.f, box.size.y / 2.f, text.c_str(), NULL);
        }
    }
};

struct theKICKWhiteBox : Widget {
    theKICKWhiteBox(Vec pos, Vec size) {
        box.pos = pos;
        box.size = size;
    }

    void draw(const DrawArgs &args) override {
        nvgBeginPath(args.vg);
        nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
        nvgFillColor(args.vg, nvgRGB(255, 255, 255));
        nvgFill(args.vg);
        nvgStrokeWidth(args.vg, 1.0f);
        nvgStrokeColor(args.vg, nvgRGBA(200, 200, 200, 255));
        nvgStroke(args.vg);
    }
};

// ============================================================================
// Voice engine
// ============================================================================
// The per-sample DSP of theKICK (phase, envelopes, modulation, feedback, tone LPF, drive,
// 2x oversampling, output stage) as a separate object, so the module and the waveform preview
// each run their own instance.
//
// 2026-12-09 sync with the theKICK AU engine (theKICK-AU TKKickCore.cpp processSingleSample /
// tk_kick_render / tk_kick_publish_source, header notes 2, 3, 10, 11), copied:
//   - Modes 0 PM, 1 RM, 2 EXP FM (the former AM slot), 3 SYNC. AM removed (user ruling: same as RM).
//   - Modulation signal m = the loaded WAV (peak-normalized to +-1) played at its own sample rate
//     * RATIO, linear interpolation, looped, restarted at its first sample on every trigger.
//     RATIO does not follow PITCH or the FREQ envelope. Depth d = MOD AMT / 10 * exp(-t / MOD DECAY).
//       PM:     sin(2 pi phase + feedback + 4 pi d m)
//       RM:     carrier * ((1 - d) + d m)
//       EXP FM: oscillator freq * 2^(5 V * d * m)    (+-5 V audio into the 1 V/oct input)
//       SYNC:   oscillator phase restarts at 0 at every upward zero crossing of the WAV, placed at
//               the sub-sample crossing time; oscillator freq * 2^(10 V * d); output = the
//               oscillator only. Stays synced at MOD AMT 0 (only a loaded WAV is required).
//     Oscillator frequency capped at 0.45 of the processing rate.
//   - 2x oversampling processed per output sample (both oversampled samples use that sample's
//     parameter values) and decimated with the AU polyphase IIR allpass halfband (12 coefficients,
//     HIIR method), unity DC gain. Replaces the sst HalfRateFilter 8-sample block.
// Kept from the VCV module (not in the AU): CV inputs, ACCENT input, +-10 V output and clip.
// The source samples are owned by the caller (src / srcCount / srcRate point at them).

// Halfband allpass coefficients (ascending) = theKICK AU TKKickCore kHB (HIIR method,
// transition band 0.02: passband flat to 0.23 fs_os, stopband <= -122 dB).
static constexpr int THEKICK_HB_COEFS = 12;
static const double THEKICK_HB[THEKICK_HB_COEFS] = {
    0.027155856726483182, 0.10300238556004092, 0.2130300459204143, 0.33933626891036317,
    0.4660275201204056, 0.5822470138570045, 0.68259076485235204, 0.76595528238687771,
    0.83396924102510495, 0.88969265368750683, 0.93680311116581516, 0.97923872973422099,
};

/// 2x -> 1x polyphase IIR halfband decimator (theKICK AU HalfbandDecimator, copied).
struct theKICKHalfbandDecimator {
    // Path 0 uses even-index coefficients, path 1 odd-index coefficients.
    float x0[THEKICK_HB_COEFS / 2] = {}, y0[THEKICK_HB_COEFS / 2] = {};
    float x1[THEKICK_HB_COEFS / 2] = {}, y1[THEKICK_HB_COEFS / 2] = {};

    void reset() {
        for (int i = 0; i < THEKICK_HB_COEFS / 2; i++) { x0[i] = y0[i] = x1[i] = y1[i] = 0.f; }
    }

    /// early, late = the two oversampled samples of one output sample (in time order).
    float process(float early, float late) {
        float a = late;
        for (int i = 0; i < THEKICK_HB_COEFS / 2; i++) {
            const float c = (float)THEKICK_HB[2 * i];
            const float y = (a - y0[i]) * c + x0[i];
            x0[i] = a;
            y0[i] = y;
            a = y;
        }
        float b = early;
        for (int i = 0; i < THEKICK_HB_COEFS / 2; i++) {
            const float c = (float)THEKICK_HB[2 * i + 1];
            const float y = (b - y1[i]) * c + x1[i];
            x1[i] = b;
            y1[i] = y;
            b = y;
        }
        return 0.5f * (a + b);
    }
};

struct theKICKEngine {
    static constexpr float PITCH_ENV_AMT_ENV_VOLTS = 10.f;
    static constexpr float PITCH_ENV_FREQ_MAX_RATIO = 0.45f;
    static constexpr float PITCH_ENV_FREQ_MIN_HZ = 1.f;
    // SYNC: MOD envelope full scale into the oscillator 1 V/oct input (AU kSyncEnvVolts).
    static constexpr float SYNC_ENV_VOLTS = 10.f;
    // EXP FM: +-5 V audio into the oscillator 1 V/oct input (AU kExpFmVolts).
    static constexpr float EXP_FM_VOLTS = 5.f;

    enum Mode { MODE_PM = 0, MODE_RM = 1, MODE_EXP_FM = 2, MODE_SYNC = 3 };

    // --- Cached params for processSingleSample ---
    struct ProcessState {
        float pitch = 47.f, sweep = 0.f, pitchTauSec = 0.017f, decayMs = 136.f, fold = 0.f,
              sampleFm = 0.f, fb = 0.f, toneCutoff = 20000.f;
        float ratio = 1.f, modDecayMs = 136.f;
        int mode = 0;
    };

    // --- DSP state ---
    float phase = 0.f;
    float pitchEnvTime = 0.f;
    float ampEnvTime = 0.f;
    bool active = false;

    // Feedback FM state
    float fbY1 = 0.f;
    float fbY2 = 0.f;

    // Accent (sampled on trigger, TR-808/909 style)
    // 0V → non-accented, 10V → fully accented; affects volume/sweep/drive
    float accentVolume = 1.f;      // 0.5 → 1.0 (+6 dB)
    float accentSweepMult = 1.f;   // 1.0x → 1.8x (pitch env depth)
    float accentDriveMult = 1.f;   // 1.0x → 1.26x (+2 dB pre-saturation gain)

    // LPF state (4-pole, 24dB/oct)
    float lpfState[4] = {};

    // Modulation envelope time, WAV read position (source samples), previous WAV value (SYNC
    // zero-crossing detector)
    float modEnvTime = 0.f;
    double srcPos = 0.0;
    float lastSync = 0.f;

    // Modulation source: peak-normalized WAV samples at srcRate (owned by the caller)
    const float* src = nullptr;
    int srcCount = 0;
    float srcRate = 48000.f;

    // --- 2x Oversampling (AU per-sample halfband) ---
    int oversampleRate = 2;
    theKICKHalfbandDecimator downFilter;

    // --- Envelope outputs (PITCH ENV / MOD ENV / AMP ENV / DUCK jacks, 2026-12-10) ---
    // Shapes 0..1 of the three internal envelopes as the engine computed them for the latest
    // processed sample (the last oversampled sub-sample), without Amt / accent / MOD AMT.
    // The MOD envelope is computed in every mode (also when the modulation is bypassed).
    // Each shape below ENV_OFF_THRESHOLD (= the voice stop threshold) is output as exactly 0.
    // After the voice goes silent (amp envelope under the threshold) the pitch / MOD envelope
    // times keep advancing until both shapes are under the threshold too (envRunning).
    static constexpr float ENV_OFF_THRESHOLD = 0.001f;
    float envPitchOut = 0.f;
    float envModOut = 0.f;
    float envAmpOut = 0.f;
    bool envRunning = false;

    struct EnvShapes {
        float pitch = 0.f, mod = 0.f, amp = 0.f;
    };
    // The three envelope shapes at the current envelope times (same expressions as the voice).
    EnvShapes envShapes(const ProcessState& state) const {
        EnvShapes e;
        e.pitch = std::exp(-pitchEnvTime / state.pitchTauSec);
        e.mod = std::exp(-modEnvTime / (state.modDecayMs * 0.001f));
        e.amp = std::exp(-ampEnvTime / (state.decayMs * 0.001f));
        return e;
    }
    void storeEnvOutputs(const EnvShapes& e) {
        envPitchOut = (e.pitch < ENV_OFF_THRESHOLD) ? 0.f : e.pitch;
        envModOut = (e.mod < ENV_OFF_THRESHOLD) ? 0.f : e.mod;
        envAmpOut = (e.amp < ENV_OFF_THRESHOLD) ? 0.f : e.amp;
    }

    // AU tk_kick_publish_source: non-finite samples -> 0, peak-normalized to +-1 (peak > 0.0001).
    static void normalizeSource(std::vector<float>& s) {
        float peak = 0.f;
        for (float& v : s) {
            if (!std::isfinite(v)) v = 0.f;
            peak = std::max(peak, std::fabs(v));
        }
        if (peak > 0.0001f) {
            const float g = 1.f / peak;
            for (float& v : s) v *= g;
        }
    }

    void resetOversampling() {
        downFilter.reset();
    }

    void resetVoice() {
        phase = 0.f;
        pitchEnvTime = 0.f;
        ampEnvTime = 0.f;
        active = false;
        fbY1 = 0.f;
        fbY2 = 0.f;
        accentVolume = 1.f;
        accentSweepMult = 1.f;
        accentDriveMult = 1.f;
        for (int i = 0; i < 4; i++) lpfState[i] = 0.f;
        modEnvTime = 0.f;
        srcPos = 0.0;
        lastSync = 0.f;
        envPitchOut = 0.f;
        envModOut = 0.f;
        envAmpOut = 0.f;
        envRunning = false;
    }

    // Trigger: restart the voice. accentConnected / accentVoltage = the ACCENT input at trigger time.
    void trigger(bool accentConnected, float accentVoltage) {
        phase = 0.f;
        pitchEnvTime = 0.f;
        ampEnvTime = 0.f;
        fbY1 = 0.f;
        fbY2 = 0.f;
        for (int i = 0; i < 4; i++) lpfState[i] = 0.f;
        srcPos = 0.0;
        lastSync = 0.f;
        modEnvTime = 0.f;
        active = true;
        envRunning = true;

        // Restart the oversampling filter (AU tk_kick_trigger)
        downFilter.reset();

        // Sample accent on trigger (TR-808/909 style: multi-parameter)
        // 0V → non-accented baseline, 10V → fully accented
        // Affects: volume (+6 dB), pitch sweep depth (+80%), drive (+2 dB)
        if (accentConnected) {
            float cv = clamp(accentVoltage / 10.f, 0.f, 1.f);
            accentVolume = 0.5f + cv * 0.5f;      // 0.5 → 1.0 (6 dB range)
            accentSweepMult = 1.f + cv * 0.8f;    // 1.0x → 1.8x
            accentDriveMult = 1.f + cv * 0.26f;   // 1.0x → 1.26x (+2 dB)
        } else {
            accentVolume = 1.f;
            accentSweepMult = 1.f;
            accentDriveMult = 1.f;
        }
    }

    // ========================================================================
    // Single sample DSP (called at oversampled rate)
    // ========================================================================

    float processSingleSample(const ProcessState& state, float sampleTime) {
        if (!active) return 0.f;

        // Pitch envelope (modular style): 0..10 V envelope env = 10 * exp(-t / tau),
        // attenuated by Amt (-1..1, attenuverter), driving pitch 1 V/Oct: freq = pitch * 2^(env * Amt).
        // Negative Amt = attack starts below PITCH and rises back to it.
        // tau = PITCH ENV DECAY in seconds (old BEND: tau = 0.015 / bend, same sound for same tau)
        // Accent multiplies Amt by up to 1.8x (more envelope depth, either polarity) for snappier attack.
        // Frequency is capped below Nyquist of the current (oversampled) processing rate,
        // and a downward sweep is floored at min(PITCH, 1 Hz).
        // All three envelope shapes for this sample (envelope times are only advanced at the end
        // of this function); also published for the envelope output jacks.
        const EnvShapes env = envShapes(state);
        storeEnvOutputs(env);
        float pitchEnvShape = env.pitch;  // 0..1
        float pitchEnvVolts = PITCH_ENV_AMT_ENV_VOLTS * pitchEnvShape * state.sweep * accentSweepMult;
        float freq = state.pitch * std::exp2(pitchEnvVolts);
        freq = std::min(freq, PITCH_ENV_FREQ_MAX_RATIO / sampleTime);
        freq = std::max(freq, std::min(state.pitch, PITCH_ENV_FREQ_MIN_HZ));

        // Self-feedback PM
        float fbPhase = 0.f;
        if (state.fb > 0.001f) {
            fbPhase = state.fb * 0.5f * (fbY1 + fbY2);
        }

        // Modulation signal (AU header notes 10, 11): the WAV at its original speed * RATIO,
        // looped. SYNC stays patched at every MOD AMT; the other modes are bypassed at 0.
        float m = 0.f;
        float d = 0.f;
        const bool isSync = state.mode == MODE_SYNC;
        const bool useMod = src != nullptr && srcCount >= 2 && (isSync || state.sampleFm > 0.01f);
        if (useMod) {
            const double n = (double)srcCount;
            if (srcPos >= n) srcPos = std::fmod(srcPos, n);
            const int i0 = (int)srcPos;
            const int i1 = (i0 + 1 < srcCount) ? i0 + 1 : 0;
            const float frac = (float)(srcPos - (double)i0);
            m = src[i0] * (1.f - frac) + src[i1] * frac;
            d = (state.sampleFm / 10.f) * env.mod;
            srcPos += (double)state.ratio * (double)srcRate * (double)sampleTime;
            while (srcPos >= n) srcPos -= n;
        }

        // Oscillator frequency with the 1 V/oct modulation of EXP FM / SYNC (AU header note 11).
        float oscFreq = freq;
        if (useMod && state.mode == MODE_EXP_FM) {
            oscFreq = freq * std::exp2(EXP_FM_VOLTS * d * m);
        } else if (useMod && isSync) {
            oscFreq = freq * std::exp2(SYNC_ENV_VOLTS * d);
        }
        oscFreq = std::min(oscFreq, PITCH_ENV_FREQ_MAX_RATIO / sampleTime);

        // Phase accumulator
        phase += oscFreq * sampleTime;
        while (phase >= 1.f) phase -= 1.f;
        while (phase < 0.f) phase += 1.f;
        // Hard sync: restart at 0 on every upward zero crossing of the WAV, placed at the
        // sub-sample crossing time (VCV Fundamental VCO).
        if (useMod && isSync) {
            if (lastSync < 0.f && m >= 0.f) {
                const float crossing = -lastSync / (m - lastSync);       // 0..1 within the sample
                phase = (1.f - crossing) * oscFreq * sampleTime;
                while (phase >= 1.f) phase -= 1.f;
            }
            lastSync = m;
        }

        float osc;
        if (useMod && state.mode == MODE_PM) {
            osc = std::sin(2.f * M_PI * phase + fbPhase + 4.f * M_PI * d * m);
        } else if (useMod && state.mode == MODE_RM) {
            osc = std::sin(2.f * M_PI * phase + fbPhase) * ((1.f - d) + d * m);
        } else {
            osc = std::sin(2.f * M_PI * phase + fbPhase);
        }

        // Update feedback state
        fbY2 = fbY1;
        fbY1 = osc;

        // Tone LPF (4-pole, 24dB/oct cascaded one-pole with frequency warping)
        float fc = state.toneCutoff * sampleTime;
        fc = clamp(fc, 0.0001f, 0.4999f);
        float wc = std::tan(M_PI * fc);
        float lpAlpha = wc / (1.f + wc);
        lpfState[0] = osc * lpAlpha + lpfState[0] * (1.f - lpAlpha);
        lpfState[1] = lpfState[0] * lpAlpha + lpfState[1] * (1.f - lpAlpha);
        lpfState[2] = lpfState[1] * lpAlpha + lpfState[2] * (1.f - lpAlpha);
        lpfState[3] = lpfState[2] * lpAlpha + lpfState[3] * (1.f - lpAlpha);
        float filtered = lpfState[3];

        // Post-LPF Drive: tanh saturation
        // Accent adds +2 dB pre-saturation gain for more harmonic punch
        if (state.fold > 0.01f) {
            float g = (1.f + state.fold * 0.5f) * accentDriveMult;  // 1~6x gain, accent boosts
            float tanhG = std::tanh(g);
            filtered = std::tanh(filtered * g) / tanhG;
        }

        // Amplitude envelope: simple exponential decay
        float ampEnv = env.amp;

        // Output: ±10V peak. |osc| <= 1 in every mode (sine; RM gain (1 - d) + d m with |m| <= 1),
        // unity-gain one-pole LPF cascade, drive normalized by tanh(g).
        // (The AU uses 8 V here before its / 10 output scaling; the VCV module keeps 10 V.)
        float output = filtered * ampEnv * 10.f;

        // Advance envelope times
        pitchEnvTime += sampleTime;
        ampEnvTime += sampleTime;
        modEnvTime += sampleTime;

        // Deactivate when silent
        if (ampEnv < 0.001f) {
            active = false;
        }

        return output;
    }

    // One output sample at the host rate (AU tk_kick_render inner loop) + accent volume + ±10V clip.
    float process(const ProcessState& state, float sampleTime) {
        // Envelope output tail: voice already silent, but the pitch / MOD envelopes are still
        // above the threshold -> keep advancing the envelope times and publish the shapes.
        if (!active) {
            if (envRunning) {
                storeEnvOutputs(envShapes(state));
                pitchEnvTime += sampleTime;
                ampEnvTime += sampleTime;
                modEnvTime += sampleTime;
            } else {
                envPitchOut = envModOut = envAmpOut = 0.f;
            }
        }

        float outputFinal;
        if (oversampleRate == 1) {
            outputFinal = processSingleSample(state, sampleTime);
        } else if (!active) {
            // Silent voice: keep feeding the decimator zeros so its tail rings out.
            outputFinal = downFilter.process(0.f, 0.f);
        } else {
            const float osSampleTime = sampleTime / 2.f;
            const float a = processSingleSample(state, osSampleTime);
            const float b = processSingleSample(state, osSampleTime);
            // Downsample 2x -> 1x. The halfband has unity DC gain: 1x and 2x give the same level.
            outputFinal = downFilter.process(a, b);
        }

        // Voice silent: the amp envelope output is 0; the tail ends when all three are 0.
        if (!active) {
            envAmpOut = 0.f;
            if (envPitchOut == 0.f && envModOut == 0.f) envRunning = false;
        }

        // Hard clip at ±10V (halfband overshoot safety; no limiter in this module)
        return clamp(outputFinal * accentVolume, -10.f, 10.f);
    }
};

// ============================================================================
// Waveform preview (theKICK AU TKWaveformPreview / TKPreviewModel, same algorithm)
// ============================================================================
// A separate theKICKEngine renders one hit offline from the current knob values on a worker
// thread: 48 kHz, accent equivalent of MIDI velocity 100, until the amplitude envelope reaches
// -60 dB (6.91 x DECAY), capped at 7 s; per-column min / max, normalized to the peak.
// Requests are latest-only: a request posted while one is rendering replaces any waiting one.
//
// Thread handling copies Bogaudio ChannelAnalyzer (BogaudioModules src/analyzer_base.hpp/.cpp):
// std::thread member, mutex + condition_variable, stop flag set under the mutex, notify, join
// in the destructor. The result hand-off copies the theKICK AU table publish (TKKickCore.cpp
// tk_kick_publish_table / tk_kick_render): three slots, the writer swaps its back slot into an
// atomic middle slot with a NEW bit, the reader swaps the middle slot into its front slot.
// The audio thread is never involved.

struct theKICKPreview {
    static constexpr int COLUMNS = 720;               // AU TKPreviewModel.columns
    static constexpr float SAMPLE_RATE = 48000.f;     // AU TKPreviewModel.sampleRate
    static constexpr float SECONDS_MAX = 7.f;         // AU: min(7.0, decaySec * 6.91)
    static constexpr float DECAY_TO_60DB = 6.91f;
    // AU velocity 100 / 127 = accent cv 0..1; VCV ACCENT volts = cv * 10.
    static constexpr float ACCENT_VOLTS = 10.f * 100.f / 127.f;

    struct Request {
        theKICKEngine::ProcessState state;
        int oversampleRate = 2;
        bool accentConnected = false;
        // Modulation source (peak-normalized WAV samples, shared with the module) and its rate
        // (AU TKPreviewRequest.source); null = no WAV loaded.
        std::shared_ptr<const std::vector<float>> source;
        float sourceRate = 48000.f;
    };

    // AU TKRenderedHit: the whole hit is kept so ZOOM only re-windows it (no engine run).
    struct Result {
        std::vector<float> buf;          // raw samples of the whole hit (volts, 48 kHz)
        float peak = 0.f;                // largest |sample| of the whole hit (volts)
        // Scope height reference (volts): the whole-hit peak divided by the accent volume the
        // preview was rendered with, i.e. the peak at full accent (accent volume 1.0, or ACCENT
        // unpatched). Real OUT / fullScale = AU "normalized shape x velocity" (see the display).
        float fullScale = 0.f;
        float lengthMs = 0.f;
        int gen = 0;                     // render generation (display cache key)
        bool valid = false;
    };

    // Length of the preview time axis in seconds for a DECAY value (ms).
    static float lengthSeconds(float decayMs) {
        return std::min(SECONDS_MAX, decayMs / 1000.f * DECAY_TO_60DB);
    }

    // AU TKPreviewModel.visibleMs: ZOOM travel 0..1 -> visible ms, logarithmic, 0 = whole hit,
    // 1 = MIN_VISIBLE_MS. AU minVisibleMs = 20 ms (one cycle at the default 47 Hz).
    static constexpr double MIN_VISIBLE_MS = 20.0;
    static double visibleMs(double lengthMs, double travel) {
        if (!(lengthMs > MIN_VISIBLE_MS)) return lengthMs;
        const double t = std::min(1.0, std::max(0.0, travel));
        return lengthMs * std::pow(MIN_VISIBLE_MS / lengthMs, t);
    }

    // AU TKPreviewModel.window: per-column min / max of the samples in 0..visibleMs, normalized
    // to the whole-hit peak. travel 0 = the whole buffer. peaks must hold COLUMNS * 2.
    // Returns the visible ms the columns cover.
    static double window(const Result& h, double travel, float* peaks) {
        const int total = (int)h.buf.size();
        if (total <= 0 || !(h.lengthMs > 0.f)) {
            for (int i = 0; i < COLUMNS * 2; i++) peaks[i] = 0.f;
            return 0.0;
        }
        const double vis = visibleMs(h.lengthMs, travel);
        const int n = vis >= h.lengthMs ? total
            : std::min(total, std::max(2, (int)std::round((double)total * vis / h.lengthMs)));
        const float scale = h.peak > 1e-6f ? 1.f / h.peak : 1.f;
        const float* bp = h.buf.data();
        for (int c = 0; c < COLUMNS; c++) {
            const int s0 = (int)((int64_t)c * n / COLUMNS);
            const int s1 = std::max(s0 + 1, (int)((int64_t)(c + 1) * n / COLUMNS));
            float lo = 0.f, hi = 0.f;
            for (int i = s0; i < std::min(s1, n); i++) {
                const float v = bp[i];
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            peaks[c * 2] = lo * scale;
            peaks[c * 2 + 1] = hi * scale;
        }
        return n == total ? (double)h.lengthMs : (double)h.lengthMs * (double)n / (double)total;
    }

    static void render(const Request& r, Result& out) {
        theKICKEngine e;
        e.oversampleRate = (r.oversampleRate == 1) ? 1 : 2;
        e.resetOversampling();
        if (r.source && r.source->size() >= 2) {
            e.src = r.source->data();
            e.srcCount = (int)r.source->size();
            e.srcRate = r.sourceRate;
        }
        e.trigger(r.accentConnected, ACCENT_VOLTS);

        const float seconds = lengthSeconds(r.state.decayMs);
        const int total = std::max(COLUMNS, (int)(seconds * SAMPLE_RATE));
        const float sampleTime = 1.f / SAMPLE_RATE;

        // Worker / UI thread only (never the audio thread): the buffer may grow here.
        out.buf.resize((size_t)total);
        float peak = 0.f;
        for (int i = 0; i < total; i++) {
            float v = e.process(r.state, sampleTime);
            if (!std::isfinite(v)) v = 0.f;
            out.buf[(size_t)i] = v;
            peak = std::max(peak, std::fabs(v));
        }
        out.peak = peak;
        out.fullScale = (e.accentVolume > 0.f) ? peak / e.accentVolume : peak;
        out.lengthMs = seconds * 1000.f;
        out.valid = true;
    }

    // --- result slots (writer: worker / first request; reader: UI thread) ---
    static constexpr int NEW_BIT = 4;
    Result results[3];
    std::atomic<int> middle{1};
    int backSlot = 2;    // writer side
    int frontSlot = 0;   // reader side

    // --- worker ---
    std::thread worker;
    std::mutex mutex;
    std::condition_variable cv;
    bool stop = false;          // guarded by mutex
    bool hasPending = false;    // guarded by mutex
    Request pending;            // guarded by mutex
    bool first = true;          // UI thread only

    ~theKICKPreview() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stop = true;
        }
        cv.notify_one();
        if (worker.joinable()) worker.join();
    }

    int renderGen = 0;   // writer side

    void publish() {
        results[backSlot].gen = ++renderGen;
        const int prev = middle.exchange(backSlot | NEW_BIT, std::memory_order_acq_rel);
        backSlot = prev & 3;
    }

    // UI thread. The first picture is rendered synchronously (AU requestNow: no empty frame on
    // open); later ones go to the worker.
    void request(Request r) {
        if (first) {
            first = false;
            render(r, results[backSlot]);
            publish();
            worker = std::thread(&theKICKPreview::work, this);
            return;
        }
        {
            std::lock_guard<std::mutex> lock(mutex);
            pending = std::move(r);
            hasPending = true;
        }
        cv.notify_one();
    }

    void work() {
        std::unique_lock<std::mutex> lock(mutex);
        while (true) {
            cv.wait(lock, [this] { return stop || hasPending; });
            if (stop) return;
            Request r = std::move(pending);
            hasPending = false;
            lock.unlock();
            render(r, results[backSlot]);
            publish();
            lock.lock();
        }
    }

    // UI thread: latest finished result (valid == false until the first one).
    const Result& latest() {
        if (middle.load(std::memory_order_relaxed) & NEW_BIT) {
            const int got = middle.exchange(frontSlot, std::memory_order_acq_rel);
            frontSlot = got & 3;
        }
        return results[frontSlot];
    }
};

// ============================================================================
// Module
// ============================================================================

struct theKICK : Module {
    int panelTheme = madzineDefaultTheme;
    float panelContrast = madzineDefaultContrast;

    enum ParamId {
        PITCH_PARAM,
        SWEEP_PARAM,
        BEND_PARAM,
        DECAY_PARAM,
        FOLD_PARAM,
        SAMPLE_PARAM,      // MOD AMT (id kept; was SAMPLE)
        FB_PARAM,
        TONE_PARAM,
        MODE_PARAM,        // PM / RM / EXP FM / SYNC, set from the context menu (not on the panel)
        RATIO_PARAM,       // log2 of the modulator ratio (-2..4 = 0.25x..16x), display 2^x
        MOD_DECAY_PARAM,   // modulation envelope time constant, knob travel (5 / 80 / 500 ms curve)
        PARAMS_LEN
    };
    enum InputId {
        TRIGGER_INPUT,
        PITCH_CV_INPUT,
        SWEEP_CV_INPUT,
        BEND_CV_INPUT,
        DECAY_CV_INPUT,
        FOLD_CV_INPUT,
        FB_CV_INPUT,
        TONE_CV_INPUT,
        SAMPLE_CV_INPUT,
        ACCENT_INPUT,
        RATIO_CV_INPUT,
        MOD_DECAY_CV_INPUT,
        INPUTS_LEN
    };
    enum OutputId {
        OUT_OUTPUT,
        // 2026-12-10: envelope outputs (added after the existing output, old patches keep ids)
        PITCH_ENV_OUTPUT,
        MOD_ENV_OUTPUT,
        AMP_ENV_OUTPUT,
        DUCK_OUTPUT,
        OUTPUTS_LEN
    };
    enum LightId {
        MODE_LIGHT_RED,
        MODE_LIGHT_GREEN,
        MODE_LIGHT_BLUE,
        LIGHTS_LEN
    };

    // --- DSP state ---
    // Voice DSP lives in theKICKEngine (the waveform preview runs its own instance).
    // The loaded WAV is the modulation signal, played at its own rate * RATIO with its own
    // MOD DECAY envelope (theKICK AU TKKickCore header notes 10, 11).
    theKICKEngine engine;
    dsp::SchmittTrigger triggerDetect;

    // --- Playhead for the waveform display (audio thread writes, display reads) ---
    // Samples elapsed since the last trigger. The trigger stores the sample rate, then resets the
    // count to 0 with release; the display loads the count with acquire, so the rate it reads
    // belongs to the same hit. -1 = no trigger yet. The display converts count / rate to the
    // real elapsed time and shows the scope while it is shorter than the preview length (no
    // playhead line is drawn: the user rejected it, 2026-12-09).
    std::atomic<int64_t> playheadSamples{-1};
    std::atomic<float> playheadRate{0.f};
    int64_t playheadElapsed = -1;   // audio thread only

    // --- Output recording for the scope display (audio thread writes, display reads) ---
    // User ruling 2026-12-09 ("he is an oscilloscope, so it can show it directly"): while a hit
    // plays the display draws the signal actually sent to OUT (CV and ACCENT included), not the
    // offline preview. Ring of the OUT voltage, allocated once with the module (the audio thread
    // never allocates), written lock free: one relaxed store per kept sample, then the running
    // count is stored with release; the display loads the count with acquire and reads only
    // samples older than it. Host rates above SCOPE_TARGET_RATE keep every Nth sample
    // (N = ceil(rate / SCOPE_TARGET_RATE), VCV Scope / Observer frame-skip idea), so the kept
    // rate is <= 48 kHz and SCOPE_CAPACITY (2^19 = 10.9 s at 48 kHz) holds the longest hit (7 s)
    // plus the 60 ms trigger search with room to spare (own choice).
    static constexpr float SCOPE_TARGET_RATE = 48000.f;
    static constexpr int64_t SCOPE_CAPACITY = (int64_t)1 << 19;
    static constexpr int64_t SCOPE_MASK = SCOPE_CAPACITY - 1;
    std::vector<std::atomic<float>> scopeBuf = std::vector<std::atomic<float>>((size_t)SCOPE_CAPACITY);
    std::atomic<int64_t> scopeWritten{0};   // kept samples written so far
    std::atomic<float> scopeRate{48000.f};  // kept sample rate (host rate / N)
    float scopeHostRate = 0.f;               // audio thread only
    int scopeDecim = 1;                      // audio thread only
    int scopeDecimCount = 0;                 // audio thread only
    int64_t scopeWriteLocal = 0;             // audio thread only

    // --- Modulation source (theKICK AU theKICKAU.mm installSource / fullState, copied) ---
    // Source = original WAV samples (first channel, original length) (AU _sourceData) and the
    // WAV sample rate (AU _sourceRate). Stored in the patch storage file (onSave / onAdd) and the
    // rate in JSON ("modOscSourceRate").
    std::vector<float> rawSamples;
    float sourceRate = 48000.f;
    // AU kTKDefaultSourceRate: patches saved before the rate was stored (version < 7) and the
    // old table-only fallback assume 48000 Hz (AU own choice, the rate was not stored).
    static constexpr float DEFAULT_SOURCE_RATE = 48000.f;
    // Peak-normalized copy of the source (AU tk_kick_publish_source), shared with the audio thread
    // slots below and with the waveform preview requests. UI thread only.
    std::shared_ptr<const std::vector<float>> modSource;
    bool hasSample = false;
    // Incremented whenever the source / hasSample change (UI thread), so the preview re-renders.
    std::atomic<int> tableVersion{0};
    // Display name of the loaded file (AU _tableName; AU default "MODULATION OSC").
    std::string sampleName;

    // Source hand-off UI thread -> audio thread = AU tk_kick_publish_source / tk_kick_render
    // triple buffer (exchange based, lock free): the UI thread owns sourceBack, the audio thread
    // owns sourceFront, sourceMiddle is shared. The UI thread fills its back slot, then swaps it
    // into the middle with the NEW bit; the audio thread swaps its front slot with the middle when
    // the NEW bit is set. No slot is touched by both sides; the audio thread never copies or
    // releases a shared_ptr (only reads the pointer), so it never frees memory.
    struct SourceSlot {
        std::shared_ptr<const std::vector<float>> samples;
        float rate = 48000.f;
    };
    static constexpr int SOURCE_NEW_BIT = 4;
    SourceSlot sourceSlots[3];
    std::atomic<int> sourceMiddle{1};
    int sourceFront = 0;   // audio thread only
    int sourceBack = 2;    // UI thread only

    // --- 2048-point table (AU _tableData / tk_table_from_source, copied) ---
    // No mode reads the table any more (AU header note 11). The AU still builds it from the
    // source with the frame size and keeps the frame size in its state; the frame size menu was
    // removed from the AU (and from here). Kept here as the JSON fallback of the source for
    // presets / copy-paste, which do not carry the patch storage file (see dataFromJson).
    static constexpr int TABLE_SIZE = 2048;
    float sampleTable[TABLE_SIZE] = {};
    // Frame size = window length in source samples (AU kFrameSizeOptions / TK_FRAME_SIZE_DEFAULT).
    // No longer user settable; patches keep their saved value.
    static constexpr int WAVE_POINT_OPTIONS[5] = {256, 512, 1024, 2048, 4096};
    static constexpr int WAVE_POINTS_DEFAULT = 2048;
    int wavePoints = WAVE_POINTS_DEFAULT;

    // AU tk_frame_size_sanitize: invalid value -> 2048.
    static int sanitizeWavePoints(int v) {
        for (int o : WAVE_POINT_OPTIONS) if (o == v) return v;
        return WAVE_POINTS_DEFAULT;
    }

    // Patch storage file holding the source samples (raw little-endian float32).
    static constexpr const char* SOURCE_FILE_NAME = "modulation_osc_source.f32";

    // --- Mode (modulation type) ---
    // 0=PM, 1=RM, 2=EXP FM, 3=SYNC (TKKickCore TKMode; AM removed, old AM patches load as RM)
    int modeValue = 0;

    // --- 2x Oversampling; decimator in engine ---
    int oversampleRate = 2;

    // --- Per-sample parameter smoothing (AU header note 2: one-pole, 10 ms, per output sample) ---
    // Applied to the knob values; CV is added after smoothing (the AU has no CV inputs, note 4),
    // so CV keeps its full speed. Each knob is smoothed in its own parameter domain: RATIO is
    // stored as log2 (= AU log-domain smoothing); PITCH ENV DECAY and MOD DECAY in knob travel on
    // their curves (the AU smooths ln(ms) / ms; here the CV acts on the travel, so the travel is
    // the domain the CV is added to).
    static constexpr float SMOOTH_MS = 10.f;   // AU kSmoothMs
    static constexpr int SMOOTH_COUNT = 10;
    static constexpr int SMOOTH_IDS[SMOOTH_COUNT] = {
        PITCH_PARAM, SWEEP_PARAM, BEND_PARAM, DECAY_PARAM, FOLD_PARAM,
        SAMPLE_PARAM, FB_PARAM, TONE_PARAM, RATIO_PARAM, MOD_DECAY_PARAM};
    float smoothed[PARAMS_LEN] = {};
    float smoothCoeff = 0.f;
    float smoothRate = 0.f;
    bool snapSmoothing = true;
    // Cached conversions, recomputed only when their input changes (AU lastToneKnob / exp2 only
    // while RATIO moves).
    float cachedToneKnob = NAN;
    float cachedToneCutoff = 20000.f;
    float cachedRatioLog2 = NAN;
    float cachedRatio = 1.f;

    // --- CV modulation display ---
    float pitchCvMod = 0.f;
    float sweepCvMod = 0.f;
    float bendCvMod = 0.f;
    // Cached travel -> ms conversion for PITCH ENV DECAY (recomputed only when travel changes)
    float cachedPitchEnvDecayTravel = -1.f;
    float cachedPitchEnvDecayMs = 15.f / 0.88f;
    float decayCvMod = 0.f;
    float foldCvMod = 0.f;
    float sampleCvMod = 0.f;
    float fbCvMod = 0.f;
    float toneCvMod = 0.f;
    float ratioCvMod = 0.f;
    float modDecayCvMod = 0.f;
    // Cached travel -> ms conversion for MOD DECAY (MOD DECAY curve)
    float cachedModDecayTravel = -1.f;
    float cachedModDecayMs = 136.f;

    // --- Cached params for processSingleSample ---
    using ProcessState = theKICKEngine::ProcessState;

    // RATIO / MOD DECAY ranges and defaults = theKICK AU TKKickCore kParams.
    // RATIO is stored as log2(ratio) so the knob travel is logarithmic (AU DisplayLogarithmic).
    static constexpr float RATIO_LOG2_MIN = -2.f;   // 0.25x
    static constexpr float RATIO_LOG2_MAX = 4.f;    // 16x
    // MOD DECAY: parameter value = knob travel x in [0, 1].
    // Since version 7 = AU kParams MOD DECAY curve (AU header note 7, second): 5 / 80 / 500 ms
    // (min / mid travel / max), same formula as PITCH ENV DECAY with MIN = 5 ms.
    // Version 6 used the PITCH ENV DECAY curve (3.75 / 80 / 500 ms); converted by ms on load.
    // Default = 136 ms (AU default).
    static constexpr double MOD_DECAY_MIN_MS = 5.0;
    static constexpr double MOD_DECAY_MID_MS = 80.0;
    static constexpr double MOD_DECAY_MAX_MS = 500.0;
    static constexpr double MOD_DECAY_DEFAULT_MS = 136.0;
    // Patches v4/v5 stored MOD DECAY in ms, 5 - 2000 ms linear (AU range).
    static constexpr double MOD_DECAY_V5_MIN_MS = 5.0;
    static constexpr double MOD_DECAY_V5_MAX_MS = 2000.0;
    // MOD DECAY CV: +1V = +0.1 of knob travel (same as PITCH ENV DECAY CV), clamped to 0..1.
    static constexpr float MOD_DECAY_CV_TRAVEL_PER_V = 0.1f;
    // Patches saved before version 4 had no MOD DECAY: the modulation followed the pitch
    // envelope shape (tau = PITCH ENV DECAY). On load MOD DECAY is set to that time (clamped).
    // Version key: "pitchEnvDecayVersion" (see PITCH_ENV_DECAY_VERSION).

    // PITCH ENV DECAY (was BEND). Parameter value = knob travel x in [0, 1].
    // ms(x) = MIN + (MAX - MIN) * (u^(2x) - 1) / (u^2 - 1), u = (MAX - MIN) / (MID - MIN) - 1,
    // so x = 0 -> 3.75 ms, x = 0.5 -> 80 ms, x = 1 -> 500 ms (monotonic, exponential-shaped).
    // (Before version 6: same formula with MAX = 5000 ms, see PITCH_ENV_DECAY_V5_MAX_MS.)
    // tau = ms / 1000 s (old BEND: tau = 0.015 / bend s, same sound for same tau).
    // Default = 15 / 0.88 ms (old BEND default 0.88).
    static constexpr double PITCH_ENV_DECAY_MIN_MS = 3.75;
    static constexpr double PITCH_ENV_DECAY_MID_MS = 80.0;
    static constexpr double PITCH_ENV_DECAY_MAX_MS = 500.0;
    static constexpr double PITCH_ENV_DECAY_V5_MAX_MS = 5000.0;
    static constexpr double PITCH_ENV_DECAY_DEFAULT_MS = 15.0 / 0.88;
    // Pitch env CV: +1V = +0.1 of knob travel (positive = longer), clamped to the knob range.
    static constexpr float PITCH_ENV_DECAY_CV_TRAVEL_PER_V = 0.1f;
    // Saved-patch format version (JSON key "pitchEnvDecayVersion"):
    //   key absent = v1: BEND value (0.5 - 4) in BEND_PARAM slot, Pitch Env Amt in Hz (0 - 500)
    //   2 = Pitch Env Decay stored as knob travel, Pitch Env Amt still in Hz (0 - 500)
    //   3 = Pitch Env Amt stored as attenuator 0..1 of a 10 V exponential envelope (1 V/Oct);
    //       the parameter later became an attenuverter -1..1, same key (v3 values are in range)
    //   4 = adds RATIO / MOD DECAY (modulation oscillator); pitch env values unchanged from v3
    //   5 = Modulation OSC table 2048 points, built from the source samples (patch storage) with
    //       the points setting (default 2048, no "whole file"); "sampleTable" holds the 2048 table.
    //       Before 5: "sampleTable" = 1024-point table, "wavePoints" 0 = whole file.
    //   6 = PITCH ENV DECAY curve max 5000 -> 500 ms (travel re-mapped by ms, > 500 ms clamped);
    //       MOD DECAY stored as knob travel on the same curve (was ms 5 - 2000).
    //   7 = theKICK AU 2026-12-09 engine: modes PM / RM / EXP FM / SYNC (old AM = 2 -> RM),
    //       modulation = the WAV source itself at its sample rate ("modOscSourceRate", missing ->
    //       48000), MOD DECAY curve 5 / 80 / 500 ms (v6 travel re-mapped by ms).
    static constexpr int PITCH_ENV_DECAY_VERSION = 7;

    // PITCH ENV AMT. The pitch envelope is a 0..10 V signal env(t) = 10 * exp(-t / tau).
    // Amt is its attenuverter (-1..1, shown as -100%..+100%, center = 0). The attenuated envelope
    // drives pitch 1 V/Oct:
    //   freq = PITCH * 2^(env(t) * Amt)   ->  Amt +100% = start 10 octaves above PITCH,
    //                                         Amt -100% = start 10 octaves below PITCH, rising back.
    // Default = old default converted: log2((47 + 260) / 47) / 10 (old: 260 Hz over PITCH 47 Hz).
    // v3 patches stored 0..1 in the same slot, so they load unchanged (no version bump).
    static constexpr float PITCH_ENV_AMT_ENV_VOLTS = theKICKEngine::PITCH_ENV_AMT_ENV_VOLTS;
    static constexpr float PITCH_ENV_AMT_DEFAULT = 0.27075f;
    // Pitch Env Amt CV: +1V = +0.1 (10%) of attenuverter, sum clamped to -1..1.
    static constexpr float PITCH_ENV_AMT_CV_PER_V = 0.1f;
    // Oscillator frequency ceiling as a fraction of the (oversampled) processing rate,
    // keeps the exponential sweep below Nyquist.
    static constexpr float PITCH_ENV_FREQ_MAX_RATIO = theKICKEngine::PITCH_ENV_FREQ_MAX_RATIO;
    // Floor for a negative (downward) sweep: the envelope may not pull the oscillator below 1 Hz.
    // Applied as max(freq, min(PITCH, 1 Hz)) so a PITCH that CV already put under 1 Hz is not
    // raised, and positive Amt (freq >= PITCH) is bit-identical to before.
    // Without the floor freq stays > 0 anyway (exp2 > 0; worst case 20 Hz * 2^-18), this only
    // keeps the downward sweep in an audible / DC-free range.
    static constexpr float PITCH_ENV_FREQ_MIN_HZ = theKICKEngine::PITCH_ENV_FREQ_MIN_HZ;

    // v1/v2 patches stored Pitch Env Amt as Hz added on top of PITCH. Same starting frequency:
    // PITCH * 2^(10 * amt) = PITCH + a  ->  amt = log2((p + a) / p) / 10.
    static float pitchEnvAmtFromLegacyHz(double a, double p) {
        if (!std::isfinite(a)) a = 260.0;
        if (!std::isfinite(p)) p = 47.0;
        a = std::max(a, 0.0);
        p = std::min(std::max(p, 20.0), 200.0);
        double amt = std::log2((p + a) / p) / (double)PITCH_ENV_AMT_ENV_VOLTS;
        return (float)std::min(std::max(amt, 0.0), 1.0);
    }

    static double pitchEnvDecayU() {
        return (PITCH_ENV_DECAY_MAX_MS - PITCH_ENV_DECAY_MIN_MS) / (PITCH_ENV_DECAY_MID_MS - PITCH_ENV_DECAY_MIN_MS) - 1.0;
    }
    static float pitchEnvDecayTravelToMs(float x) {
        double u = pitchEnvDecayU();
        double xc = std::isfinite(x) ? std::min(std::max((double)x, 0.0), 1.0) : 0.0;
        return (float)(PITCH_ENV_DECAY_MIN_MS + (PITCH_ENV_DECAY_MAX_MS - PITCH_ENV_DECAY_MIN_MS)
                       * (std::pow(u, 2.0 * xc) - 1.0) / (u * u - 1.0));
    }
    // Pre-version-6 curve (MAX = 5000 ms), only used to convert old patches.
    static double pitchEnvDecayV5TravelToMs(double x) {
        double u = (PITCH_ENV_DECAY_V5_MAX_MS - PITCH_ENV_DECAY_MIN_MS) / (PITCH_ENV_DECAY_MID_MS - PITCH_ENV_DECAY_MIN_MS) - 1.0;
        double xc = std::isfinite(x) ? std::min(std::max(x, 0.0), 1.0) : 0.0;
        return PITCH_ENV_DECAY_MIN_MS + (PITCH_ENV_DECAY_V5_MAX_MS - PITCH_ENV_DECAY_MIN_MS)
               * (std::pow(u, 2.0 * xc) - 1.0) / (u * u - 1.0);
    }
    static float pitchEnvDecayMsToTravel(double ms) {
        double u = pitchEnvDecayU();
        if (!std::isfinite(ms)) ms = PITCH_ENV_DECAY_DEFAULT_MS;
        double m = std::min(std::max(ms, PITCH_ENV_DECAY_MIN_MS), PITCH_ENV_DECAY_MAX_MS);
        double x = std::log(1.0 + (m - PITCH_ENV_DECAY_MIN_MS) * (u * u - 1.0) / (PITCH_ENV_DECAY_MAX_MS - PITCH_ENV_DECAY_MIN_MS))
                   / (2.0 * std::log(u));
        return (float)std::min(std::max(x, 0.0), 1.0);
    }

    struct PitchEnvDecayQuantity : ParamQuantity {
        float getDisplayValue() override {
            return pitchEnvDecayTravelToMs(getValue());
        }
        void setDisplayValue(float displayValue) override {
            if (!std::isfinite(displayValue)) return;
            setValue(pitchEnvDecayMsToTravel(displayValue));
        }
        std::string getDisplayValueString() override {
            return string::f("%.2f", getDisplayValue());
        }
    };

    // MOD DECAY curve (5 / 80 / 500 ms), same formula as PITCH ENV DECAY.
    static double modDecayU() {
        return (MOD_DECAY_MAX_MS - MOD_DECAY_MIN_MS) / (MOD_DECAY_MID_MS - MOD_DECAY_MIN_MS) - 1.0;
    }
    static float modDecayTravelToMs(float x) {
        double u = modDecayU();
        double xc = std::isfinite(x) ? std::min(std::max((double)x, 0.0), 1.0) : 0.0;
        return (float)(MOD_DECAY_MIN_MS + (MOD_DECAY_MAX_MS - MOD_DECAY_MIN_MS)
                       * (std::pow(u, 2.0 * xc) - 1.0) / (u * u - 1.0));
    }
    static float modDecayMsToTravel(double ms) {
        double u = modDecayU();
        if (!std::isfinite(ms)) ms = MOD_DECAY_DEFAULT_MS;
        double m = std::min(std::max(ms, MOD_DECAY_MIN_MS), MOD_DECAY_MAX_MS);
        double x = std::log(1.0 + (m - MOD_DECAY_MIN_MS) * (u * u - 1.0) / (MOD_DECAY_MAX_MS - MOD_DECAY_MIN_MS))
                   / (2.0 * std::log(u));
        return (float)std::min(std::max(x, 0.0), 1.0);
    }

    struct ModDecayQuantity : ParamQuantity {
        float getDisplayValue() override {
            return modDecayTravelToMs(getValue());
        }
        void setDisplayValue(float displayValue) override {
            if (!std::isfinite(displayValue)) return;
            setValue(modDecayMsToTravel(displayValue));
        }
        std::string getDisplayValueString() override {
            return string::f("%.2f", getDisplayValue());
        }
    };

    // ========================================================================
    // Constructor
    // ========================================================================

    theKICK() {
        config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

        configParam(PITCH_PARAM, 20.f, 200.f, 47.f, "Freq", " Hz");
        // Attenuverter -1..1 of 10 V env (1 V/Oct). defaultValue = 0 (centre) so double-click /
        // per-knob reset returns to the zero dot; the starting value of a new module stays
        // PITCH_ENV_AMT_DEFAULT (set right after, and again in onReset for Initialize).
        configParam(SWEEP_PARAM, -1.f, 1.f, 0.f, "Freq Amt", "%", 0.f, 100.f);
        params[SWEEP_PARAM].setValue(PITCH_ENV_AMT_DEFAULT);
        configParam<PitchEnvDecayQuantity>(BEND_PARAM, 0.f, 1.f,
                    pitchEnvDecayMsToTravel(PITCH_ENV_DECAY_DEFAULT_MS), "F. Decay", " ms");
        configParam(DECAY_PARAM, 10.f, 1000.f, 136.f, "Decay", " ms");
        configParam(FOLD_PARAM, 0.f, 10.f, 0.3f, "Fold");
        configParam(SAMPLE_PARAM, 0.f, 10.f, 0.f, "Mod Amt");
        configParam(FB_PARAM, 0.f, 1.f, 0.f, "Feedback");
        configParam(TONE_PARAM, 0.f, 10.f, 10.f, "LPF");
        configSwitch(MODE_PARAM, 0.f, 3.f, 0.f, "Mod Mode", {"PM", "RM", "EXP FM", "SYNC"});
        configParam(RATIO_PARAM, RATIO_LOG2_MIN, RATIO_LOG2_MAX, 0.f, "Ratio", "x", 2.f);
        configParam<ModDecayQuantity>(MOD_DECAY_PARAM, 0.f, 1.f,
                    modDecayMsToTravel(MOD_DECAY_DEFAULT_MS), "M. Decay", " ms");

        configInput(TRIGGER_INPUT, "Trigger");
        configInput(PITCH_CV_INPUT, "Freq CV (V/Oct)");
        configInput(SWEEP_CV_INPUT, "Freq Amt CV");
        configInput(BEND_CV_INPUT, "F. Decay CV");
        configInput(DECAY_CV_INPUT, "Decay CV");
        configInput(FOLD_CV_INPUT, "Fold CV");
        configInput(FB_CV_INPUT, "Feedback CV");
        configInput(TONE_CV_INPUT, "LPF CV");
        configInput(SAMPLE_CV_INPUT, "Mod Amt CV");
        configInput(ACCENT_INPUT, "Accent");
        configInput(RATIO_CV_INPUT, "Ratio CV (1V/Oct)");
        configInput(MOD_DECAY_CV_INPUT, "M. Decay CV");

        configOutput(OUT_OUTPUT, "Kick Output");
        configOutput(PITCH_ENV_OUTPUT, "Pitch envelope (F. Decay, 0-10 V)");
        configOutput(MOD_ENV_OUTPUT, "Mod envelope (M. Decay, 0-10 V)");
        configOutput(AMP_ENV_OUTPUT, "Amp envelope (Decay, 0-10 V)");
        configOutput(DUCK_OUTPUT, "Duck (10 V - amp envelope)");

        configLight(MODE_LIGHT_RED, "Mode Red");
        configLight(MODE_LIGHT_GREEN, "Mode Green");
        configLight(MODE_LIGHT_BLUE, "Mode Blue");
    }

    // ========================================================================
    // Oversampling setup
    // ========================================================================

    void setupOversamplingFilters() {
        engine.resetOversampling();
    }

    void onSampleRateChange() override {
        setupOversamplingFilters();
    }

    void onReset() override {
        // Module Initialize: Rack has just reset every param to its defaultValue (FREQ AMT = 0);
        // restore the new-module starting value.
        params[SWEEP_PARAM].setValue(PITCH_ENV_AMT_DEFAULT);
        engine.resetVoice();
        modeValue = 0;
        wavePoints = WAVE_POINTS_DEFAULT;
        clearSample();
        snapSmoothing = true;
        setupOversamplingFilters();
    }

    // ========================================================================
    // Sample loading
    // ========================================================================

    void loadSampleFromFile() {
        char* path = osdialog_file(OSDIALOG_OPEN, NULL, NULL,
                                   osdialog_filters_parse("WAV:wav"));
        if (!path) return;
        loadSampleTable(std::string(path));
        OSDIALOG_FREE(path);
    }

    void loadSampleTable(const std::string& path) {
        FILE* file = std::fopen(path.c_str(), "rb");
        if (!file) {
            WARN("theKICK: Could not open WAV: %s", path.c_str());
            return;
        }

        // Read RIFF header
        char riff[4] = {0}, wave[4] = {0};
        uint32_t fileSize = 0;
        if (std::fread(riff, 1, 4, file) != 4 ||
            std::fread(&fileSize, 4, 1, file) != 1 ||
            std::fread(wave, 1, 4, file) != 4 ||
            std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(wave, "WAVE", 4) != 0) {
            std::fclose(file);
            WARN("theKICK: Invalid WAV: %s", path.c_str());
            return;
        }

        // Find fmt and data chunks
        uint16_t numChannels = 0;
        uint32_t sampleRate = 0;
        uint16_t bitsPerSample = 0;
        uint32_t dataSize = 0;
        long dataPos = 0;
        bool headerOk = true;

        while (!std::feof(file)) {
            char chunkId[4] = {0};
            uint32_t chunkSize = 0;
            if (std::fread(chunkId, 1, 4, file) != 4) break;
            if (std::fread(&chunkSize, 4, 1, file) != 1) break;

            if (std::memcmp(chunkId, "fmt ", 4) == 0) {
                uint16_t audioFormat = 0;
                if (chunkSize < 16 ||
                    std::fread(&audioFormat, 2, 1, file) != 1 ||
                    std::fread(&numChannels, 2, 1, file) != 1 ||
                    std::fread(&sampleRate, 4, 1, file) != 1 ||
                    std::fseek(file, 6, SEEK_CUR) != 0 ||
                    std::fread(&bitsPerSample, 2, 1, file) != 1 ||
                    std::fseek(file, chunkSize - 16, SEEK_CUR) != 0) {
                    headerOk = false;
                    break;
                }
            } else if (std::memcmp(chunkId, "data", 4) == 0) {
                dataSize = chunkSize;
                dataPos = std::ftell(file);
                break;
            } else {
                if (std::fseek(file, chunkSize, SEEK_CUR) != 0) {
                    headerOk = false;
                    break;
                }
            }
        }

        if (!headerOk || dataSize == 0 || dataPos <= 0) {
            std::fclose(file);
            WARN("theKICK: No audio data in WAV: %s", path.c_str());
            return;
        }

        // Validate header fields before using them as divisors / sizes
        int bytesPerSample = bitsPerSample / 8;
        uint32_t frameBytes = (uint32_t)numChannels * (uint32_t)bytesPerSample;
        if (numChannels == 0 || bytesPerSample == 0 || sampleRate == 0 || frameBytes == 0) {
            std::fclose(file);
            WARN("theKICK: Invalid WAV format: %s", path.c_str());
            return;
        }

        // Clamp the data size to what the file actually contains
        long fileEnd = -1;
        if (std::fseek(file, 0, SEEK_END) == 0)
            fileEnd = std::ftell(file);
        if (fileEnd < dataPos || std::fseek(file, dataPos, SEEK_SET) != 0) {
            std::fclose(file);
            WARN("theKICK: Could not read WAV data: %s", path.c_str());
            return;
        }
        if ((unsigned long)(fileEnd - dataPos) < (unsigned long)dataSize) {
            WARN("theKICK: WAV data is truncated: %s", path.c_str());
            dataSize = (uint32_t)(fileEnd - dataPos);
        }

        uint32_t frameCount = dataSize / frameBytes;
        if (frameCount == 0 || frameCount > 0x7FFFFFFFu) {
            std::fclose(file);
            WARN("theKICK: No audio data in WAV: %s", path.c_str());
            return;
        }
        int numFrames = (int)frameCount;

        // Read all samples into temp buffer (mono, first channel)
        std::vector<float> rawSamples;
        rawSamples.reserve(numFrames);

        bool readOk = true;
        for (int i = 0; i < numFrames; i++) {
            float sample = 0.f;
            if (bitsPerSample == 16) {
                int16_t s16 = 0;
                if (std::fread(&s16, 2, 1, file) != 1) { readOk = false; break; }
                sample = s16 / 32768.f;
                if (numChannels >= 2 &&
                    std::fseek(file, (numChannels - 1) * 2, SEEK_CUR) != 0) { readOk = false; break; }
            } else if (bitsPerSample == 24) {
                uint8_t bytes[3] = {0, 0, 0};
                if (std::fread(bytes, 1, 3, file) != 3) { readOk = false; break; }
                int32_t s24 = (bytes[2] << 24) | (bytes[1] << 16) | (bytes[0] << 8);
                s24 >>= 8;
                sample = s24 / 8388608.f;
                if (numChannels >= 2 &&
                    std::fseek(file, (numChannels - 1) * 3, SEEK_CUR) != 0) { readOk = false; break; }
            } else {
                // Unsupported bit depth: sample stays silent, nothing to read
            }
            rawSamples.push_back(sample);
        }
        std::fclose(file);

        if (!readOk) {
            WARN("theKICK: Could not read WAV data: %s", path.c_str());
            return;
        }
        if (rawSamples.empty()) return;

        // AU loadTableFromURL -> installSource(source, file name, WAV rate)
        installSource(std::move(rawSamples), system::getFilename(path), (float)sampleRate);
        INFO("theKICK: Loaded Modulation OSC from %s (%d frames)", path.c_str(), numFrames);
    }

    // theKICK AU tk_table_from_source (HONKI WavetableLibrary.loadFrames), copied verbatim:
    //   - windows of frameSize samples when count is an integer multiple of it (>= 1 window),
    //     at most 31 windows (evenly spaced, first and last kept); otherwise the whole file is
    //     one window,
    //   - each window linearly resampled to TABLE_SIZE points (identity when equal),
    //   - global peak normalization over all windows (> 0.0001 only),
    //   - the table is the first window (theKICK has no POSITION).
    // Returns false when count < 2 (no table).
    static bool tableFromSource(const float* samples, int count, int frameSize, float* outTable) {
        if (!samples || !outTable || count < 2) return false;
        const int win = sanitizeWavePoints(frameSize);   // window length
        const int outSize = TABLE_SIZE;                  // fixed table length
        // HONKI: 32 frames including the prepended sine -> at most 31 file windows.
        const int maxFrames = 31;

        // --- which windows (start indices) ---
        std::vector<int> starts;
        if (count >= win && count % win == 0) {
            const int total = count / win;
            if (total <= maxFrames) {
                for (int f = 0; f < total; f++) starts.push_back(f * win);
            } else {
                // evenly spaced total -> maxFrames, first and last kept
                for (int f = 0; f < maxFrames; f++) {
                    int src = (int)std::llround((double)f * (double)(total - 1) / (double)(maxFrames - 1));
                    src = std::min(std::max(src, 0), total - 1);
                    starts.push_back(src * win);
                }
            }
        } else {
            starts.push_back(0);
        }
        // whole file as one window
        const int winLen = (starts.size() == 1 && starts[0] == 0 && count % win != 0) ? count : win;

        // --- each window linearly resampled to outSize points ---
        std::vector<float> out(starts.size() * (size_t)outSize, 0.f);
        for (size_t f = 0; f < starts.size(); f++) {
            const int s = starts[f];
            const int avail = std::min(winLen, count - s);
            if (avail <= 1) continue;
            float* dst = out.data() + f * (size_t)outSize;
            if (avail == outSize) {
                // identity: frame size 2048 copies the samples bit for bit
                for (int i = 0; i < outSize; i++) dst[i] = samples[s + i];
                continue;
            }
            const float last = (float)(avail - 1);
            for (int i = 0; i < outSize; i++) {
                const float pos = (float)i * last / (float)(outSize - 1);
                const int i0 = (int)pos;
                const int i1 = std::min(i0 + 1, avail - 1);
                const float frac = pos - (float)i0;
                dst[i] = samples[s + i0] * (1.f - frac) + samples[s + i1] * frac;
            }
        }

        // --- global peak normalization (all windows, not per window) ---
        float peak = 0.f;
        for (float v : out) peak = std::max(peak, std::fabs(v));
        if (peak > 0.0001f) {
            for (float& v : out) v /= peak;
        }

        // theKICK has no POSITION: the table is the first window (HONKI frame 1, after the sine).
        std::memcpy(outTable, out.data(), sizeof(float) * (size_t)outSize);
        return true;
    }

    // AU installSource: store the source and its rate, build the table with the stored frame
    // size, publish the source. Build failure (fewer than 2 samples) clears the Modulation OSC,
    // as in the AU. Invalid rate -> 48000 (AU kTKDefaultSourceRate). UI thread.
    void installSource(std::vector<float> source, const std::string& name, float rate) {
        float table[TABLE_SIZE];
        if (source.size() >= 2 && source.size() <= (size_t)INT32_MAX
            && tableFromSource(source.data(), (int)source.size(), wavePoints, table)) {
            rawSamples = std::move(source);
            sourceRate = (rate > 0.f && std::isfinite(rate)) ? rate : DEFAULT_SOURCE_RATE;
            sampleName = name;
            std::memcpy(sampleTable, table, sizeof(table));
            // AU tk_kick_publish_source: the samples are copied and peak-normalized.
            auto norm = std::make_shared<std::vector<float>>(rawSamples);
            theKICKEngine::normalizeSource(*norm);
            modSource = norm;
            hasSample = true;
            tableVersion++;
            publishSource();
        } else {
            clearSample();
        }
    }

    void clearSample() {
        hasSample = false;
        sampleName.clear();
        rawSamples.clear();
        sourceRate = DEFAULT_SOURCE_RATE;
        modSource.reset();
        for (int i = 0; i < TABLE_SIZE; i++) sampleTable[i] = 0.f;
        tableVersion++;
        publishSource();
    }

    // AU tk_kick_publish_source triple buffer, UI side: fill the back slot, swap it into the
    // middle with the NEW bit. The slot that comes back may still hold an older source; it is
    // released here (UI thread), never on the audio thread.
    void publishSource() {
        SourceSlot& b = sourceSlots[sourceBack];
        b.samples = modSource;
        b.rate = sourceRate;
        const int prev = sourceMiddle.exchange(sourceBack | SOURCE_NEW_BIT, std::memory_order_acq_rel);
        sourceBack = prev & 3;
        sourceSlots[sourceBack].samples.reset();
    }

    // AU tk_kick_render, audio side: take the newest published slot (if any) and point the
    // engine at it. Only raw pointers are read here.
    void pickUpSource() {
        if (!(sourceMiddle.load(std::memory_order_relaxed) & SOURCE_NEW_BIT)) return;
        const int prev = sourceMiddle.exchange(sourceFront, std::memory_order_acq_rel);
        sourceFront = prev & 3;
        const SourceSlot& f = sourceSlots[sourceFront];
        const std::vector<float>* s = f.samples.get();
        if (s && s->size() >= 2) {
            engine.src = s->data();
            engine.srcCount = (int)s->size();
            engine.srcRate = f.rate;
        } else {
            engine.src = nullptr;
            engine.srcCount = 0;
            engine.srcRate = DEFAULT_SOURCE_RATE;
        }
    }

    // ========================================================================
    // Patch storage: source samples (AU fullState kTKStateSourceKey)
    // ========================================================================

    // Called on patch save. Writes the source samples into the patch storage directory, or
    // removes the file when no Modulation OSC is loaded.
    void onSave(const SaveEvent& e) override {
        std::string dir;
        try {
            dir = createPatchStorageDirectory();
        } catch (Exception& ex) {
            WARN("theKICK: No patch storage: %s", ex.what());
            return;
        }
        std::string path = system::join(dir, SOURCE_FILE_NAME);
        if (!hasSample || rawSamples.empty()) {
            system::remove(path);
            return;
        }
        FILE* f = std::fopen(path.c_str(), "wb");
        if (!f) {
            WARN("theKICK: Could not write %s", path.c_str());
            return;
        }
        size_t n = std::fwrite(rawSamples.data(), sizeof(float), rawSamples.size(), f);
        std::fclose(f);
        if (n != rawSamples.size()) WARN("theKICK: Could not write %s", path.c_str());
    }

    // Called after the module is added (after dataFromJson on patch load). If the patch has the
    // source file, it replaces the fallback source (the table from JSON), played at the stored
    // rate (dataFromJson set sourceRate; old patches without the key -> 48000).
    void onAdd(const AddEvent& e) override {
        if (!hasSample) return;
        std::string path;
        try {
            path = system::join(getPatchStorageDirectory(), SOURCE_FILE_NAME);
        } catch (Exception& ex) {
            return;
        }
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) return;
        long size = -1;
        if (std::fseek(f, 0, SEEK_END) == 0) size = std::ftell(f);
        if (size < (long)(2 * sizeof(float)) || std::fseek(f, 0, SEEK_SET) != 0
            || (unsigned long)size / sizeof(float) > (unsigned long)INT32_MAX) {
            std::fclose(f);
            return;
        }
        std::vector<float> source((size_t)size / sizeof(float));
        size_t n = std::fread(source.data(), sizeof(float), source.size(), f);
        std::fclose(f);
        if (n != source.size()) return;
        for (float& v : source) if (!std::isfinite(v)) v = 0.f;
        installSource(std::move(source), sampleName, sourceRate);
    }

    // ========================================================================
    // Main process
    // ========================================================================

    void process(const ProcessArgs& args) override {
        // Newest modulation source from the UI thread (AU tk_kick_render start)
        pickUpSource();

        // Per-sample knob smoothing (AU tk_kick_render): current = target + coeff * (current - target)
        if (smoothRate != args.sampleRate) {
            smoothRate = args.sampleRate;
            smoothCoeff = std::exp(-1.f / (SMOOTH_MS * 0.001f * args.sampleRate));
        }
        for (int id : SMOOTH_IDS) {
            const float t = params[id].getValue();
            if (snapSmoothing || !std::isfinite(smoothed[id])) smoothed[id] = t;
            else smoothed[id] = t + smoothCoeff * (smoothed[id] - t);
        }
        snapSmoothing = false;

        // Read parameters (smoothed knob values; CV is added below, unsmoothed)
        float pitch = smoothed[PITCH_PARAM];
        float sweep = smoothed[SWEEP_PARAM];
        float pitchEnvDecayTravel = smoothed[BEND_PARAM];  // knob travel 0..1
        float decayMs = smoothed[DECAY_PARAM];
        float fold = smoothed[FOLD_PARAM];
        float sampleMix = smoothed[SAMPLE_PARAM];
        float fb = smoothed[FB_PARAM];
        float toneKnob = smoothed[TONE_PARAM];
        float ratioLog2 = smoothed[RATIO_PARAM];
        float modDecayTravel = smoothed[MOD_DECAY_PARAM];  // knob travel 0..1

        // RATIO CV: added in the log2 domain (1V/Oct), clamped to 0.25x..16x
        if (inputs[RATIO_CV_INPUT].isConnected()) {
            float cv = inputs[RATIO_CV_INPUT].getVoltage();
            ratioLog2 += cv;
            ratioCvMod = clamp(cv / (RATIO_LOG2_MAX - RATIO_LOG2_MIN), -1.f, 1.f);
        } else { ratioCvMod = 0.f; }
        if (!std::isfinite(ratioLog2)) ratioLog2 = 0.f;
        ratioLog2 = clamp(ratioLog2, RATIO_LOG2_MIN, RATIO_LOG2_MAX);
        // exp2 only while RATIO moves (AU)
        if (!(ratioLog2 == cachedRatioLog2)) {
            cachedRatioLog2 = ratioLog2;
            cachedRatio = std::exp2(ratioLog2);
        }
        float ratio = cachedRatio;

        // MOD DECAY CV: acts on knob travel, +1V = +0.1 travel (positive = longer), clamped to 0..1
        if (inputs[MOD_DECAY_CV_INPUT].isConnected()) {
            float cv = inputs[MOD_DECAY_CV_INPUT].getVoltage();
            modDecayTravel += cv * MOD_DECAY_CV_TRAVEL_PER_V;
            modDecayCvMod = clamp(cv * MOD_DECAY_CV_TRAVEL_PER_V, -1.f, 1.f);
        } else { modDecayCvMod = 0.f; }
        if (!std::isfinite(modDecayTravel)) modDecayTravel = 0.f;
        modDecayTravel = clamp(modDecayTravel, 0.f, 1.f);
        if (modDecayTravel != cachedModDecayTravel) {
            cachedModDecayTravel = modDecayTravel;
            cachedModDecayMs = modDecayTravelToMs(modDecayTravel);
        }
        float modDecayMs = cachedModDecayMs;

        // MODE: parameter (set from the context menu), mirrored in modeValue
        modeValue = clamp((int)std::round(params[MODE_PARAM].getValue()), 0, 3);

        // Apply CV modulation
        if (inputs[PITCH_CV_INPUT].isConnected()) {
            float cv = inputs[PITCH_CV_INPUT].getVoltage();
            pitch *= std::pow(2.f, cv);
            pitchCvMod = clamp(cv / 5.f, -1.f, 1.f);
        } else { pitchCvMod = 0.f; }

        if (inputs[SWEEP_CV_INPUT].isConnected()) {
            float cv = inputs[SWEEP_CV_INPUT].getVoltage();
            sweep += cv * PITCH_ENV_AMT_CV_PER_V;
            // Knob indicator: offset as a fraction of full travel (range -1..1 = 2 units),
            // same convention as Pyramid (cvMod = value offset / param range).
            sweepCvMod = clamp(cv * PITCH_ENV_AMT_CV_PER_V * 0.5f, -1.f, 1.f);
        } else { sweepCvMod = 0.f; }
        // Pitch Env Amt: attenuverter, knob + CV clamped to -1..1
        if (!std::isfinite(sweep)) sweep = 0.f;
        sweep = clamp(sweep, -1.f, 1.f);

        // PITCH ENV DECAY CV: acts on knob travel, +1V = +0.1 travel (positive = longer), clamped to 0..1
        if (inputs[BEND_CV_INPUT].isConnected()) {
            float cv = inputs[BEND_CV_INPUT].getVoltage();
            pitchEnvDecayTravel += cv * PITCH_ENV_DECAY_CV_TRAVEL_PER_V;
            bendCvMod = clamp(cv * PITCH_ENV_DECAY_CV_TRAVEL_PER_V, -1.f, 1.f);
        } else { bendCvMod = 0.f; }
        if (!std::isfinite(pitchEnvDecayTravel)) pitchEnvDecayTravel = 0.f;
        pitchEnvDecayTravel = clamp(pitchEnvDecayTravel, 0.f, 1.f);
        if (pitchEnvDecayTravel != cachedPitchEnvDecayTravel) {
            cachedPitchEnvDecayTravel = pitchEnvDecayTravel;
            cachedPitchEnvDecayMs = pitchEnvDecayTravelToMs(pitchEnvDecayTravel);
        }

        if (inputs[DECAY_CV_INPUT].isConnected()) {
            float cv = inputs[DECAY_CV_INPUT].getVoltage();
            decayMs += cv * 100.f;
            decayMs = clamp(decayMs, 10.f, 2000.f);
            decayCvMod = clamp(cv / 5.f, -1.f, 1.f);
        } else { decayCvMod = 0.f; }

        if (inputs[FOLD_CV_INPUT].isConnected()) {
            float cv = inputs[FOLD_CV_INPUT].getVoltage();
            fold += cv;
            fold = clamp(fold, 0.f, 10.f);
            foldCvMod = clamp(cv / 5.f, -1.f, 1.f);
        } else { foldCvMod = 0.f; }

        if (inputs[SAMPLE_CV_INPUT].isConnected()) {
            float cv = inputs[SAMPLE_CV_INPUT].getVoltage();
            sampleMix += cv;
            sampleMix = clamp(sampleMix, 0.f, 10.f);
            sampleCvMod = clamp(cv / 5.f, -1.f, 1.f);
        } else { sampleCvMod = 0.f; }

        if (inputs[FB_CV_INPUT].isConnected()) {
            float cv = inputs[FB_CV_INPUT].getVoltage();
            fb += cv * 0.1f;
            fb = clamp(fb, 0.f, 1.f);
            fbCvMod = clamp(cv / 5.f, -1.f, 1.f);
        } else { fbCvMod = 0.f; }

        if (inputs[TONE_CV_INPUT].isConnected()) {
            float cv = inputs[TONE_CV_INPUT].getVoltage();
            toneKnob += cv;
            toneKnob = clamp(toneKnob, 0.f, 10.f);
            toneCvMod = clamp(cv / 5.f, -1.f, 1.f);
        } else { toneCvMod = 0.f; }

        // Tone knob to frequency: 0=40Hz, 10=20kHz (logarithmic). Recomputed only on change (AU).
        if (!(toneKnob == cachedToneKnob)) {
            cachedToneKnob = toneKnob;
            cachedToneCutoff = 40.f * std::pow(500.f, toneKnob / 10.f);
        }
        float toneCutoff = cachedToneCutoff;

        // Update mode LED colors: active when sample loaded, off otherwise
        if (hasSample) {
            switch (modeValue) {
                case 0: // PM: vivid amber
                    lights[MODE_LIGHT_RED].setBrightness(0.890f);
                    lights[MODE_LIGHT_GREEN].setBrightness(0.731f);
                    lights[MODE_LIGHT_BLUE].setBrightness(0.039f);
                    break;
                case 1: // RM: vivid rose
                    lights[MODE_LIGHT_RED].setBrightness(0.890f);
                    lights[MODE_LIGHT_GREEN].setBrightness(0.080f);
                    lights[MODE_LIGHT_BLUE].setBrightness(0.102f);
                    break;
                case 2: // EXP FM: vivid green
                    lights[MODE_LIGHT_RED].setBrightness(0.080f);
                    lights[MODE_LIGHT_GREEN].setBrightness(0.820f);
                    lights[MODE_LIGHT_BLUE].setBrightness(0.127f);
                    break;
                case 3: // SYNC: vivid blue
                    lights[MODE_LIGHT_RED].setBrightness(0.102f);
                    lights[MODE_LIGHT_GREEN].setBrightness(0.127f);
                    lights[MODE_LIGHT_BLUE].setBrightness(0.890f);
                    break;
            }
        } else {
            lights[MODE_LIGHT_RED].setBrightness(0.f);
            lights[MODE_LIGHT_GREEN].setBrightness(0.f);
            lights[MODE_LIGHT_BLUE].setBrightness(0.f);
        }

        // Trigger detection
        if (triggerDetect.process(inputs[TRIGGER_INPUT].getVoltage(), 0.1f, 2.f)) {
            const bool accentConnected = inputs[ACCENT_INPUT].isConnected();
            engine.trigger(accentConnected, accentConnected ? inputs[ACCENT_INPUT].getVoltage() : 0.f);
            playheadRate.store(args.sampleRate, std::memory_order_relaxed);
            playheadElapsed = 0;
            playheadSamples.store(0, std::memory_order_release);
        } else if (playheadElapsed >= 0) {
            playheadElapsed++;
            playheadSamples.store(playheadElapsed, std::memory_order_relaxed);
        }

        // Build process state
        ProcessState state;
        state.pitch = pitch;
        state.sweep = sweep;
        state.pitchTauSec = cachedPitchEnvDecayMs * 0.001f;
        state.decayMs = decayMs;
        state.fold = fold;
        state.sampleFm = sampleMix;
        state.fb = fb;
        state.toneCutoff = toneCutoff;
        state.ratio = ratio;
        state.modDecayMs = modDecayMs;
        state.mode = modeValue;

        // Process with oversampling (engine), accent volume and ±10V clip
        // (engine.src / srcCount / srcRate set by pickUpSource above)
        engine.oversampleRate = oversampleRate;
        const float out = engine.process(state, args.sampleTime);
        outputs[OUT_OUTPUT].setVoltage(out);

        // Envelope outputs (engine state of this sample, shape x 10 V; mono like OUT)
        outputs[PITCH_ENV_OUTPUT].setVoltage(10.f * engine.envPitchOut);
        outputs[MOD_ENV_OUTPUT].setVoltage(10.f * engine.envModOut);
        outputs[AMP_ENV_OUTPUT].setVoltage(10.f * engine.envAmpOut);
        outputs[DUCK_OUTPUT].setVoltage(10.f - 10.f * engine.envAmpOut);

        // Scope recording of the actual OUT voltage (see scopeBuf)
        if (scopeHostRate != args.sampleRate) {
            scopeHostRate = args.sampleRate;
            scopeDecim = std::max(1, (int)std::ceil(args.sampleRate / SCOPE_TARGET_RATE));
            scopeDecimCount = 0;
            scopeRate.store(args.sampleRate / (float)scopeDecim, std::memory_order_relaxed);
        }
        if (++scopeDecimCount >= scopeDecim) {
            scopeDecimCount = 0;
            scopeBuf[(size_t)(scopeWriteLocal & SCOPE_MASK)].store(out, std::memory_order_relaxed);
            scopeWriteLocal++;
            scopeWritten.store(scopeWriteLocal, std::memory_order_release);
        }
    }

    // ========================================================================
    // Preview request (UI thread)
    // ========================================================================

    // Knob values only (no CV), same conversions as process() takes when no CV is connected.
    ProcessState previewState() {
        ProcessState s;
        s.pitch = params[PITCH_PARAM].getValue();
        float sweep = params[SWEEP_PARAM].getValue();
        if (!std::isfinite(sweep)) sweep = 0.f;
        s.sweep = clamp(sweep, -1.f, 1.f);
        float pitchEnvDecayTravel = params[BEND_PARAM].getValue();
        if (!std::isfinite(pitchEnvDecayTravel)) pitchEnvDecayTravel = 0.f;
        s.pitchTauSec = pitchEnvDecayTravelToMs(clamp(pitchEnvDecayTravel, 0.f, 1.f)) * 0.001f;
        s.decayMs = params[DECAY_PARAM].getValue();
        s.fold = params[FOLD_PARAM].getValue();
        s.sampleFm = params[SAMPLE_PARAM].getValue();
        s.fb = params[FB_PARAM].getValue();
        s.toneCutoff = 40.f * std::pow(500.f, params[TONE_PARAM].getValue() / 10.f);
        float ratioLog2 = params[RATIO_PARAM].getValue();
        if (!std::isfinite(ratioLog2)) ratioLog2 = 0.f;
        s.ratio = std::exp2(clamp(ratioLog2, RATIO_LOG2_MIN, RATIO_LOG2_MAX));
        float modDecayTravel = params[MOD_DECAY_PARAM].getValue();
        if (!std::isfinite(modDecayTravel)) modDecayTravel = 0.f;
        s.modDecayMs = modDecayTravelToMs(clamp(modDecayTravel, 0.f, 1.f));
        s.mode = clamp((int)std::round(params[MODE_PARAM].getValue()), 0, 3);
        return s;
    }

    // ========================================================================
    // JSON serialization
    // ========================================================================

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "panelTheme", json_integer(panelTheme));
        json_object_set_new(rootJ, "panelContrast", json_real(panelContrast));
        json_object_set_new(rootJ, "modeValue", json_integer(modeValue));
        json_object_set_new(rootJ, "oversampleRate", json_integer(oversampleRate));
        json_object_set_new(rootJ, "wavePoints", json_integer(wavePoints));
        json_object_set_new(rootJ, "pitchEnvDecayVersion", json_integer(PITCH_ENV_DECAY_VERSION));

        // Modulation OSC: name + the 2048-point table. The source samples go to patch storage
        // (onSave); the table is the fallback where patch storage is not carried along
        // (presets, copy / paste, duplicate).
        if (hasSample) {
            json_object_set_new(rootJ, "hasSample", json_true());
            json_object_set_new(rootJ, "modOscName", json_string(sampleName.c_str()));
            json_object_set_new(rootJ, "modOscSourceRate", json_real(sourceRate));
            json_t* tableJ = json_array();
            for (int i = 0; i < TABLE_SIZE; i++) {
                json_array_append_new(tableJ, json_real(sampleTable[i]));
            }
            json_object_set_new(rootJ, "sampleTable", tableJ);
        }

        return rootJ;
    }

    // Legacy patches/presets stored BEND (0.5 - 4) in the BEND_PARAM slot. Rack clamps param
    // values to the new range while loading, so the raw BEND value is read from the JSON here
    // (before Module::fromJson) and converted afterwards: ms = 15 / bend, stored as knob travel.
    // Patches before version 3 stored Pitch Env Amt as Hz (0 - 500) in the SWEEP_PARAM slot;
    // the raw Hz value and that patch's PITCH value are read here too (Rack would clamp the Hz
    // value into 0..1) and converted afterwards to the attenuator: log2((p + a) / p) / 10.
    void fromJson(json_t* rootJ) override {
        bool legacyMod = false;     // < v4: no MOD DECAY, modulation followed the pitch envelope
        bool legacy = false;        // v1: BEND -> Pitch Env Decay conversion needed
        float legacyBend = 0.88f;
        bool legacyAmt = false;     // v1/v2: Hz -> attenuator conversion needed
        bool legacyCurve = false;   // < v6: pitch env decay curve max 5000 ms, mod decay in ms
        bool haveSweepHz = false;
        double legacySweepHz = 260.0;
        double legacyPitchHz = 47.0;
        bool foundBend = false;
        bool foundModDecay = false;
        double legacyModDecayMs = MOD_DECAY_DEFAULT_MS;
        bool legacyAm = false;      // < v7: mode 2 was AM -> RM
        bool v6ModCurve = false;    // v6: MOD DECAY travel on the PITCH ENV DECAY curve
        json_t* dataJ = json_object_get(rootJ, "data");
        if (dataJ) {
            json_t* verJ = json_object_get(dataJ, "pitchEnvDecayVersion");
            int version = verJ ? (int)json_integer_value(verJ) : 1;
            legacy = (verJ == nullptr);
            legacyAmt = (version < 3);
            legacyMod = (version < 4);
            legacyCurve = (version < 6);
            legacyAm = (version < 7);
            v6ModCurve = (version == 6);
        }
        if (legacy || legacyAmt || legacyCurve) {
            json_t* paramsJ = json_object_get(rootJ, "params");
            if (paramsJ && json_is_array(paramsJ)) {
                size_t i;
                json_t* paramJ;
                json_array_foreach(paramsJ, i, paramJ) {
                    json_t* idJ = json_object_get(paramJ, "id");
                    json_t* valueJ = json_object_get(paramJ, "value");
                    size_t paramId = idJ ? (size_t)json_integer_value(idJ) : i;
                    if (!valueJ) continue;
                    if (paramId == (size_t)BEND_PARAM) {
                        legacyBend = (float)json_number_value(valueJ);
                        foundBend = true;
                    } else if (paramId == (size_t)SWEEP_PARAM) {
                        legacySweepHz = json_number_value(valueJ);
                        haveSweepHz = true;
                    } else if (paramId == (size_t)PITCH_PARAM) {
                        legacyPitchHz = json_number_value(valueJ);
                    } else if (paramId == (size_t)MOD_DECAY_PARAM) {
                        // v4/v5: ms 5..2000; Rack would clamp it into the new 0..1 travel range
                        legacyModDecayMs = json_number_value(valueJ);
                        foundModDecay = true;
                    }
                }
            }
            legacy = legacy && foundBend;
            legacyAmt = legacyAmt && haveSweepHz;
        }

        Module::fromJson(rootJ);
        snapSmoothing = true;

        // v7: AM removed; old AM patches play as RM (user ruling 2026-12-09).
        if (legacyAm && modeValue == 2) {
            modeValue = 1;
            params[MODE_PARAM].setValue(1.f);
        }

        // PITCH ENV DECAY of the old patch in ms (old curve), -1 = not in the patch.
        double oldPitchEnvMs = -1.0;
        if (legacy) {
            // v1: BEND -> ms = 15 / bend
            if (!std::isfinite(legacyBend)) legacyBend = 0.88f;
            float b = clamp(legacyBend, 0.5f, 4.f);
            oldPitchEnvMs = 15.0 / (double)b;
        } else if (legacyCurve && foundBend) {
            // v2..v5: travel on the pre-v6 curve (max 5000 ms)
            oldPitchEnvMs = pitchEnvDecayV5TravelToMs((double)legacyBend);
        }
        if (oldPitchEnvMs >= 0.0) {
            // Same ms on the v6 curve; values above 500 ms are clamped to 500 ms.
            params[BEND_PARAM].setValue(pitchEnvDecayMsToTravel(oldPitchEnvMs));
        }
        if (legacyAmt) {
            params[SWEEP_PARAM].setValue(pitchEnvAmtFromLegacyHz(legacySweepHz, legacyPitchHz));
        }
        if (legacyMod) {
            // Old modulation envelope = pitch envelope shape exp(-t / tau), tau = PITCH ENV DECAY.
            // Same envelope with the independent MOD DECAY: v4/v5 set it to that time clamped to
            // 5..2000 ms; stored as travel on the v7 MOD DECAY curve (5..500 ms, outside clamped).
            // RATIO stays at its default 1x (old modulator ran at the carrier frequency).
            double ms = (oldPitchEnvMs >= 0.0) ? oldPitchEnvMs
                                               : (double)pitchEnvDecayTravelToMs(params[BEND_PARAM].getValue());
            if (!std::isfinite(ms)) ms = MOD_DECAY_DEFAULT_MS;
            ms = std::min(std::max(ms, MOD_DECAY_V5_MIN_MS), MOD_DECAY_V5_MAX_MS);
            params[MOD_DECAY_PARAM].setValue(modDecayMsToTravel(ms));
            params[RATIO_PARAM].setValue(0.f);
        } else if (legacyCurve && foundModDecay) {
            // v4/v5: MOD DECAY ms (5..2000) -> v7 travel (> 500 ms clamped)
            double ms = legacyModDecayMs;
            if (!std::isfinite(ms)) ms = MOD_DECAY_DEFAULT_MS;
            ms = std::min(std::max(ms, MOD_DECAY_V5_MIN_MS), MOD_DECAY_V5_MAX_MS);
            params[MOD_DECAY_PARAM].setValue(modDecayMsToTravel(ms));
        } else if (v6ModCurve) {
            // v6: travel on the PITCH ENV DECAY curve (3.75..500 ms) -> same ms on the v7 MOD DECAY
            // curve (5..500 ms; 3.75..5 ms clamped to 5 ms).
            double ms = pitchEnvDecayTravelToMs(params[MOD_DECAY_PARAM].getValue());
            params[MOD_DECAY_PARAM].setValue(modDecayMsToTravel(ms));
        }
    }

    void dataFromJson(json_t* rootJ) override {
        json_t* themeJ = json_object_get(rootJ, "panelTheme");
        if (themeJ) panelTheme = json_integer_value(themeJ);

        json_t* contrastJ = json_object_get(rootJ, "panelContrast");
        if (contrastJ) panelContrast = json_real_value(contrastJ);

        json_t* modeJ = json_object_get(rootJ, "modeValue");
        if (modeJ) {
            modeValue = clamp((int)json_integer_value(modeJ), 0, 3);
            params[MODE_PARAM].setValue((float)modeValue);
        }

        json_t* osJ = json_object_get(rootJ, "oversampleRate");
        if (osJ) {
            oversampleRate = json_integer_value(osJ);
            if (oversampleRate != 1 && oversampleRate != 2)
                oversampleRate = 2;
        }

        // Points: missing or invalid (incl. the old 0 = whole file) = 2048 (AU setFullState).
        json_t* wpJ = json_object_get(rootJ, "wavePoints");
        wavePoints = sanitizeWavePoints(wpJ ? (int)json_integer_value(wpJ) : WAVE_POINTS_DEFAULT);

        json_t* verJ = json_object_get(rootJ, "pitchEnvDecayVersion");
        const int version = verJ ? (int)json_integer_value(verJ) : 1;

        // Modulation OSC. The table in JSON serves as the source (AU setFullState: old states
        // only have the table, which then serves as the source). onAdd then replaces it with the
        // original samples from patch storage when present.
        // Source rate: missing (before version 7) or invalid -> 48000 (AU kTKDefaultSourceRate).
        json_t* rateJ = json_object_get(rootJ, "modOscSourceRate");
        float rate = rateJ ? (float)json_number_value(rateJ) : DEFAULT_SOURCE_RATE;
        if (!(rate > 0.f) || !std::isfinite(rate)) rate = DEFAULT_SOURCE_RATE;
        std::vector<float> source;
        std::string name;
        json_t* hasSampleJ = json_object_get(rootJ, "hasSample");
        if (hasSampleJ && json_is_true(hasSampleJ)) {
            json_t* tableJ = json_object_get(rootJ, "sampleTable");
            if (tableJ && json_is_array(tableJ)) {
                size_t len = json_array_size(tableJ);
                source.resize(len);
                for (size_t i = 0; i < len; i++) {
                    float v = (float)json_number_value(json_array_get(tableJ, i));
                    source[i] = std::isfinite(v) ? v : 0.f;
                }
            }
            json_t* nameJ = json_object_get(rootJ, "modOscName");
            json_t* pathJ = json_object_get(rootJ, "samplePath");   // before version 5
            if (nameJ && json_is_string(nameJ)) name = json_string_value(nameJ);
            else if (pathJ && json_is_string(pathJ)) name = system::getFilename(json_string_value(pathJ));
        }
        if (name.empty()) name = "Modulation OSC";
        if (version >= 5 && source.size() == (size_t)TABLE_SIZE) {
            // Version 5+ table = already built with the saved frame size: kept as is (saved again
            // unchanged). It is also the fallback source (played at the stored rate) until onAdd
            // finds the original samples; presets / pasted modules (no patch storage) keep it.
            std::memcpy(sampleTable, source.data(), sizeof(sampleTable));
            rawSamples = std::move(source);
            sourceRate = rate;
            sampleName = name;
            auto norm = std::make_shared<std::vector<float>>(rawSamples);
            theKICKEngine::normalizeSource(*norm);
            modSource = norm;
            hasSample = true;
            tableVersion++;
            publishSource();
        } else {
            // Before version 5 (1024-point table) or malformed: AU old-state rule, the table is
            // the source, rebuilt with the default 2048 (AU: old states have no frame size key).
            // The old "wavePoints" is not applied again: the old table is already the window it
            // selected, and 1024 is not a multiple of 2048, so the whole old table becomes the
            // cycle (same waveform, resampled 1024 -> 2048).
            if (version < 5) wavePoints = WAVE_POINTS_DEFAULT;
            installSource(std::move(source), name, rate);
        }

        setupOversamplingFilters();
    }
};

// ============================================================================
// Dimmable FM knob — grayed out and non-interactive when no sample loaded
// ============================================================================

struct theKICKFMKnob : madzine::widgets::LargeWhiteKnob {
    theKICK* kickModule = nullptr;

    void draw(const DrawArgs& args) override {
        if (kickModule && !kickModule->hasSample) {
            nvgSave(args.vg);
            nvgGlobalAlpha(args.vg, 0.25f);
            LargeWhiteKnob::draw(args);
            nvgRestore(args.vg);
        } else {
            LargeWhiteKnob::draw(args);
        }
    }

    void onButton(const event::Button& e) override {
        if (kickModule && !kickModule->hasSample) {
            e.consume(this);
            return;
        }
        LargeWhiteKnob::onButton(e);
    }

    void onDragStart(const event::DragStart& e) override {
        if (kickModule && !kickModule->hasSample) {
            e.consume(this);
            return;
        }
        LargeWhiteKnob::onDragStart(e);
    }
};

// ============================================================================
// Dimmable port — grayed out when no sample loaded (still allows connection)
// ============================================================================

struct theKICKDimmablePort : PJ301MPort {
    theKICK* kickModule = nullptr;

    void draw(const DrawArgs& args) override {
        if (kickModule && !kickModule->hasSample) {
            nvgSave(args.vg);
            nvgGlobalAlpha(args.vg, 0.25f);
            PJ301MPort::draw(args);
            nvgRestore(args.vg);
        } else {
            PJ301MPort::draw(args);
        }
    }
};

// ============================================================================
// Widget
// ============================================================================

// Small pink dot above FREQ AMT marking the knob's zero (12 o'clock) position.
struct theKICKZeroDot : TransparentWidget {
    theKICKZeroDot(Vec center, float r) {
        box.pos = Vec(center.x - r, center.y - r);
        box.size = Vec(2.f * r, 2.f * r);
    }
    void draw(const DrawArgs& args) override {
        nvgBeginPath(args.vg);
        nvgCircle(args.vg, box.size.x / 2.f, box.size.y / 2.f, box.size.x / 2.f);
        nvgFillColor(args.vg, nvgRGB(255, 133, 133));
        nvgFill(args.vg);
    }
};

// ============================================================================
// Waveform display (theKICK AU TKWaveformView, same drawing rules)
// ============================================================================
// At rest: the whole hit from the knob values (offline preview, filled min / max shape +
// outline, orange), 100 % height, normalized to the whole-hit peak (AU TKWaveformPreview).
// While a hit plays (from the trigger until the preview length has elapsed, real time =
// samples / rate): oscilloscope of the signal actually sent to OUT (module scope ring, CV and
// ACCENT included; user ruling 2026-12-09). After the hit: the whole waveform again.
// ZOOM: thin filled bar in the time label band (AU zoomBarRect), time labels drawn on it, no
// ZOOM text; left = whole hit, right = 20 ms, logarithmic, left edge fixed at 0 ms; drag sets
// it, double click = whole hit. Display setting only (not a parameter, not saved).
// Time grid and labels follow the visible length. No playhead line (user rejected it).
// Position / size = box (constructor); inner layout = the members below.
// Usage: addChild(new theKICKWaveformDisplay(Vec(x, y), Vec(w, h), module));
// The preview worker thread starts with the first request (first step() with a module) and
// is stopped and joined when the widget is destroyed.

struct theKICKWaveformDisplay : Widget {
    theKICK* module = nullptr;
    theKICKPreview preview;

    // Inner layout (px). AU: canvasPad 8, labelBand 26, minLabelSpacing 80 at its larger size;
    // scaled down for the panel display, the label font is 8 pt.
    float pad = 4.f;
    // Label band = ZOOM bar band (own choice: 12 px = 8 pt label + 1 px inset above / below + 2 px).
    float labelBand = 12.f;
    float labelFontSize = 8.f;
    float minLabelSpacing = 40.f;
    float labelEdgeSkip = 15.f;    // AU: labels closer than 30 px to the right edge are skipped
    // AU zoomBarInset 2 at labelBand 26; own choice 1 px here so the 8 pt labels fit on the bar.
    float zoomBarInset = 1.f;
    float zoomBarRadius = 2.f;     // own choice (AU MZMetrics.sliderRadius)
    // AU MZSlider tap rules: 1 pt slop before a press becomes a drag.
    float zoomTapSlop = 1.f;
    // AU fillOpacity 0.35 (rest and long scope window fill).
    float fillOpacity = 0.35f;
    // AU scopeMaxMs: only the search range for the rising-edge trigger (60 ms).
    static constexpr double SCOPE_SEARCH_MS = 60.0;

    // Colours (existing theme colours; final palette to be decided).
    NVGcolor bgColor = nvgRGB(20, 20, 20);             // NIGOQ / Observer scope background
    NVGcolor borderColor = nvgRGB(100, 100, 100);      // NIGOQ / Observer scope border
    NVGcolor gridColor = nvgRGBA(255, 255, 255, 20);
    NVGcolor centerColor = nvgRGBA(255, 255, 255, 40);
    NVGcolor labelColor = nvgRGB(160, 160, 160);       // background decoration grey
    NVGcolor previewColor = nvgRGB(255, 200, 0);       // brand orange
    NVGcolor zoomBarColor = nvgRGB(40, 40, 40);        // AU pal.rack (own choice of grey)
    NVGcolor zoomFillColor = nvgRGBA(255, 200, 0, 90); // AU pal.accentDim (orange, dimmed)

    // Top menu band (2026-12-09): MODE dropdown (left) and Modulation OSC dropdown (right),
    // mirrored from the ZOOM bar band (same 12 px band, 1 px inset, 8 pt text, same colours).
    // Left click opens a ui::Menu (createMenu, same pattern as Launchpad cell menu); the items
    // call the same code as the context menu entries. Texts: AU ContentView (MODE dropdown full
    // names TKParams.modeFull, no-table text TKLayout.noTableText); long file names truncate in
    // the middle (AU .truncationMode(.middle)).
    float topBand = 12.f;
    float menuGap = 4.f;           // gap between the two dropdowns
    float menuTextPad = 3.f;       // text inset from the dropdown left edge
    float caretW = 5.f;            // drawn triangle (no Unicode symbol)
    float caretH = 3.f;
    float caretPad = 3.f;          // caret inset from the dropdown right edge
    NVGcolor menuTextColor = nvgRGB(220, 220, 220);
    const char* MODE_NAMES[4] = {
        "PHASE MODULATION", "RING MODULATION", "EXPONENTIAL FM", "HARD SYNC"};
    const char* NO_TABLE_TEXT = "NO MODULATION OSC, MOD HAS NO EFFECT";
    float modeMenuW = 0.f;         // measured at draw time (widest mode name, no jump on change)

    // ZOOM state (display only, not saved).
    double zoomTravel = 0.0;
    bool zoomPressed = false;     // left press started on the bar
    bool zoomDragging = false;    // moved past the slop
    float zoomDragX = 0.f;        // local x of the pointer while dragging
    float zoomMoved = 0.f;
    bool lastPressOnZoom = false; // latest left press was on the ZOOM bar (double click target)

    // Rest window cache (AU TKPreviewModel.peaks / visibleMs), recomputed on a new render or a
    // ZOOM change (UI thread).
    std::vector<float> winPeaks = std::vector<float>((size_t)theKICKPreview::COLUMNS * 2, 0.f);
    double winVisMs = 0.0;
    int winGen = -1;
    double winTravel = -1.0;

    // Last request key (knob values, oversampling, table version, accent connection).
    static constexpr int KEY_PARAMS = 11;
    float lastValues[KEY_PARAMS] = {};
    int lastOversample = 0;
    int lastTableVersion = -1;
    bool lastHasTable = false;
    bool lastAccent = false;
    bool haveKey = false;

    theKICKWaveformDisplay(Vec pos, Vec size, theKICK* m) {
        box.pos = pos;
        box.size = size;
        module = m;
    }

    void step() override {
        if (module) maybeRequest();
        Widget::step();
    }

    // Re-render when any knob, the oversampling setting, the table or the ACCENT connection
    // changed (AU: values / table / oversample didSet -> request; equal request = no work).
    void maybeRequest() {
        static const int ids[KEY_PARAMS] = {
            theKICK::PITCH_PARAM, theKICK::SWEEP_PARAM, theKICK::BEND_PARAM, theKICK::DECAY_PARAM,
            theKICK::FOLD_PARAM, theKICK::SAMPLE_PARAM, theKICK::FB_PARAM, theKICK::TONE_PARAM,
            theKICK::MODE_PARAM, theKICK::RATIO_PARAM, theKICK::MOD_DECAY_PARAM};
        float values[KEY_PARAMS];
        for (int i = 0; i < KEY_PARAMS; i++) values[i] = module->params[ids[i]].getValue();
        const int os = module->oversampleRate;
        const int tv = module->tableVersion.load(std::memory_order_relaxed);
        const bool hasTable = module->hasSample;
        const bool accent = module->inputs[theKICK::ACCENT_INPUT].isConnected();

        bool same = haveKey && os == lastOversample && tv == lastTableVersion
                    && hasTable == lastHasTable && accent == lastAccent;
        for (int i = 0; same && i < KEY_PARAMS; i++) same = (values[i] == lastValues[i]);
        if (same) return;

        for (int i = 0; i < KEY_PARAMS; i++) lastValues[i] = values[i];
        lastOversample = os;
        lastTableVersion = tv;
        lastHasTable = hasTable;
        lastAccent = accent;
        haveKey = true;

        theKICKPreview::Request r;
        r.state = module->previewState();
        r.oversampleRate = os;
        r.accentConnected = accent;
        // Same modulation source as the audio engine (shared, read-only), at its own rate.
        if (hasTable) {
            r.source = module->modSource;
            r.sourceRate = module->sourceRate;
        }
        preview.request(std::move(r));
    }

    // AU TKWaveformView.gridStep: 1-2-5 step (ms) so labels are at least minLabelSpacing apart.
    static double gridStep(double lengthMs, float width, float minSpacing) {
        const double maxLines = std::max(1.0, (double)(width / minSpacing));
        const double raw = lengthMs / maxLines;
        const double mag = std::pow(10.0, std::floor(std::log10(raw)));
        const double ms[4] = {1.0, 2.0, 5.0, 10.0};
        for (double m : ms) if (m * mag >= raw) return m * mag;
        return 10.0 * mag;
    }

    // AU TKWaveformView.timeLabel
    static std::string timeLabel(double t, double step) {
        if (t == 0.0) return "0";
        if (step >= 1000.0) return string::f("%.0f s", t / 1000.0);
        if (step >= 100.0 && t >= 1000.0) return string::f("%.1f s", t / 1000.0);
        if (step < 1.0) return string::f("%.1f ms", t);
        return string::f("%.0f ms", t);
    }

    // AU TKWaveformView.zoomBarRect: inside the label band, full plot width.
    math::Rect zoomBarRect() const {
        return math::Rect(Vec(pad, box.size.y - labelBand + zoomBarInset),
                          Vec(std::max(1.f, box.size.x - 2.f * pad), labelBand - 2.f * zoomBarInset));
    }

    // Top band dropdown rects (mirror of zoomBarRect at the top edge).
    math::Rect modeMenuRect() const {
        const float w = (modeMenuW > 0.f) ? modeMenuW : 90.f;
        return math::Rect(Vec(pad, zoomBarInset), Vec(w, topBand - 2.f * zoomBarInset));
    }
    math::Rect wavMenuRect() const {
        const math::Rect m = modeMenuRect();
        const float x = m.pos.x + m.size.x + menuGap;
        return math::Rect(Vec(x, zoomBarInset),
                          Vec(std::max(1.f, box.size.x - pad - x), topBand - 2.f * zoomBarInset));
    }

    // Middle truncation with "..." so the text fits maxW (font already set on vg).
    static std::string fitMiddle(NVGcontext* vg, const std::string& s, float maxW) {
        if (nvgTextBounds(vg, 0, 0, s.c_str(), NULL, NULL) <= maxW) return s;
        const int n = (int)s.size();
        for (int keep = n - 1; keep > 0; keep--) {
            const int head = (keep + 1) / 2, tail = keep / 2;
            std::string t = s.substr(0, head) + "..." + s.substr(n - tail);
            if (nvgTextBounds(vg, 0, 0, t.c_str(), NULL, NULL) <= maxW) return t;
        }
        return "...";
    }

    // One dropdown: filled rounded rect (ZOOM bar style), text left, drawn caret right.
    void drawDropdown(NVGcontext* vg, const math::Rect& r, const std::string& text, NVGcolor tc) {
        nvgBeginPath(vg);
        nvgRoundedRect(vg, r.pos.x, r.pos.y, r.size.x, r.size.y, zoomBarRadius);
        nvgFillColor(vg, zoomBarColor);
        nvgFill(vg);
        nvgBeginPath(vg);
        nvgRoundedRect(vg, r.pos.x + 0.5f, r.pos.y + 0.5f, r.size.x - 1.f, r.size.y - 1.f, zoomBarRadius);
        nvgStrokeColor(vg, borderColor);
        nvgStrokeWidth(vg, 1.f);
        nvgStroke(vg);
        const float cx = r.pos.x + r.size.x - caretPad - caretW;
        const float cy = r.pos.y + r.size.y / 2.f;
        nvgBeginPath(vg);
        nvgMoveTo(vg, cx, cy - caretH / 2.f);
        nvgLineTo(vg, cx + caretW, cy - caretH / 2.f);
        nvgLineTo(vg, cx + caretW / 2.f, cy + caretH / 2.f);
        nvgClosePath(vg);
        nvgFillColor(vg, labelColor);
        nvgFill(vg);
        const float maxW = r.size.x - menuTextPad - caretPad - caretW - 2.f;
        nvgFillColor(vg, tc);
        nvgTextAlign(vg, NVG_ALIGN_LEFT | NVG_ALIGN_MIDDLE);
        nvgText(vg, r.pos.x + menuTextPad, cy, fitMiddle(vg, text, maxW).c_str(), NULL);
    }

    void drawMenuBand(const DrawArgs& args) {
        nvgFontSize(args.vg, labelFontSize);
        nvgFontFaceId(args.vg, APP->window->uiFont->handle);
        if (modeMenuW <= 0.f) {
            float w = 0.f;
            for (const char* n : MODE_NAMES) w = std::max(w, nvgTextBounds(args.vg, 0, 0, n, NULL, NULL));
            modeMenuW = std::ceil(w + menuTextPad + 2.f + caretW + caretPad);
        }
        const int mode = module ? clamp((int)std::round(module->params[theKICK::MODE_PARAM].getValue()), 0, 3) : 0;
        drawDropdown(args.vg, modeMenuRect(), MODE_NAMES[mode], menuTextColor);
        if (module && module->hasSample) {
            const std::string name = module->sampleName.empty() ? "Modulation OSC" : module->sampleName;
            drawDropdown(args.vg, wavMenuRect(), name, menuTextColor);
        } else {
            // AU no-table sentence; when it does not fit, its first clause (AU wording).
            const math::Rect r = wavMenuRect();
            const float maxW = r.size.x - menuTextPad - caretPad - caretW - 2.f;
            const bool fits = nvgTextBounds(args.vg, 0, 0, NO_TABLE_TEXT, NULL, NULL) <= maxW;
            drawDropdown(args.vg, r, fits ? NO_TABLE_TEXT : "NO MODULATION OSC", labelColor);
        }
    }

    // MODE menu: the context menu Mode entries (same action), AU full names, current checked.
    void openModeMenu() {
        theKICK* m = module;
        ui::Menu* menu = createMenu();
        menu->addChild(createMenuLabel("MODE"));
        for (int i = 0; i < 4; i++) {
            const bool cur = clamp((int)std::round(m->params[theKICK::MODE_PARAM].getValue()), 0, 3) == i;
            menu->addChild(createMenuItem(MODE_NAMES[i], CHECKMARK(cur), [=]() {
                m->modeValue = i;
                m->params[theKICK::MODE_PARAM].setValue((float)i);
            }));
        }
    }

    // Modulation OSC menu: the context menu Load / Clear entries (same actions).
    void openWavMenu() {
        theKICK* m = module;
        ui::Menu* menu = createMenu();
        menu->addChild(createMenuLabel("MODULATION OSC"));
        menu->addChild(createMenuItem("Load Modulation OSC", "", [=]() {
            m->loadSampleFromFile();
        }));
        ui::MenuItem* clearItem = createMenuItem("Clear Modulation OSC", "", [=]() {
            m->clearSample();
        });
        clearItem->disabled = !m->hasSample;
        menu->addChild(clearItem);
    }

    void setZoomFromX(float x) {
        const math::Rect r = zoomBarRect();
        zoomTravel = std::min(1.0, std::max(0.0, (double)((x - r.pos.x) / r.size.x)));
    }

    // ZOOM bar mouse handling (AU zoomHitArea): press on the bar, drag sets travel = x position
    // once the pointer moved more than the slop; double click = whole hit.
    void onButton(const event::Button& e) override {
        // Double click acts only on the ZOOM bar (AU zoomHitArea double tap); remember where
        // the latest left press was (event::DoubleClick carries no position).
        if (e.button == GLFW_MOUSE_BUTTON_LEFT && e.action == GLFW_PRESS)
            lastPressOnZoom = zoomBarRect().contains(e.pos);
        if (module && e.button == GLFW_MOUSE_BUTTON_LEFT && e.action == GLFW_PRESS) {
            if (modeMenuRect().contains(e.pos)) {
                openModeMenu();
                e.consume(this);
                return;
            }
            if (wavMenuRect().contains(e.pos)) {
                openWavMenu();
                e.consume(this);
                return;
            }
        }
        if (e.button == GLFW_MOUSE_BUTTON_LEFT && e.action == GLFW_PRESS && zoomBarRect().contains(e.pos)) {
            zoomPressed = true;
            zoomDragging = false;
            zoomDragX = e.pos.x;
            zoomMoved = 0.f;
            e.consume(this);
            return;
        }
        Widget::onButton(e);
    }

    void onDragMove(const event::DragMove& e) override {
        if (!zoomPressed || e.button != GLFW_MOUSE_BUTTON_LEFT) return;
        // mouseDelta is in window pixels; divide by the widget's absolute zoom for local px.
        const float z = getAbsoluteZoom();
        const Vec d = (z > 0.f) ? e.mouseDelta.div(z) : e.mouseDelta;
        zoomDragX += d.x;
        zoomMoved += std::max(std::fabs(d.x), std::fabs(d.y));
        if (!zoomDragging) {
            if (zoomMoved <= zoomTapSlop) return;
            zoomDragging = true;
        }
        setZoomFromX(zoomDragX);
    }

    void onDragEnd(const event::DragEnd& e) override {
        if (e.button == GLFW_MOUSE_BUTTON_LEFT) {
            zoomPressed = false;
            zoomDragging = false;
        }
    }

    void onDoubleClick(const event::DoubleClick& e) override {
        if (!lastPressOnZoom) return;
        zoomTravel = 0.0;
        e.consume(this);
    }

    void draw(const DrawArgs& args) override {
        // Static background and border first (also shown in the module browser).
        nvgBeginPath(args.vg);
        nvgRect(args.vg, 0, 0, box.size.x, box.size.y);
        nvgFillColor(args.vg, bgColor);
        nvgFill(args.vg);
        nvgStrokeWidth(args.vg, 1.0f);
        nvgStrokeColor(args.vg, borderColor);
        nvgStroke(args.vg);

        // Top menu band (module browser: default MODE + no-table text).
        drawMenuBand(args);

        if (!module) return;
        Widget::draw(args);
    }

    // Shape through per-column max (left to right) and min (right to left), closed.
    void shapePath(const DrawArgs& args, const float* mins, const float* maxs, int stride,
                   int cols, float x0, float width, float mid, float half) {
        nvgBeginPath(args.vg);
        for (int c = 0; c < cols; c++) {
            float hi = maxs[c * stride];
            if (!std::isfinite(hi)) hi = 0.f;
            const float x = x0 + (float)c / (float)(cols - 1) * width;
            const float y = mid - hi * half;
            if (c == 0) nvgMoveTo(args.vg, x, y);
            else nvgLineTo(args.vg, x, y);
        }
        for (int c = cols - 1; c >= 0; c--) {
            float lo = mins[c * stride];
            if (!std::isfinite(lo)) lo = 0.f;
            const float x = x0 + (float)c / (float)(cols - 1) * width;
            nvgLineTo(args.vg, x, mid - lo * half);
        }
        nvgClosePath(args.vg);
    }

    void drawLayer(const DrawArgs& args, int layer) override {
        if (layer == 1 && module) drawContent(args);
        Widget::drawLayer(args, layer);
    }

    // One kept OUT sample from the module ring (0 before the first write).
    float scopeSample(int64_t i) const {
        if (i < 0) return 0.f;
        float v = module->scopeBuf[(size_t)(i & theKICK::SCOPE_MASK)].load(std::memory_order_relaxed);
        return std::isfinite(v) ? v : 0.f;
    }

    // Oscilloscope of the actual OUT signal (AU scope branch, real-time form).
    // AU: window start = first upward zero crossing after the play position, searched over
    // 60 ms, window = visible length, drawn from the preview samples (which already contain the
    // future). Real OUT has no future, so the newest complete window is used: the search runs
    // over the 60 ms that end one window length before the newest kept sample, and the window
    // (visible length) starts at the crossing, so its right edge is at most the newest sample
    // (= what is sounding now). If no crossing is found the window ends at the newest sample.
    void drawScope(const DrawArgs& args, double visMs, float fullScale,
                   float px, float pw, float mid, float half) {
        const int64_t n = module->scopeWritten.load(std::memory_order_acquire);
        const double rate = module->scopeRate.load(std::memory_order_relaxed);
        if (n < 2 || !(rate > 0.0)) return;
        const double win = std::min(visMs / 1000.0 * rate, (double)(theKICK::SCOPE_CAPACITY / 2));
        // AU: search length = min(window, scopeMaxMs)
        const int64_t searchN = (int64_t)std::min(win, SCOPE_SEARCH_MS / 1000.0 * rate);
        const int64_t latest = (int64_t)std::floor((double)n - 1.0 - win);   // latest start
        double start = (double)latest;
        const int64_t i0 = std::max<int64_t>(n - theKICK::SCOPE_CAPACITY / 2, latest - searchN);
        for (int64_t i = i0; i < latest; i++) {
            const float a = scopeSample(i), b = scopeSample(i + 1);
            if (a < 0.f && b >= 0.f) {
                start = (double)i + (double)(-a / (b - a));
                break;
            }
        }
        const float gain = 1.f / fullScale;
        const int colsN = std::max(2, (int)pw);
        if (win / (double)colsN > 2.0) {
            // Long window: min / max per pixel column (no aliasing), filled like the rest view.
            std::vector<float>& top = scopeTop;
            std::vector<float>& bottom = scopeBottom;
            top.resize((size_t)colsN);
            bottom.resize((size_t)colsN);
            const int64_t s0 = (int64_t)start;
            for (int c = 0; c < colsN; c++) {
                const int64_t a = s0 + (int64_t)((double)c / (double)colsN * win);
                const int64_t b = s0 + (int64_t)((double)(c + 1) / (double)colsN * win);
                float lo = 0.f, hi = 0.f;
                if (a < n) {
                    lo = scopeSample(a); hi = lo;
                    const int64_t e = std::min(n, b + 1);
                    for (int64_t j = a + 1; j < e; j++) {
                        const float v = scopeSample(j);
                        if (v < lo) lo = v;
                        if (v > hi) hi = v;
                    }
                }
                top[(size_t)c] = clamp(hi * gain, -1.f, 1.f);
                bottom[(size_t)c] = clamp(lo * gain, -1.f, 1.f);
            }
            shapePath(args, bottom.data(), top.data(), 1, colsN, px, pw, mid, half);
            nvgFillColor(args.vg, nvgTransRGBAf(previewColor, fillOpacity));
            nvgFill(args.vg);
            nvgStrokeColor(args.vg, previewColor);
            nvgStrokeWidth(args.vg, 1.f);
            nvgStroke(args.vg);
            return;
        }
        // Short window: line through the samples (linear interpolation), area to the centre.
        const int points = std::max(2, (int)(pw * 2.f));
        std::vector<float>& ys = scopeTop;
        ys.resize((size_t)points);
        for (int k = 0; k < points; k++) {
            const double f = (double)k / (double)(points - 1);
            const double pos = start + f * win;
            const int64_t j = (int64_t)std::floor(pos);
            float v = 0.f;
            if (j + 1 < n) {
                const float fr = (float)(pos - (double)j);
                const float a = scopeSample(j);
                v = a + (scopeSample(j + 1) - a) * fr;
            }
            ys[(size_t)k] = mid - clamp(v * gain, -1.f, 1.f) * half;
        }
        // AU: area = line + right edge to centre + left edge to centre, filled; line stroked.
        for (int pass = 0; pass < 2; pass++) {
            nvgBeginPath(args.vg);
            for (int k = 0; k < points; k++) {
                const float x = px + (float)k / (float)(points - 1) * pw;
                if (k == 0) nvgMoveTo(args.vg, x, ys[(size_t)k]);
                else nvgLineTo(args.vg, x, ys[(size_t)k]);
            }
            if (pass == 0) {
                nvgLineTo(args.vg, px + pw, mid);
                nvgLineTo(args.vg, px, mid);
                nvgClosePath(args.vg);
                nvgFillColor(args.vg, nvgTransRGBAf(previewColor, fillOpacity));
                nvgFill(args.vg);
            }
        }
        nvgStrokeColor(args.vg, previewColor);
        nvgStrokeWidth(args.vg, 1.5f);
        nvgStroke(args.vg);
    }

    std::vector<float> scopeTop;      // UI thread scratch (long scope window)
    std::vector<float> scopeBottom;

    void drawContent(const DrawArgs& args) {
        // Plot area between the top menu band and the bottom ZOOM band (1 px clear of each).
        const float px = pad, py = topBand + 1.f;
        const float pw = box.size.x - 2.f * pad;
        const float ph = box.size.y - py - labelBand - 1.f;
        if (pw <= 4.f || ph <= 4.f) return;

        const theKICKPreview::Result& r = preview.latest();

        // Rest window for the current ZOOM (AU window(), recomputed only when it changed).
        if (r.valid && (r.gen != winGen || zoomTravel != winTravel)) {
            winVisMs = theKICKPreview::window(r, zoomTravel, winPeaks.data());
            winGen = r.gen;
            winTravel = zoomTravel;
        }
        const double visMs = (r.valid && winVisMs > 0.0) ? winVisMs : (r.valid ? (double)r.lengthMs : 0.0);

        // Playing: from the trigger until the preview length has elapsed (AU sweepP in [0, 1),
        // real elapsed time, independent of ZOOM).
        bool scope = false;
        if (r.valid && r.lengthMs > 0.f && r.fullScale > 1e-6f) {
            const int64_t hn = module->playheadSamples.load(std::memory_order_acquire);
            const float rate = module->playheadRate.load(std::memory_order_relaxed);
            if (hn >= 0 && rate > 0.f) {
                const double elapsedMs = (double)hn / (double)rate * 1000.0;
                scope = elapsedMs < (double)r.lengthMs;
            }
        }

        // ZOOM bar in the label band (filled bar, fill length = travel), under the labels.
        const math::Rect zr = zoomBarRect();
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, zr.pos.x, zr.pos.y, zr.size.x, zr.size.y, zoomBarRadius);
        nvgFillColor(args.vg, zoomBarColor);
        nvgFill(args.vg);
        if (zoomTravel > 0.0) {
            nvgSave(args.vg);
            nvgIntersectScissor(args.vg, zr.pos.x, zr.pos.y, zr.size.x * (float)zoomTravel, zr.size.y);
            nvgBeginPath(args.vg);
            nvgRoundedRect(args.vg, zr.pos.x, zr.pos.y, zr.size.x, zr.size.y, zoomBarRadius);
            nvgFillColor(args.vg, zoomFillColor);
            nvgFill(args.vg);
            nvgRestore(args.vg);
        }
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, zr.pos.x + 0.5f, zr.pos.y + 0.5f, zr.size.x - 1.f, zr.size.y - 1.f, zoomBarRadius);
        nvgStrokeColor(args.vg, borderColor);
        nvgStrokeWidth(args.vg, 1.f);
        nvgStroke(args.vg);

        // Time grid + labels (follow the visible length); labels on the ZOOM bar.
        if (visMs > 0.0) {
            const double stepMs = gridStep(visMs, pw, minLabelSpacing);
            nvgFontSize(args.vg, labelFontSize);
            nvgFontFaceId(args.vg, APP->window->uiFont->handle);
            const float labelY = zr.pos.y + zr.size.y / 2.f;
            for (int k = 0; k <= 1000; k++) {
                const double t = k * stepMs;
                if (t > visMs + 0.001) break;
                const float x = std::round(px + (float)(t / visMs) * pw) + 0.5f;
                nvgBeginPath(args.vg);
                nvgRect(args.vg, x - 0.5f, py, 1.f, ph);
                nvgFillColor(args.vg, gridColor);
                nvgFill(args.vg);
                if (k == 0 || x < px + pw - labelEdgeSkip) {
                    nvgTextAlign(args.vg, (k == 0 ? NVG_ALIGN_LEFT : NVG_ALIGN_CENTER) | NVG_ALIGN_MIDDLE);
                    nvgFillColor(args.vg, labelColor);
                    nvgText(args.vg, x, labelY, timeLabel(t, stepMs).c_str(), NULL);
                }
            }
        }

        // Center line
        const float mid = std::round(py + ph / 2.f) + 0.5f;
        nvgBeginPath(args.vg);
        nvgRect(args.vg, px, mid - 0.5f, pw, 1.f);
        nvgFillColor(args.vg, centerColor);
        nvgFill(args.vg);

        if (!r.valid) return;
        const float half = ph / 2.f - 1.f;

        if (scope) {
            drawScope(args, visMs, r.fullScale, px, pw, mid, half);
            return;
        }

        // Rest: whole-hit-normalized window (AU: accent fill 0.35 opacity, 1 px stroke)
        const int cols = theKICKPreview::COLUMNS;
        shapePath(args, winPeaks.data(), winPeaks.data() + 1, 2, cols, px, pw, mid, half);
        nvgFillColor(args.vg, nvgTransRGBAf(previewColor, fillOpacity));
        nvgFill(args.vg);
        nvgStrokeColor(args.vg, previewColor);
        nvgStrokeWidth(args.vg, 1.f);
        nvgStroke(args.vg);
    }
};

struct theKICKWidget : ModuleWidget {
    PanelThemeHelper panelThemeHelper;

    madzine::widgets::LargeWhiteKnob* pitchKnob = nullptr;
    madzine::widgets::LargeWhiteKnob* sweepKnob = nullptr;
    madzine::widgets::LargeWhiteKnob* bendKnob = nullptr;
    madzine::widgets::LargeWhiteKnob* decayKnob = nullptr;
    madzine::widgets::WhiteKnob* foldKnob = nullptr;
    theKICKFMKnob* sampleKnob = nullptr;
    madzine::widgets::WhiteKnob* fbKnob = nullptr;
    madzine::widgets::WhiteKnob* toneKnob = nullptr;
    madzine::widgets::LargeWhiteKnob* ratioKnob = nullptr;
    madzine::widgets::LargeWhiteKnob* modDecayKnob = nullptr;

    // Text centred on (x, y): theKICKTextLabel draws centred in its box.
    void addLabel(float x, float y, float w, float h, const char* text, float fs, NVGcolor color, bool bold) {
        addChild(new theKICKTextLabel(Vec(x - w / 2.f, y - h / 2.f), Vec(w, h), text, fs, color, bold));
    }

    theKICKWidget(theKICK* module) {
        setModule(module);
        panelThemeHelper.init(this, "16HP", module ? &module->panelContrast : nullptr);

        box.size = Vec(16 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

        // ================================================================
        // Layout (16HP), v2 2026-12-09.
        // Panel SVG is 243.84 px wide (16 x 15.24); box.size.x is 240 (Rack grid 15 px/HP), so
        // full-width elements (white area, title) use panelW, not box.size.x.
        // Left 12HP area (X 0..180): the user-approved 12HP layout unchanged inside each row
        // (knob columns, sizes, labels, zero dot, MAIN / MOD / OUTPUT 32 pt zone text), with the
        // CV jacks removed; the three rows are moved down together so the freed space forms one
        // block for the waveform display under the title (full width).
        // Right strip: all ten CV jacks in two columns of five, read left to right, top to bottom:
        //   PITCH | FREQ AMT, F. DECAY | RATIO, MOD AMT | M. DECAY, DRIVE | FEEDBACK, LPF | DECAY
        // each with the full knob name above (8 pt, port label rule).
        // White area (2026-12-10): TRIGGER / ACCENT / PITCH ENV / MOD ENV / AMP ENV / DUCK / OUT,
        // labels 7 pt pink at Y 336, jacks at Y = 362, one row at equal pitch (see ioX).
        // Vertical gaps of 6 px between blocks (display, MAIN, MOD, OUTPUT, I/O labels; display,
        // CV rows, I/O labels). Text measured with Rack's DejaVuSans (fontstash scale fs / 2384);
        // checked with a coordinate script (overlap, panel edges, label gaps, jack spacing).
        // ================================================================
        const float panelW = 16.f * 15.24f;           // 243.84, SVG width
        // 2026-12-09 distribute: left knob area = panel left edge .. leftmost CV strip label
        // (MOD AMT, left ink 166.33). Three columns at equal 56 px pitch; left margin (FREQ /
        // RATIO / DRIVE knob edge 7.3) equals the gap from the right column (M. DECAY label right
        // ink 158.99) to the CV strip (7.34).
        const float col3[3] = {25.8f, 81.8f, 137.8f};
        // OUTPUT small knobs: DRIVE left edge aligned with the large-knob left edge (7.3); the
        // three 30 px knobs and DECAY (col3[2]) separated by equal 7.3 px edge gaps, so the
        // OUTPUT row spans the same width as the MAIN / MOD knobs.
        const float col3s[3] = {22.3f, 59.6f, 96.9f};
        const float zoneX = 81.8f;                    // zone text centred on the middle column

        // 2026-12-09 fill gap: the white-area labels moved inside the white area, so the rows,
        // CV strip and display bottom move down 8.6 px; the lowest ink (OUTPUT zone text bottom
        // 323.99, CV row 5 jack bottom 323.85) keeps 6 px above the white area (330).
        const float row1Y = 156.8f;    // MAIN knobs
        const float row2Y = 223.95f;   // MOD knobs
        const float row3Y = 291.1f;    // OUTPUT knobs
        const float zoneDY = 22.83f;   // zone text centre below knob centre (12HP value)

        const Vec dispPos = Vec(15.f, 32.f);
        const Vec dispSize = Vec(panelW - 30.f, 89.1f);

        // CV strip columns: FEEDBACK (widest right-column label, 37.1 px) ends 2.08 px inside the
        // panel edge (240); MOD AMT / M. DECAY keep 2 px between them; F. DECAY clears the
        // F. DECAY knob by 2.8 px.
        const float cvX[2] = {183.3f, 219.3f};
        const float cvY0 = 147.3f;                    // first CV row
        const float cvDY = 41.175f;                   // CV row pitch

        // 2026-12-10: seven white-area jacks (TRIGGER, ACCENT, PITCH ENV, MOD ENV, AMP ENV, DUCK,
        // OUT) in one row, ALEXANDERPLATZ edge rule: first jack X = 15, last X = box.size.x - 15
        // (225), equal 35 px pitch (symmetric about the box centre 120). Jack edges 3 .. 237.
        // 7 pt label ink widths (DejaVuSans, em / 1.164 x 7): TRIGGER 26.9, ACCENT 24.5,
        // PITCH ENV 32.1, MOD ENV 28.9, AMP ENV 27.3, DUCK 17.2, OUT 12.8 -> smallest gap between
        // neighbouring labels 4.5 px (PITCH ENV / MOD ENV); first label left ink 1.5.
        const int IO_COUNT = 7;
        const float ioPitch = (box.size.x - 30.f) / (float)(IO_COUNT - 1);   // 35
        float ioX[IO_COUNT];
        for (int i = 0; i < IO_COUNT; i++) ioX[i] = 15.f + ioPitch * (float)i;

        const float whiteBoxY = 330.f;
        const float ioY = 362.f;      // white-area jacks (F / MADREPEATER standard)

        const float labelW = 60.f;
        const float labelH = 14.f;
        const NVGcolor white = nvgRGB(255, 255, 255);

        // ================================================================
        // Layer 1: Background (white area over the full SVG width)
        // ================================================================
        addChild(new theKICKWhiteBox(Vec(0, whiteBoxY), Vec(panelW, box.size.y - whiteBoxY)));

        // ================================================================
        // Layer 2: Title, waveform display
        // ================================================================
        addChild(new theKICKTextLabel(Vec(0, 1), Vec(panelW, 20), "theKICK", 14.f, nvgRGB(255, 200, 0), true));
        addChild(new theKICKTextLabel(Vec(0, 14), Vec(panelW, 16), "MADZINE", 10.f, nvgRGB(255, 200, 0), false));

        addChild(new theKICKWaveformDisplay(dispPos, dispSize, module));

        // ================================================================
        // Layer 2b: Zone names, background decoration (Pyramid: 32 pt bold, grey 160).
        // Added before the knobs and jacks so those render on top.
        // ================================================================
        const NVGcolor zoneGray = nvgRGB(160, 160, 160);
        addLabel(zoneX, row1Y + zoneDY, 180.f, 40.f, "MAIN", 32.f, zoneGray, true);
        addLabel(zoneX, row2Y + zoneDY, 180.f, 40.f, "MOD", 32.f, zoneGray, true);
        addLabel(zoneX, row3Y + zoneDY, 180.f, 40.f, "OUTPUT", 32.f, zoneGray, true);

        // ================================================================
        // Layer 3: Knobs and ports
        // ================================================================

        // --- MAIN row ---
        pitchKnob = createParamCentered<madzine::widgets::LargeWhiteKnob>(Vec(col3[0], row1Y), module, theKICK::PITCH_PARAM);
        addParam(pitchKnob);
        sweepKnob = createParamCentered<madzine::widgets::LargeWhiteKnob>(Vec(col3[1], row1Y), module, theKICK::SWEEP_PARAM);
        addParam(sweepKnob);
        // Zero dot at 12 o'clock, touching the knob rim (visible edge 18 px), clear of the label
        // line above (FREQ AMT Q tail ends 1.2 px above the dot).
        addChild(new theKICKZeroDot(Vec(col3[1], row1Y - 19.2f), 1.5f));
        bendKnob = createParamCentered<madzine::widgets::LargeWhiteKnob>(Vec(col3[2], row1Y), module, theKICK::BEND_PARAM);
        addParam(bendKnob);

        // --- MOD row ---
        // LOAD WAV and MODE live in the waveform display top band dropdowns (MODE_PARAM / MODE
        // lights kept in the enums).
        ratioKnob = createParamCentered<madzine::widgets::LargeWhiteKnob>(Vec(col3[0], row2Y), module, theKICK::RATIO_PARAM);
        addParam(ratioKnob);
        sampleKnob = createParamCentered<theKICKFMKnob>(Vec(col3[1], row2Y), module, theKICK::SAMPLE_PARAM);
        sampleKnob->kickModule = module;
        addParam(sampleKnob);
        modDecayKnob = createParamCentered<madzine::widgets::LargeWhiteKnob>(Vec(col3[2], row2Y), module, theKICK::MOD_DECAY_PARAM);
        addParam(modDecayKnob);

        // --- OUTPUT row: DRIVE, FEEDBACK, LPF (small), DECAY (large, right column) ---
        foldKnob = createParamCentered<madzine::widgets::WhiteKnob>(Vec(col3s[0], row3Y), module, theKICK::FOLD_PARAM);
        addParam(foldKnob);
        fbKnob = createParamCentered<madzine::widgets::WhiteKnob>(Vec(col3s[1], row3Y), module, theKICK::FB_PARAM);
        addParam(fbKnob);
        toneKnob = createParamCentered<madzine::widgets::WhiteKnob>(Vec(col3s[2], row3Y), module, theKICK::TONE_PARAM);
        addParam(toneKnob);
        decayKnob = createParamCentered<madzine::widgets::LargeWhiteKnob>(Vec(col3[2], row3Y), module, theKICK::DECAY_PARAM);
        addParam(decayKnob);

        // --- CV strip (right): two columns, five rows ---
        auto cvPos = [&](int row, int col) { return Vec(cvX[col], cvY0 + row * cvDY); };
        addInput(createInputCentered<PJ301MPort>(cvPos(0, 0), module, theKICK::PITCH_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(0, 1), module, theKICK::SWEEP_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(1, 0), module, theKICK::BEND_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(1, 1), module, theKICK::RATIO_CV_INPUT));
        {
            auto* fmPort = createInputCentered<theKICKDimmablePort>(cvPos(2, 0), module, theKICK::SAMPLE_CV_INPUT);
            fmPort->kickModule = module;
            addInput(fmPort);
        }
        addInput(createInputCentered<PJ301MPort>(cvPos(2, 1), module, theKICK::MOD_DECAY_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(3, 0), module, theKICK::FOLD_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(3, 1), module, theKICK::FB_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(4, 0), module, theKICK::TONE_CV_INPUT));
        addInput(createInputCentered<PJ301MPort>(cvPos(4, 1), module, theKICK::DECAY_CV_INPUT));

        // --- I/O in the white area ---
        addInput(createInputCentered<PJ301MPort>(Vec(ioX[0], ioY), module, theKICK::TRIGGER_INPUT));
        addInput(createInputCentered<PJ301MPort>(Vec(ioX[1], ioY), module, theKICK::ACCENT_INPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(ioX[2], ioY), module, theKICK::PITCH_ENV_OUTPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(ioX[3], ioY), module, theKICK::MOD_ENV_OUTPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(ioX[4], ioY), module, theKICK::AMP_ENV_OUTPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(ioX[5], ioY), module, theKICK::DUCK_OUTPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(ioX[6], ioY), module, theKICK::OUT_OUTPUT));

        // ================================================================
        // Layer 4: Labels (added last so never obscured)
        // Standard label centre Y = knobY - r - 2.5 - 0.37 * fontSize.
        // ================================================================

        // MAIN row (10 pt), one line for all three: 1.3 px above the standard line so the FREQ AMT
        // Q tail clears the zero dot.
        const float mainLabelY = row1Y - 26.f;
        addLabel(col3[0], mainLabelY, labelW, labelH, "FREQ", 10.f, white, true);
        addLabel(col3[1], mainLabelY, labelW, labelH, "FREQ AMT", 10.f, white, true);
        addLabel(col3[2], mainLabelY, labelW, labelH, "F. DECAY", 10.f, white, true);

        // MOD row (10 pt)
        const float modLabelY = row2Y - 18.5f - 2.5f - 3.7f;
        addLabel(col3[0], modLabelY, labelW, labelH, "RATIO", 10.f, white, true);
        addLabel(col3[1], modLabelY, labelW, labelH, "MOD AMT", 10.f, white, true);
        addLabel(col3[2], modLabelY, labelW, labelH, "M. DECAY", 10.f, white, true);

        // OUTPUT row: DECAY 10 pt on the standard line of a 37 px knob; the 8 pt labels share its
        // baseline (centre lower by (10 - 8) * 0.2974 = 0.59 px), so the row reads as one line.
        const float outLabelY = row3Y - 18.5f - 2.5f - 3.7f;
        const float outSmallLabelY = outLabelY + 0.59f;
        addLabel(col3s[0], outSmallLabelY, labelW, labelH, "DRIVE", 8.f, white, true);
        addLabel(col3s[1], outSmallLabelY, labelW, labelH, "FEEDBACK", 8.f, white, true);
        addLabel(col3s[2], outSmallLabelY, labelW, labelH, "LPF", 8.f, white, true);
        addLabel(col3[2], outLabelY, labelW, labelH, "DECAY", 10.f, white, true);

        // CV strip labels (8 pt, port label rule: centre = portY - 11.85 - 2.5 - 0.37 * 8).
        const char* cvNames[5][2] = {{"FREQ", "FREQ AMT"}, {"F. DECAY", "RATIO"}, {"MOD AMT", "M. DECAY"},
                                     {"DRIVE", "FEEDBACK"}, {"LPF", "DECAY"}};
        for (int r = 0; r < 5; r++) {
            for (int c = 0; c < 2; c++) {
                Vec p = cvPos(r, c);
                addLabel(p.x, p.y - 11.85f - 2.5f - 2.96f, labelW, labelH, cvNames[r][c], 8.f, white, true);
            }
        }

        // I/O labels inside the white area (F / MADREPEATER standard): box top 336, height 14
        // (centre 343), 7 pt bold pink.
        const float ioLabelY = 336.f + labelH / 2.f;
        const NVGcolor ioPink = nvgRGB(255, 133, 133);
        const char* ioNames[IO_COUNT] = {"TRIGGER", "ACCENT", "PITCH ENV", "MOD ENV", "AMP ENV", "DUCK", "OUT"};
        for (int i = 0; i < IO_COUNT; i++)
            addLabel(ioX[i], ioLabelY, ioPitch, labelH, ioNames[i], 7.f, ioPink, true);
    }

    void step() override {
        theKICK* module = dynamic_cast<theKICK*>(this->module);
        if (module) {
            panelThemeHelper.step(module);

            // CV modulation ring display
            auto updateKnobMod = [](auto* knob, bool connected, float mod) {
                if (!knob) return;
                knob->setModulationEnabled(connected);
                if (connected) knob->setModulation(mod);
            };

            updateKnobMod(pitchKnob, module->inputs[theKICK::PITCH_CV_INPUT].isConnected(), module->pitchCvMod);
            updateKnobMod(sweepKnob, module->inputs[theKICK::SWEEP_CV_INPUT].isConnected(), module->sweepCvMod);
            updateKnobMod(bendKnob, module->inputs[theKICK::BEND_CV_INPUT].isConnected(), module->bendCvMod);
            updateKnobMod(decayKnob, module->inputs[theKICK::DECAY_CV_INPUT].isConnected(), module->decayCvMod);
            updateKnobMod(foldKnob, module->inputs[theKICK::FOLD_CV_INPUT].isConnected(), module->foldCvMod);
            updateKnobMod(sampleKnob, module->inputs[theKICK::SAMPLE_CV_INPUT].isConnected(), module->sampleCvMod);
            updateKnobMod(fbKnob, module->inputs[theKICK::FB_CV_INPUT].isConnected(), module->fbCvMod);
            updateKnobMod(toneKnob, module->inputs[theKICK::TONE_CV_INPUT].isConnected(), module->toneCvMod);
            updateKnobMod(ratioKnob, module->inputs[theKICK::RATIO_CV_INPUT].isConnected(), module->ratioCvMod);
            updateKnobMod(modDecayKnob, module->inputs[theKICK::MOD_DECAY_CV_INPUT].isConnected(), module->modDecayCvMod);
        }
        ModuleWidget::step();
    }

    void appendContextMenu(ui::Menu* menu) override {
        theKICK* module = dynamic_cast<theKICK*>(this->module);
        if (!module) return;

        addPanelThemeMenu(menu, module);

        // Modulation OSC load / clear and MODE: dropdowns in the waveform display top band
        // (user ruling 2026-12-09: removed from the context menu).

        menu->addChild(new MenuSeparator());
        menu->addChild(createMenuLabel("Oversampling"));

        menu->addChild(createMenuItem("2x Oversample", CHECKMARK(module->oversampleRate == 2), [=]() {
            module->oversampleRate = (module->oversampleRate == 2) ? 1 : 2;
            module->setupOversamplingFilters();
        }));
    }
};

Model* modeltheKICK = createModel<theKICK, theKICKWidget>("theKICK");
