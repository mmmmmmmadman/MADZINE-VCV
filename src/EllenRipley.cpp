#include "plugin.hpp"
#include "widgets/Knobs.hpp"
#include "widgets/PanelTheme.hpp"

using namespace rack;
using namespace rack::engine;
using namespace rack::math;

struct EnhancedTextLabel : TransparentWidget {
    std::string text;
    float fontSize;
    NVGcolor color;
    bool bold;

    EnhancedTextLabel(Vec pos, Vec size, std::string text, float fontSize = 8.f,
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
            // 使用描邊模擬粗體效果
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

struct WhiteBackgroundBox : Widget {
    WhiteBackgroundBox(Vec pos, Vec size) {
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

// StandardBlackKnob 現在從 widgets/Knobs.hpp 引入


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

    float process(float inputL, float inputR, float grainDensity,
                  float roomSize, float damping, float decay, bool isLeftChannel,
                  bool chaosEnabled, float chaosOutput, float sampleRate) {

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
    dsp::SchmittTrigger grainTrigger;
    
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
                        pos += chaosOutput * 20.0f; // Enhanced shift 10x from 2.0f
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
                // Ensure readPos is always valid
                readPos = ((readPos % GRAIN_BUFFER_SIZE) + GRAIN_BUFFER_SIZE) % GRAIN_BUFFER_SIZE;
                
                float sample = grainBuffer[readPos];
                output += sample * env;
                
                // Update position with proper boundary handling
                grains[i].position += grains[i].direction * grains[i].pitch;
                
                // Handle position wrapping to prevent accumulated floating point errors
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

struct EllenRipley : rack::engine::Module {
    int panelTheme = madzineDefaultTheme;
    float panelContrast = madzineDefaultContrast; // -1 = Auto (follow VCV) // 0 = Sashimi, 1 = Boring

    enum ParamIds {
        DELAY_TIME_L_PARAM,
        DELAY_TIME_R_PARAM,
        DELAY_FEEDBACK_PARAM,
        DELAY_CHAOS_PARAM,
        WET_DRY_PARAM,
        CHAOS_RATE_PARAM,
        GRAIN_SIZE_PARAM,
        GRAIN_DENSITY_PARAM,
        GRAIN_POSITION_PARAM,
        GRAIN_CHAOS_PARAM,
        GRAIN_WET_DRY_PARAM,
        REVERB_ROOM_SIZE_PARAM,
        REVERB_DAMPING_PARAM,
        REVERB_DECAY_PARAM,
        REVERB_CHAOS_PARAM,
        REVERB_WET_DRY_PARAM,
        CHAOS_AMOUNT_PARAM,
        CHAOS_SHAPE_PARAM,
        NUM_PARAMS
    };
    enum InputIds {
        LEFT_AUDIO_INPUT,
        RIGHT_AUDIO_INPUT,
        DELAY_TIME_L_CV_INPUT,
        DELAY_TIME_R_CV_INPUT,
        DELAY_FEEDBACK_CV_INPUT,
        GRAIN_SIZE_CV_INPUT,
        GRAIN_DENSITY_CV_INPUT,
        GRAIN_POSITION_CV_INPUT,
        REVERB_ROOM_SIZE_CV_INPUT,
        REVERB_DAMPING_CV_INPUT,
        REVERB_DECAY_CV_INPUT,
        NUM_INPUTS
    };
    enum OutputIds {
        LEFT_AUDIO_OUTPUT,
        RIGHT_AUDIO_OUTPUT,
        CHAOS_CV_OUTPUT,
        NUM_OUTPUTS
    };
    enum LightIds {
        DELAY_CHAOS_LIGHT,
        GRAIN_CHAOS_LIGHT,
        REVERB_CHAOS_LIGHT,
        CHAOS_SHAPE_LIGHT,
        NUM_LIGHTS
    };

    static constexpr int DELAY_BUFFER_SIZE = 96000;
    static constexpr int MAX_POLY = 16;
    float leftDelayBuffer[MAX_POLY][DELAY_BUFFER_SIZE];
    float rightDelayBuffer[MAX_POLY][DELAY_BUFFER_SIZE];
    int delayWriteIndex[MAX_POLY];

    ChaosGenerator chaosGen[MAX_POLY];
    GrainProcessor leftGrainProcessor[MAX_POLY];
    GrainProcessor rightGrainProcessor[MAX_POLY];
    ReverbProcessor leftReverbProcessor[MAX_POLY];
    ReverbProcessor rightReverbProcessor[MAX_POLY];
    
    bool delayChaosMod = false;
    bool grainChaosMod = false;
    bool reverbChaosMod = false;

    // CV 調變顯示用
    float delayTimeLCvMod = 0.0f;
    float delayTimeRCvMod = 0.0f;
    float delayFeedbackCvMod = 0.0f;
    float grainSizeCvMod = 0.0f;
    float grainDensityCvMod = 0.0f;
    float grainPositionCvMod = 0.0f;
    float reverbRoomSizeCvMod = 0.0f;
    float reverbDampingCvMod = 0.0f;
    float reverbDecayCvMod = 0.0f;
    
    EllenRipley() {
        config(NUM_PARAMS, NUM_INPUTS, NUM_OUTPUTS, NUM_LIGHTS);

        configParam(DELAY_TIME_L_PARAM, 0.001f, 2.0f, 0.25f, "Delay Time L", " s");
        configParam(DELAY_TIME_R_PARAM, 0.001f, 2.0f, 0.25f, "Delay Time R", " s");
        configParam(DELAY_FEEDBACK_PARAM, 0.0f, 0.95f, 0.3f, "Feedback", "%", 0.f, 100.f);
        configParam(DELAY_CHAOS_PARAM, 0.0f, 1.0f, 0.0f, "Delay Chaos");
        configParam(WET_DRY_PARAM, 0.0f, 1.0f, 0.0f, "Delay Wet/Dry", "%", 0.f, 100.f);
        configParam(CHAOS_RATE_PARAM, 0.0f, 1.0f, 0.01f, "Chaos Rate");

        configParam(GRAIN_SIZE_PARAM, 0.0f, 1.0f, 0.3f, "Grain Size");
        configParam(GRAIN_DENSITY_PARAM, 0.0f, 1.0f, 0.4f, "Grain Density/Glitch");
        configParam(GRAIN_POSITION_PARAM, 0.0f, 1.0f, 0.5f, "Grain Position/Chaos");
        configParam(GRAIN_CHAOS_PARAM, 0.0f, 1.0f, 0.0f, "Grain Chaos");
        configParam(GRAIN_WET_DRY_PARAM, 0.0f, 1.0f, 0.0f, "Gratch Wet/Dry", "%", 0.f, 100.f);

        configParam(REVERB_ROOM_SIZE_PARAM, 0.0f, 1.0f, 0.5f, "Room Size");
        configParam(REVERB_DAMPING_PARAM, 0.0f, 1.0f, 0.4f, "Damping");
        configParam(REVERB_DECAY_PARAM, 0.0f, 1.0f, 0.6f, "Decay");
        configParam(REVERB_CHAOS_PARAM, 0.0f, 1.0f, 0.0f, "Reverb Chaos");
        configParam(REVERB_WET_DRY_PARAM, 0.0f, 1.0f, 0.0f, "Reverb Wet/Dry", "%", 0.f, 100.f);
        configParam(CHAOS_AMOUNT_PARAM, 0.0f, 1.0f, 1.0f, "Chaos Amount");
        configParam(CHAOS_SHAPE_PARAM, 0.0f, 1.0f, 0.0f, "Chaos Shape");

        configInput(LEFT_AUDIO_INPUT, "Left Audio");
        configInput(RIGHT_AUDIO_INPUT, "Right Audio");
        configInput(DELAY_TIME_L_CV_INPUT, "Delay Time L CV");
        configInput(DELAY_TIME_R_CV_INPUT, "Delay Time R CV");
        configInput(DELAY_FEEDBACK_CV_INPUT, "Feedback CV");
        configInput(GRAIN_SIZE_CV_INPUT, "Grain Size CV");
        configInput(GRAIN_DENSITY_CV_INPUT, "Grain Density CV");
        configInput(GRAIN_POSITION_CV_INPUT, "Grain Position CV");
        configInput(REVERB_ROOM_SIZE_CV_INPUT, "Reverb Room Size CV");
        configInput(REVERB_DAMPING_CV_INPUT, "Reverb Damping CV");
        configInput(REVERB_DECAY_CV_INPUT, "Reverb Decay CV");

        configOutput(LEFT_AUDIO_OUTPUT, "Left Audio");
        configOutput(RIGHT_AUDIO_OUTPUT, "Right Audio");
        configOutput(CHAOS_CV_OUTPUT, "Chaos CV");

        configLight(DELAY_CHAOS_LIGHT, "Delay Chaos");
        configLight(GRAIN_CHAOS_LIGHT, "Grain Chaos");
        configLight(REVERB_CHAOS_LIGHT, "Reverb Chaos");
        configLight(CHAOS_SHAPE_LIGHT, "Chaos Shape");

        // Initialize buffers for all polyphonic channels
        for (int c = 0; c < MAX_POLY; c++) {
            for (int i = 0; i < DELAY_BUFFER_SIZE; i++) {
                leftDelayBuffer[c][i] = 0.0f;
                rightDelayBuffer[c][i] = 0.0f;
            }
            delayWriteIndex[c] = 0;
        }
    }
    
    void onReset() override {
        for (int c = 0; c < MAX_POLY; c++) {
            chaosGen[c].reset();
            leftGrainProcessor[c].reset();
            rightGrainProcessor[c].reset();
            leftReverbProcessor[c].reset();
            rightReverbProcessor[c].reset();
            for (int i = 0; i < DELAY_BUFFER_SIZE; i++) {
                leftDelayBuffer[c][i] = 0.0f;
                rightDelayBuffer[c][i] = 0.0f;
            }
            delayWriteIndex[c] = 0;
        }
    }

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "panelTheme", json_integer(panelTheme));
        json_object_set_new(rootJ, "panelContrast", json_real(panelContrast));
        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        json_t* themeJ = json_object_get(rootJ, "panelTheme");
        if (themeJ) {
            panelTheme = json_integer_value(themeJ);
        }
        json_t* contrastJ = json_object_get(rootJ, "panelContrast");
        if (contrastJ) {
            panelContrast = json_real_value(contrastJ);
        }
    }
    
    void process(const ProcessArgs& args) override {
        // Defensive checks
        if (args.sampleRate <= 0) return;
        if (!std::isfinite(args.sampleTime)) return;

        // Get polyphonic channel count
        int leftChannels = inputs[LEFT_AUDIO_INPUT].getChannels();
        int rightChannels = inputs[RIGHT_AUDIO_INPUT].getChannels();
        int channels = std::max({1, leftChannels, rightChannels});

        // Set output channels
        outputs[LEFT_AUDIO_OUTPUT].setChannels(channels);
        outputs[RIGHT_AUDIO_OUTPUT].setChannels(channels);
        outputs[CHAOS_CV_OUTPUT].setChannels(channels);

        delayChaosMod = params[DELAY_CHAOS_PARAM].getValue() > 0.5f;
        grainChaosMod = params[GRAIN_CHAOS_PARAM].getValue() > 0.5f;
        reverbChaosMod = params[REVERB_CHAOS_PARAM].getValue() > 0.5f;

        // Set lights (monophonic)
        lights[DELAY_CHAOS_LIGHT].setBrightness(delayChaosMod ? 1.0f : 0.0f);
        lights[GRAIN_CHAOS_LIGHT].setBrightness(grainChaosMod ? 1.0f : 0.0f);
        lights[REVERB_CHAOS_LIGHT].setBrightness(reverbChaosMod ? 1.0f : 0.0f);
        lights[CHAOS_SHAPE_LIGHT].setBrightness(params[CHAOS_SHAPE_PARAM].getValue() > 0.5f ? 1.0f : 0.0f);

        // Process each polyphonic channel
        for (int c = 0; c < channels; c++) {
            float chaosRateParam = params[CHAOS_RATE_PARAM].getValue();
            bool chaosStep = params[CHAOS_SHAPE_PARAM].getValue() > 0.5f;
            float chaosRate;

            if (chaosStep) {
                // Shape ON: 1.0-10.0 range
                chaosRate = 1.0f + chaosRateParam * 9.0f;
            } else {
                // Shape OFF: 0.01-1.0 range
                chaosRate = 0.01f + chaosRateParam * 0.99f;
            }
            float chaosAmount = params[CHAOS_AMOUNT_PARAM].getValue();
            float chaosRaw = chaosGen[c].process(chaosRate) * chaosAmount;

            float chaosOutput;
            if (chaosStep) {
                // Use chaos rate to control step update frequency per channel
                static float lastStep[MAX_POLY] = {};
                static float stepPhase[MAX_POLY] = {};
                float stepRate = chaosRate * 10.0f; // Scale rate for step frequency
                stepPhase[c] += stepRate / args.sampleRate;
                if (stepPhase[c] >= 1.0f) {
                    lastStep[c] = chaosRaw;
                    stepPhase[c] = 0.0f;
                }
                chaosOutput = lastStep[c];
            } else {
                chaosOutput = chaosRaw;
            }

            outputs[CHAOS_CV_OUTPUT].setVoltage(chaosOutput * 5.0f, c);

            // Get input voltages for this channel
            float leftInput = (c < leftChannels) ? inputs[LEFT_AUDIO_INPUT].getPolyVoltage(c) : 0.0f;
            float rightInput = 0.0f;
            if (inputs[RIGHT_AUDIO_INPUT].isConnected()) {
                rightInput = (c < rightChannels) ? inputs[RIGHT_AUDIO_INPUT].getPolyVoltage(c) : 0.0f;
            } else {
                rightInput = leftInput;
            }

            // Validate input signals
            if (!std::isfinite(leftInput)) leftInput = 0.0f;
            if (!std::isfinite(rightInput)) rightInput = 0.0f;

            // Get CV inputs (use channel 0 if polyphonic CV not available for this channel)
            auto getCVInput = [](Input& input, int channel) -> float {
                if (!input.isConnected()) return 0.0f;
                int cvChannels = input.getChannels();
                int useChan = (channel < cvChannels) ? channel : 0;
                return input.getPolyVoltage(useChan);
            };

            float delayTimeL = params[DELAY_TIME_L_PARAM].getValue();
            if (inputs[DELAY_TIME_L_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[DELAY_TIME_L_CV_INPUT], c);
                delayTimeL += cv * 0.2f;
                if (c == 0) delayTimeLCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                delayTimeLCvMod = 0.0f;
            }
            if (delayChaosMod) {
                delayTimeL += chaosOutput * 0.1f;
            }
            delayTimeL = clamp(delayTimeL, 0.001f, 2.0f);

            float delayTimeR = params[DELAY_TIME_R_PARAM].getValue();
            if (inputs[DELAY_TIME_R_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[DELAY_TIME_R_CV_INPUT], c);
                delayTimeR += cv * 0.2f;
                if (c == 0) delayTimeRCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                delayTimeRCvMod = 0.0f;
            }
            if (delayChaosMod) {
                delayTimeR += chaosOutput * 0.1f;
            }
            delayTimeR = clamp(delayTimeR, 0.001f, 2.0f);

            float feedback = params[DELAY_FEEDBACK_PARAM].getValue();
            if (inputs[DELAY_FEEDBACK_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[DELAY_FEEDBACK_CV_INPUT], c);
                feedback += cv * 0.1f;
                if (c == 0) delayFeedbackCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                delayFeedbackCvMod = 0.0f;
            }
            if (delayChaosMod) {
                feedback += chaosOutput * 0.1f;
            }
            feedback = clamp(feedback, 0.0f, 0.95f);

            int delaySamplesL = (int)(delayTimeL * args.sampleRate);
            delaySamplesL = clamp(delaySamplesL, 1, DELAY_BUFFER_SIZE - 1);

            int delaySamplesR = (int)(delayTimeR * args.sampleRate);
            delaySamplesR = clamp(delaySamplesR, 1, DELAY_BUFFER_SIZE - 1);

            int readIndexL = (delayWriteIndex[c] - delaySamplesL + DELAY_BUFFER_SIZE) % DELAY_BUFFER_SIZE;
            int readIndexR = (delayWriteIndex[c] - delaySamplesR + DELAY_BUFFER_SIZE) % DELAY_BUFFER_SIZE;

            float leftDelayedSignal = leftDelayBuffer[c][readIndexL];
            float rightDelayedSignal = rightDelayBuffer[c][readIndexR];

            float grainSize = params[GRAIN_SIZE_PARAM].getValue();
            if (inputs[GRAIN_SIZE_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[GRAIN_SIZE_CV_INPUT], c);
                grainSize += cv * 0.1f;
                if (c == 0) grainSizeCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                grainSizeCvMod = 0.0f;
            }
            grainSize = clamp(grainSize, 0.0f, 1.0f);

            float grainDensity = params[GRAIN_DENSITY_PARAM].getValue();
            if (inputs[GRAIN_DENSITY_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[GRAIN_DENSITY_CV_INPUT], c);
                grainDensity += cv * 0.1f;
                if (c == 0) grainDensityCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                grainDensityCvMod = 0.0f;
            }
            grainDensity = clamp(grainDensity, 0.0f, 1.0f);

            float grainPosition = params[GRAIN_POSITION_PARAM].getValue();
            if (inputs[GRAIN_POSITION_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[GRAIN_POSITION_CV_INPUT], c);
                grainPosition += cv * 0.1f;
                if (c == 0) grainPositionCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                grainPositionCvMod = 0.0f;
            }
            grainPosition = clamp(grainPosition, 0.0f, 1.0f);

            float reverbRoomSize = params[REVERB_ROOM_SIZE_PARAM].getValue();
            if (inputs[REVERB_ROOM_SIZE_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[REVERB_ROOM_SIZE_CV_INPUT], c);
                reverbRoomSize += cv * 0.1f;
                if (c == 0) reverbRoomSizeCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                reverbRoomSizeCvMod = 0.0f;
            }
            reverbRoomSize = clamp(reverbRoomSize, 0.0f, 1.0f);

            float reverbDamping = params[REVERB_DAMPING_PARAM].getValue();
            if (inputs[REVERB_DAMPING_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[REVERB_DAMPING_CV_INPUT], c);
                reverbDamping += cv * 0.1f;
                if (c == 0) reverbDampingCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                reverbDampingCvMod = 0.0f;
            }
            reverbDamping = clamp(reverbDamping, 0.0f, 1.0f);

            float reverbDecay = params[REVERB_DECAY_PARAM].getValue();
            if (inputs[REVERB_DECAY_CV_INPUT].isConnected()) {
                float cv = getCVInput(inputs[REVERB_DECAY_CV_INPUT], c);
                reverbDecay += cv * 0.1f;
                if (c == 0) reverbDecayCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else if (c == 0) {
                reverbDecayCvMod = 0.0f;
            }
            reverbDecay = clamp(reverbDecay, 0.0f, 1.0f);

            float leftDelayInput = leftInput + leftDelayedSignal * feedback;
            float rightDelayInput = rightInput + rightDelayedSignal * feedback;

            leftDelayBuffer[c][delayWriteIndex[c]] = leftDelayInput;
            rightDelayBuffer[c][delayWriteIndex[c]] = rightDelayInput;
            delayWriteIndex[c] = (delayWriteIndex[c] + 1) % DELAY_BUFFER_SIZE;

            // True serial chain: each stage feeds the next

            // Stage 1: Delay wet/dry mix
            float delayWetDryMix = params[WET_DRY_PARAM].getValue();
            float leftStage1 = leftInput * (1.0f - delayWetDryMix) + leftDelayedSignal * delayWetDryMix;
            float rightStage1 = rightInput * (1.0f - delayWetDryMix) + rightDelayedSignal * delayWetDryMix;

            // Stage 2: Grain processing on stage 1 output
            float leftGrainOutput = leftGrainProcessor[c].process(leftStage1, grainSize, grainDensity, grainPosition, grainChaosMod, chaosOutput, args.sampleRate);
            float rightGrainOutput = rightGrainProcessor[c].process(rightStage1, grainSize, grainDensity, grainPosition, grainChaosMod, chaosOutput * -1.0f, args.sampleRate);

            float grainWetDryMix = params[GRAIN_WET_DRY_PARAM].getValue();
            float leftStage2 = leftStage1 * (1.0f - grainWetDryMix) + leftGrainOutput * grainWetDryMix;
            float rightStage2 = rightStage1 * (1.0f - grainWetDryMix) + rightGrainOutput * grainWetDryMix;

            // Stage 3: Reverb processing on stage 2 output
            float leftReverbOutput = leftReverbProcessor[c].process(leftStage2, rightStage2, grainDensity, reverbRoomSize, reverbDamping, reverbDecay, true, reverbChaosMod, chaosOutput, args.sampleRate);
            float rightReverbOutput = rightReverbProcessor[c].process(leftStage2, rightStage2, grainDensity, reverbRoomSize, reverbDamping, reverbDecay, false, reverbChaosMod, chaosOutput, args.sampleRate);

            float reverbWetDryMix = params[REVERB_WET_DRY_PARAM].getValue();
            float leftFinal = leftStage2 * (1.0f - reverbWetDryMix) + leftReverbOutput * reverbWetDryMix;
            float rightFinal = rightStage2 * (1.0f - reverbWetDryMix) + rightReverbOutput * reverbWetDryMix;

            // Add reverb feedback to delay input for next frame (creates extended decay)
            float reverbFeedbackAmount = reverbDecay * 0.3f;
            leftDelayBuffer[c][delayWriteIndex[c]] += leftReverbOutput * reverbFeedbackAmount;
            rightDelayBuffer[c][delayWriteIndex[c]] += rightReverbOutput * reverbFeedbackAmount;

            // Final output validation
            if (!std::isfinite(leftFinal)) leftFinal = 0.0f;
            if (!std::isfinite(rightFinal)) rightFinal = 0.0f;

            outputs[LEFT_AUDIO_OUTPUT].setVoltage(leftFinal, c);
            outputs[RIGHT_AUDIO_OUTPUT].setVoltage(rightFinal, c);
        } // End of polyphonic channel loop
    }

    void processBypass(const ProcessArgs& args) override {
        int leftChannels = inputs[LEFT_AUDIO_INPUT].getChannels();
        int rightChannels = inputs[RIGHT_AUDIO_INPUT].getChannels();
        int channels = std::max({1, leftChannels, rightChannels});

        outputs[LEFT_AUDIO_OUTPUT].setChannels(channels);
        outputs[RIGHT_AUDIO_OUTPUT].setChannels(channels);

        for (int c = 0; c < channels; c++) {
            float leftInput = (c < leftChannels) ? inputs[LEFT_AUDIO_INPUT].getPolyVoltage(c) : 0.0f;
            float rightInput = 0.0f;
            if (inputs[RIGHT_AUDIO_INPUT].isConnected()) {
                rightInput = (c < rightChannels) ? inputs[RIGHT_AUDIO_INPUT].getPolyVoltage(c) : 0.0f;
            } else {
                rightInput = leftInput;
            }

            outputs[LEFT_AUDIO_OUTPUT].setVoltage(leftInput, c);
            outputs[RIGHT_AUDIO_OUTPUT].setVoltage(rightInput, c);
        }
    }
};

struct EllenRipleyWidget : ModuleWidget {
    PanelThemeHelper panelThemeHelper;
    StandardBlackKnob26* delayTimeLKnob = nullptr;
    StandardBlackKnob26* delayTimeRKnob = nullptr;
    StandardBlackKnob26* delayFeedbackKnob = nullptr;
    StandardBlackKnob26* grainSizeKnob = nullptr;
    StandardBlackKnob26* grainDensityKnob = nullptr;
    StandardBlackKnob26* grainPositionKnob = nullptr;
    StandardBlackKnob26* reverbRoomSizeKnob = nullptr;
    StandardBlackKnob26* reverbDampingKnob = nullptr;
    StandardBlackKnob26* reverbDecayKnob = nullptr;

    EllenRipleyWidget(EllenRipley* module) {
        setModule(module);
        panelThemeHelper.init(this, "12HP", module ? &module->panelContrast : nullptr);
        
        box.size = Vec(8 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

        addChild(new EnhancedTextLabel(Vec(0, 1), Vec(box.size.x, 20), "Ellen Ripley", 14.f, nvgRGB(255, 200, 0), true));
        addChild(new EnhancedTextLabel(Vec(0, 13), Vec(box.size.x, 20), "MADZINE", 10.f, nvgRGB(255, 200, 0), false));

        addChild(new EnhancedTextLabel(Vec(0, 30), Vec(box.size.x, 15), "DELAY"));

        float delayY = 46;
        float x = 1;

        addChild(new EnhancedTextLabel(Vec(x, delayY), Vec(25, 10), "TIME L"));
        delayTimeLKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, delayY + 22), module, EllenRipley::DELAY_TIME_L_PARAM);
        addParam(delayTimeLKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, delayY + 47), module, EllenRipley::DELAY_TIME_L_CV_INPUT));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, delayY), Vec(25, 10), "TIME R"));
        delayTimeRKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, delayY + 22), module, EllenRipley::DELAY_TIME_R_PARAM);
        addParam(delayTimeRKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, delayY + 47), module, EllenRipley::DELAY_TIME_R_CV_INPUT));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, delayY), Vec(25, 10), "FDBK"));
        delayFeedbackKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, delayY + 22), module, EllenRipley::DELAY_FEEDBACK_PARAM);
        addParam(delayFeedbackKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, delayY + 47), module, EllenRipley::DELAY_FEEDBACK_CV_INPUT));
        x += 30;
        
        addChild(new EnhancedTextLabel(Vec(x, delayY), Vec(25, 10), "C", 8.f, nvgRGB(200, 200, 200), true));
        addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(Vec(x + 12, delayY + 22), module, EllenRipley::DELAY_CHAOS_PARAM, EllenRipley::DELAY_CHAOS_LIGHT));

        addChild(new EnhancedTextLabel(Vec(0, 112), Vec(box.size.x, 15), "GRATCH"));

        float grainY = 128;
        x = 1;

        addChild(new EnhancedTextLabel(Vec(x, grainY), Vec(25, 10), "SIZE"));
        grainSizeKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, grainY + 22), module, EllenRipley::GRAIN_SIZE_PARAM);
        addParam(grainSizeKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, grainY + 47), module, EllenRipley::GRAIN_SIZE_CV_INPUT));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, grainY), Vec(25, 10), "BREAK"));
        grainDensityKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, grainY + 22), module, EllenRipley::GRAIN_DENSITY_PARAM);
        addParam(grainDensityKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, grainY + 47), module, EllenRipley::GRAIN_DENSITY_CV_INPUT));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, grainY), Vec(25, 10), "SHIFT"));
        grainPositionKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, grainY + 22), module, EllenRipley::GRAIN_POSITION_PARAM);
        addParam(grainPositionKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, grainY + 47), module, EllenRipley::GRAIN_POSITION_CV_INPUT));
        x += 30;
        
        addChild(new EnhancedTextLabel(Vec(x, grainY), Vec(25, 10), "C", 8.f, nvgRGB(200, 200, 200), true));
        addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(Vec(x + 12, grainY + 22), module, EllenRipley::GRAIN_CHAOS_PARAM, EllenRipley::GRAIN_CHAOS_LIGHT));

        addChild(new EnhancedTextLabel(Vec(0, 194), Vec(box.size.x, 15), "REVERB"));

        float reverbY = 210;
        x = 1;

        addChild(new EnhancedTextLabel(Vec(x, reverbY), Vec(25, 10), "ROOM"));
        reverbRoomSizeKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, reverbY + 22), module, EllenRipley::REVERB_ROOM_SIZE_PARAM);
        addParam(reverbRoomSizeKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, reverbY + 47), module, EllenRipley::REVERB_ROOM_SIZE_CV_INPUT));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, reverbY), Vec(25, 10), "TONE"));
        reverbDampingKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, reverbY + 22), module, EllenRipley::REVERB_DAMPING_PARAM);
        addParam(reverbDampingKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, reverbY + 47), module, EllenRipley::REVERB_DAMPING_CV_INPUT));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, reverbY), Vec(25, 10), "DECAY"));
        reverbDecayKnob = createParamCentered<StandardBlackKnob26>(Vec(x + 12, reverbY + 22), module, EllenRipley::REVERB_DECAY_PARAM);
        addParam(reverbDecayKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(x + 12, reverbY + 47), module, EllenRipley::REVERB_DECAY_CV_INPUT));
        x += 30;
        
        addChild(new EnhancedTextLabel(Vec(x, reverbY), Vec(25, 10), "C", 8.f, nvgRGB(200, 200, 200), true));
        addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(Vec(x + 12, reverbY + 22), module, EllenRipley::REVERB_CHAOS_PARAM, EllenRipley::REVERB_CHAOS_LIGHT));

        addChild(new EnhancedTextLabel(Vec(0, 276), Vec(box.size.x, 15), "CHAOS"));

        // Chaos shape button next to CHAOS text, above reverb wet/dry
        addChild(new EnhancedTextLabel(Vec(95, 260), Vec(25, 10), "SHAPE"));
        addParam(createLightParamCentered<VCVLightLatch<MediumSimpleLight<WhiteLight>>>(Vec(107, 282), module, EllenRipley::CHAOS_SHAPE_PARAM, EllenRipley::CHAOS_SHAPE_LIGHT));

        float chaosY = 292;
        x = 1;

        addChild(new EnhancedTextLabel(Vec(x, chaosY), Vec(25, 10), "RATE"));
        addParam(createParamCentered<StandardBlackKnob26>(Vec(x + 12, chaosY + 22), module, EllenRipley::CHAOS_RATE_PARAM));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, chaosY), Vec(25, 10), "DELAY"));
        addParam(createParamCentered<StandardBlackKnob26>(Vec(x + 12, chaosY + 22), module, EllenRipley::WET_DRY_PARAM));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, chaosY), Vec(25, 10), "GRATCH"));
        addParam(createParamCentered<StandardBlackKnob26>(Vec(x + 12, chaosY + 22), module, EllenRipley::GRAIN_WET_DRY_PARAM));
        x += 31;

        addChild(new EnhancedTextLabel(Vec(x, chaosY), Vec(25, 10), "REVERB"));
        addParam(createParamCentered<StandardBlackKnob26>(Vec(x + 12, chaosY + 22), module, EllenRipley::REVERB_WET_DRY_PARAM));
        
        addChild(new WhiteBackgroundBox(Vec(0, 330), Vec(box.size.x, 50)));
        
        addInput(createInputCentered<PJ301MPort>(Vec(15, 343), module, EllenRipley::LEFT_AUDIO_INPUT));
        addInput(createInputCentered<PJ301MPort>(Vec(15, 368), module, EllenRipley::RIGHT_AUDIO_INPUT));
        
        addOutput(createOutputCentered<PJ301MPort>(Vec(105, 343), module, EllenRipley::LEFT_AUDIO_OUTPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(105, 368), module, EllenRipley::RIGHT_AUDIO_OUTPUT));
        
        addChild(new EnhancedTextLabel(Vec(35, 335), Vec(30, 10), "CHAOS OUT", 7.f, nvgRGB(255, 133, 133), true));
        addOutput(createOutputCentered<PJ301MPort>(Vec(80, 343), module, EllenRipley::CHAOS_CV_OUTPUT));
        
        addChild(new EnhancedTextLabel(Vec(35, 365), Vec(30, 10), "AMOUNT", 7.f, nvgRGB(255, 133, 133), true));
        addParam(createParamCentered<StandardBlackKnob26>(Vec(80, 368), module, EllenRipley::CHAOS_AMOUNT_PARAM));
    }

    void step() override {
        EllenRipley* module = dynamic_cast<EllenRipley*>(this->module);
        if (module) {
            panelThemeHelper.step(module);

            // 更新 CV 調變顯示
            auto updateKnob = [&](StandardBlackKnob26* knob, int inputId, float cvMod) {
                if (knob) {
                    bool connected = module->inputs[inputId].isConnected();
                    knob->setModulationEnabled(connected);
                    if (connected) knob->setModulation(cvMod);
                }
            };

            updateKnob(delayTimeLKnob, EllenRipley::DELAY_TIME_L_CV_INPUT, module->delayTimeLCvMod);
            updateKnob(delayTimeRKnob, EllenRipley::DELAY_TIME_R_CV_INPUT, module->delayTimeRCvMod);
            updateKnob(delayFeedbackKnob, EllenRipley::DELAY_FEEDBACK_CV_INPUT, module->delayFeedbackCvMod);
            updateKnob(grainSizeKnob, EllenRipley::GRAIN_SIZE_CV_INPUT, module->grainSizeCvMod);
            updateKnob(grainDensityKnob, EllenRipley::GRAIN_DENSITY_CV_INPUT, module->grainDensityCvMod);
            updateKnob(grainPositionKnob, EllenRipley::GRAIN_POSITION_CV_INPUT, module->grainPositionCvMod);
            updateKnob(reverbRoomSizeKnob, EllenRipley::REVERB_ROOM_SIZE_CV_INPUT, module->reverbRoomSizeCvMod);
            updateKnob(reverbDampingKnob, EllenRipley::REVERB_DAMPING_CV_INPUT, module->reverbDampingCvMod);
            updateKnob(reverbDecayKnob, EllenRipley::REVERB_DECAY_CV_INPUT, module->reverbDecayCvMod);
        }
        ModuleWidget::step();
    }

    void appendContextMenu(ui::Menu* menu) override {
        EllenRipley* module = dynamic_cast<EllenRipley*>(this->module);
        if (!module) return;

        addPanelThemeMenu(menu, module);
    }
};

Model* modelEllenRipley = createModel<EllenRipley, EllenRipleyWidget>("EllenRipley");