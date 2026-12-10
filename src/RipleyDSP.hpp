#pragma once
#include "plugin.hpp"

// ============================================================
// ChaosGenerator - Lorenz Attractor 混沌系統
// 從 EllenRipley.cpp 提取，供衍生模組共用
// ============================================================
struct ChaosGenerator {
    float x = 0.1f;
    float y = 0.1f;
    float z = 0.1f;

    void reset() {
        x = 0.1f;
        y = 0.1f;
        z = 0.1f;
    }

    float process(float rate) {
        float dt = rate * 0.001f;

        float dx = 7.5f * (y - x);
        float dy = x * (30.9f - z) - y;
        float dz = x * y - 1.02f * z;

        x += dx * dt;
        y += dy * dt;
        z += dz * dt;

        // Prevent numerical explosion
        if (std::isnan(x) || std::isnan(y) || std::isnan(z) ||
            std::abs(x) > 100.0f || std::abs(y) > 100.0f || std::abs(z) > 100.0f) {
            reset();
        }

        return clamp(x * 0.1f, -1.0f, 1.0f);
    }
};

// ============================================================
// ReverbProcessor - Freeverb 風格 (8 comb + 4 allpass)
// 從 EllenRipley.cpp 提取
// ============================================================
struct ReverbProcessor {
    // True-stereo Freeverb-style reverb: each channel (one instance per side) runs its own
    // eight parallel feedback combs and four series allpasses. Left and right use different
    // lengths, so the two sides are decorrelated in every band, including the lows.
    //
    // Length choice:
    // - Both sides use eight combs spread over the same range (~23-35 ms at 48 kHz), with
    //   nearly equal mean length, so neither side is denser or rings longer on average.
    // - No comb length is close to a whole number of periods of any note C2-C6 (fundamental
    //   and 3rd harmonic, 44.1 and 48 kHz). The old length 1557 was 12.0 periods of F#4 at
    //   48 kHz, which made one side up to ~28 dB louder on that note.
    // - Among such lengths, the L/R sets were searched so that the per-note L/R level
    //   difference over C2-C6 (sine and triangle, several room/damping/decay settings) has
    //   no overall bias and small worst cases. Lengths only; no frequency-dependent gain.
    // - Right allpasses are prime lengths about 13% longer than the left ones; this offsets
    //   the low-frequency phase between the sides so short reverbs are decorrelated too.
    static constexpr int NUM_COMBS = 8;
    static constexpr int NUM_ALLPASS = 4;
    static constexpr int COMB_SIZES_L[NUM_COMBS] = {1663, 1570, 1480, 1396, 1328, 1246, 1217, 1082};
    static constexpr int COMB_SIZES_R[NUM_COMBS] = {1614, 1585, 1451, 1411, 1316, 1258, 1189, 1149};
    static constexpr int ALLPASS_SIZES_L[NUM_ALLPASS] = {556, 441, 341, 225};
    static constexpr int ALLPASS_SIZES_R[NUM_ALLPASS] = {613, 503, 389, 257};
    static constexpr int COMB_MAX_SIZE = 1663;
    static constexpr int ALLPASS_MAX_SIZE = 613;

    float combBuffer[NUM_COMBS][COMB_MAX_SIZE];
    int combIndex[NUM_COMBS] = {0, 0, 0, 0, 0, 0, 0, 0};
    // Lowpass filters in comb feedback loops
    float combLp[NUM_COMBS] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

    float allpassBuffer[NUM_ALLPASS][ALLPASS_MAX_SIZE];
    int allpassIndex[NUM_ALLPASS] = {0, 0, 0, 0};

    // Highpass filter for reverb output (to remove sub-100Hz)
    float hpState = 0.0f;

    // Room reflection taps: same comb slots, offsets and gains on both sides.
    static constexpr int NUM_TAPS = 4;
    static constexpr int TAP_COMB[NUM_TAPS] = {0, 1, 4, 5};
    static constexpr float TAP_OFFSET[NUM_TAPS] = {400.0f, 350.0f, 380.0f, 420.0f};
    static constexpr float TAP_CHAOS[NUM_TAPS] = {50.0f, 40.0f, 45.0f, 55.0f};
    static constexpr float TAP_GAIN[NUM_TAPS] = {0.15f, 0.12f, 0.13f, 0.11f};

    // Each comb's feedback is scaled to its length so all combs decay at the same rate per
    // second (equal tail decay on both sides), and its output is normalized so steady-state
    // energy stays the same as at the reference length.
    static constexpr float COMB_REF_SIZE = 1378.0f;
    // Comb sum scale: keeps the overall output level of the previous versions (white noise).
    static constexpr float COMB_OUT_SCALE = 0.4433f;
    float cachedFeedback = -1.0f;
    float cachedDamping = -1.0f;
    bool cachedLeft = true;
    float combFb[NUM_COMBS] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    float combNorm[NUM_COMBS] = {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f};

    // White-noise power gain of a feedback comb with one-pole lowpass (coeff d) in the loop:
    // mean over frequency of 1 / (1 - g^2 |H(w)|^2), closed form.
    static float combEnergy(float g, float d) {
        // b^2 - 4a^2 factored as d^2 (1 - g^2)(b + 2a) to avoid float cancellation near g = 1
        float a = 1.0f - d;
        float b = 1.0f + a * a - g * g * d * d;
        float denom = std::sqrt(std::max((1.0f - g * g) * (b + 2.0f * a), 1e-12f));
        return 1.0f + g * g * d / denom;
    }

    void updateCombCoeffs(float feedback, float dampingCoeff, bool isLeftChannel) {
        if (feedback == cachedFeedback && dampingCoeff == cachedDamping && isLeftChannel == cachedLeft) return;
        cachedFeedback = feedback;
        cachedDamping = dampingCoeff;
        cachedLeft = isLeftChannel;
        const int* sizes = isLeftChannel ? COMB_SIZES_L : COMB_SIZES_R;
        float refEnergy = combEnergy(feedback, dampingCoeff);
        for (int i = 0; i < NUM_COMBS; i++) {
            float g = std::pow(feedback, (float)sizes[i] / COMB_REF_SIZE);
            combFb[i] = g;
            combNorm[i] = std::sqrt(refEnergy / combEnergy(g, dampingCoeff));
        }
    }

    ReverbProcessor() { reset(); }

    void reset() {
        for (int c = 0; c < NUM_COMBS; c++) {
            for (int i = 0; i < COMB_MAX_SIZE; i++) combBuffer[c][i] = 0.0f;
            combIndex[c] = 0;
            combLp[c] = 0.0f;
        }
        for (int a = 0; a < NUM_ALLPASS; a++) {
            for (int i = 0; i < ALLPASS_MAX_SIZE; i++) allpassBuffer[a][i] = 0.0f;
            allpassIndex[a] = 0;
        }
        hpState = 0.0f;
        cachedFeedback = -1.0f;
        cachedDamping = -1.0f;
    }

    static float processComb(float input, float* buffer, int size, int& index, float feedback, float& lp, float damping) {
        if (index >= size) index = 0;
        float output = buffer[index];
        // Apply lowpass filter to feedback signal
        lp = lp + (output - lp) * damping;
        // Write input + filtered feedback
        buffer[index] = input + lp * feedback;
        if (++index >= size) index = 0;
        return output;
    }

    // True Schroeder allpass: H(z) = (-g + z^-N) / (1 - g z^-N), |H| = 1 at all frequencies,
    // so different L/R allpass lengths change phase/time structure but not level.
    static float processAllpass(float input, float* buffer, int size, int& index, float gain) {
        if (index >= size) index = 0;
        float delayed = buffer[index];
        float w = input + delayed * gain;
        float output = delayed - w * gain;
        buffer[index] = w;
        if (++index >= size) index = 0;
        return output;
    }

    static int tapIndex(int index, int offset, int size) {
        return ((index - offset) % size + size) % size;
    }

    float process(float inputL, float inputR, float roomSize, float damping, float decay,
                  bool isLeftChannel, bool chaosEnabled, float chaosOutput, float sampleRate) {

        // Use proper stereo input instead of mixing to mono
        float input = isLeftChannel ? inputL : inputR;

        // Calculate feedback based on decay - much wider range for 10+ second tails
        float feedback = 0.5f + decay * 0.485f; // 0.5 to 0.985 (near infinite at max)
        if (chaosEnabled) {
            feedback += chaosOutput * 0.5f;
            feedback = clamp(feedback, 0.0f, 0.995f);
        }

        // Damping: low value = more damping (darker), high value = less damping (brighter)
        float dampingCoeff = 0.05f + damping * 0.9f;

        // Room size scales the comb input and the reflection tap positions
        float roomScale = 0.3f + roomSize * 1.4f; // 0.3 to 1.7 scaling

        updateCombCoeffs(feedback, dampingCoeff, isLeftChannel);
        const int* combSizes = isLeftChannel ? COMB_SIZES_L : COMB_SIZES_R;
        const int* allpassSizes = isLeftChannel ? ALLPASS_SIZES_L : ALLPASS_SIZES_R;

        int tapIdx[NUM_TAPS];
        for (int t = 0; t < NUM_TAPS; t++) {
            int c = TAP_COMB[t];
            int offset = std::max(0, (int)(roomSize * TAP_OFFSET[t] + chaosOutput * TAP_CHAOS[t]));
            tapIdx[t] = tapIndex(combIndex[c], offset, combSizes[c]);
        }

        float roomInput = input * roomScale;
        float combOut = 0.0f;
        for (int c = 0; c < NUM_COMBS; c++) {
            combOut += combNorm[c] * processComb(roomInput, combBuffer[c], combSizes[c], combIndex[c],
                                                 combFb[c], combLp[c], dampingCoeff);
        }

        // Add room reflections
        for (int t = 0; t < NUM_TAPS; t++) {
            int c = TAP_COMB[t];
            combOut += combNorm[c] * combBuffer[c][tapIdx[t]] * roomSize * TAP_GAIN[t];
        }

        combOut *= COMB_OUT_SCALE;

        // Series allpass diffusion (own lengths per side)
        float diffused = combOut;
        for (int a = 0; a < NUM_ALLPASS; a++) {
            diffused = processAllpass(diffused, allpassBuffer[a], allpassSizes[a], allpassIndex[a], 0.5f);
        }

        // Apply highpass filter to remove frequencies below ~100Hz
        float hpCutoff = 100.0f / (sampleRate * 0.5f); // Normalized frequency
        hpCutoff = clamp(hpCutoff, 0.001f, 0.1f); // Safety clamp
        hpState += (diffused - hpState) * hpCutoff;
        float hpOutput = diffused - hpState;

        return hpOutput;
    }
};

// ============================================================
// GrainProcessor - 16 Grains 粒子處理器
// 從 EllenRipley.cpp 提取
// ============================================================
struct GrainProcessor {
    static constexpr int GRAIN_BUFFER_SIZE = 8192;
    float grainBuffer[GRAIN_BUFFER_SIZE];
    int grainWriteIndex = 0;

    struct Grain {
        bool active = false;
        float position = 0.0f;
        float size = 0.0f;
        float envelope = 0.0f;
        float direction = 1.0f;
        float pitch = 1.0f;
    };

    static constexpr int MAX_GRAINS = 16;
    Grain grains[MAX_GRAINS];

    float phase = 0.0f;

    GrainProcessor() { reset(); }

    void reset() {
        for (int i = 0; i < GRAIN_BUFFER_SIZE; i++) {
            grainBuffer[i] = 0.0f;
        }
        grainWriteIndex = 0;

        for (int i = 0; i < MAX_GRAINS; i++) {
            grains[i].active = false;
        }
        phase = 0.0f;
    }

    float process(float input, float grainSize, float density, float position,
                  bool chaosEnabled, float chaosOutput, float sampleRate) {

        grainBuffer[grainWriteIndex] = input;
        grainWriteIndex = (grainWriteIndex + 1) % GRAIN_BUFFER_SIZE;

        float grainSizeMs = grainSize * 99.0f + 1.0f;
        float grainSamples = (grainSizeMs / 1000.0f) * sampleRate;

        float densityValue = density;
        if (chaosEnabled) {
            densityValue += chaosOutput * 0.3f;
        }
        densityValue = clamp(densityValue, 0.0f, 1.0f);

        float triggerRate = densityValue * 50.0f + 1.0f;
        phase += triggerRate / sampleRate;

        if (phase >= 1.0f) {
            phase -= 1.0f;

            for (int i = 0; i < MAX_GRAINS; i++) {
                if (!grains[i].active) {
                    grains[i].active = true;
                    grains[i].size = grainSamples;
                    grains[i].envelope = 0.0f;

                    float pos = position;
                    if (chaosEnabled) {
                        pos += chaosOutput * 20.0f;
                        if (random::uniform() < 0.3f) {
                            grains[i].direction = -1.0f;
                        } else {
                            grains[i].direction = 1.0f;
                        }

                        if (densityValue > 0.7f && random::uniform() < 0.2f) {
                            grains[i].pitch = random::uniform() < 0.5f ? 0.5f : 2.0f;
                        } else {
                            grains[i].pitch = 1.0f;
                        }
                    } else {
                        grains[i].direction = 1.0f;
                        grains[i].pitch = 1.0f;
                    }

                    pos = clamp(pos, 0.0f, 1.0f);
                    grains[i].position = pos * GRAIN_BUFFER_SIZE;
                    break;
                }
            }
        }

        float output = 0.0f;
        int activeGrains = 0;

        for (int i = 0; i < MAX_GRAINS; i++) {
            if (grains[i].active) {
                float envPhase = grains[i].envelope / grains[i].size;

                if (envPhase >= 1.0f) {
                    grains[i].active = false;
                    continue;
                }

                float env = 0.5f * (1.0f - cos(envPhase * 2.0f * M_PI));

                int readPos = (int)grains[i].position;
                readPos = ((readPos % GRAIN_BUFFER_SIZE) + GRAIN_BUFFER_SIZE) % GRAIN_BUFFER_SIZE;

                float sample = grainBuffer[readPos];
                output += sample * env;

                grains[i].position += grains[i].direction * grains[i].pitch;

                while (grains[i].position >= GRAIN_BUFFER_SIZE) {
                    grains[i].position -= GRAIN_BUFFER_SIZE;
                }
                while (grains[i].position < 0) {
                    grains[i].position += GRAIN_BUFFER_SIZE;
                }

                grains[i].envelope += 1.0f;
                activeGrains++;
            }
        }

        if (activeGrains > 0) {
            output /= sqrt(activeGrains);
        }

        return output;
    }
};
