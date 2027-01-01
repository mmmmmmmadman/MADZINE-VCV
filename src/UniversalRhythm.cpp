#include "plugin.hpp"
#include "widgets/Knobs.hpp"
#include "widgets/PanelTheme.hpp"
#include "WorldRhythm/PatternGenerator.hpp"
#include "WorldRhythm/StyleProfiles.hpp"
#include "WorldRhythm/MinimalDrumSynth.hpp"
#include "WorldRhythm/KotekanEngine.hpp"
#include "WorldRhythm/CrossRhythmEngine.hpp"
#include "WorldRhythm/AsymmetricGroupingEngine.hpp"
#include "WorldRhythm/AmenBreakEngine.hpp"
#include "URVcvPlayback.hpp"
#include "URVcvRegenWorker.hpp"
#include <cmath>
#include <vector>
#include <algorithm>

// ============================================================================
// Universal Rhythm Module - 40HP
// Cross-cultural rhythm generator with integrated synthesis
// 8 voice outputs + mix output
// Per-role Style/Density/Length controls
// Global REST parameter with RestEngine
// ============================================================================

// ============================================================================
// Style names and colors (MUJI-inspired pastel palette)
// ============================================================================

// 2026-12-08: jazz removed (public index 0...8; WorldRhythm tables use
// urvcv::ur_style_internal_index)
static const char* STYLE_NAMES[9] = {
    "W.African", "Afro-Cuban", "Brazilian", "Balkan", "Indian",
    "Gamelan", "Electronic", "Breakbeat", "Techno"
};


// MUJI-inspired palette with better contrast between styles
static const NVGcolor STYLE_COLORS[9] = {
    nvgRGB(255, 120, 100),  // 0: West African - Warm coral
    nvgRGB(100, 200, 255),  // 1: Afro-Cuban - Sky blue
    nvgRGB(255, 200, 80),   // 2: Brazilian - Golden yellow
    nvgRGB(200, 100, 150),  // 3: Balkan - Deep rose
    nvgRGB(255, 150, 200),  // 4: Indian - Pink
    nvgRGB(150, 220, 180),  // 5: Gamelan - Mint green
    nvgRGB(100, 220, 220),  // 6: Electronic - Cyan
    nvgRGB(255, 180, 100),  // 7: Breakbeat - Orange
    nvgRGB(220, 220, 220),  // 8: Techno - Silver gray
};

// ============================================================================
// Custom ParamQuantity for Style with names
// ============================================================================

struct UniversalRhythmStyleParamQuantity : ParamQuantity {
    std::string getDisplayValueString() override {
        int index = static_cast<int>(getValue());
        if (index >= 0 && index < 9) {
            return STYLE_NAMES[index];
        }
        return ParamQuantity::getDisplayValueString();
    }
};



// ============================================================================
// Helper Widgets (MADDY+ style)
// ============================================================================

namespace {
struct URTextLabel : TransparentWidget {
    std::string text;
    float fontSize;
    NVGcolor color;
    bool bold;

    URTextLabel(Vec pos, Vec size, std::string text, float fontSize = 8.f,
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
} // anonymous namespace

// Forward declaration
struct UniversalRhythm;

// Dynamic role title that changes color based on style
struct URDynamicRoleTitle : TransparentWidget {
    UniversalRhythm* module = nullptr;
    int roleIndex = 0;
    std::string text;
    float fontSize;
    bool bold;

    URDynamicRoleTitle(Vec pos, Vec size, std::string text, int roleIndex, float fontSize = 9.f, bool bold = true) {
        box.pos = pos;
        box.size = size;
        this->text = text;
        this->roleIndex = roleIndex;
        this->fontSize = fontSize;
        this->bold = bold;
    }

    void draw(const DrawArgs &args) override;  // Implemented after UniversalRhythm definition
};

// Dynamic style name display (shows current style name below Decay)
struct URStyleNameDisplay : TransparentWidget {
    UniversalRhythm* module = nullptr;
    int roleIndex = 0;
    float fontSize;

    URStyleNameDisplay(Vec pos, Vec size, int roleIndex, float fontSize = 7.f) {
        box.pos = pos;
        box.size = size;
        this->roleIndex = roleIndex;
        this->fontSize = fontSize;
    }

    void draw(const DrawArgs &args) override;  // Implemented after UniversalRhythm definition
};

namespace {
struct URWhiteBackgroundBox : Widget {
    URWhiteBackgroundBox(Vec pos, Vec size) {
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

struct URVerticalLine : Widget {
    URVerticalLine(Vec pos, Vec size) {
        box.pos = pos;
        box.size = size;
    }

    void draw(const DrawArgs &args) override {
        nvgBeginPath(args.vg);
        nvgMoveTo(args.vg, box.size.x / 2.0f, 0);
        nvgLineTo(args.vg, box.size.x / 2.0f, box.size.y);
        nvgStrokeWidth(args.vg, 0.5f);
        nvgStrokeColor(args.vg, nvgRGBA(255, 255, 255, 150));
        nvgStroke(args.vg);
    }
};

struct URHorizontalLine : Widget {
    URHorizontalLine(Vec pos, Vec size) {
        box.pos = pos;
        box.size = size;
    }

    void draw(const DrawArgs &args) override {
        nvgBeginPath(args.vg);
        nvgMoveTo(args.vg, 0, box.size.y / 2.0f);
        nvgLineTo(args.vg, box.size.x, box.size.y / 2.0f);
        nvgStrokeWidth(args.vg, 0.5f);
        nvgStrokeColor(args.vg, nvgRGBA(255, 255, 255, 150));
        nvgStroke(args.vg);
    }
};
} // anonymous namespace

// ============================================================================
// Extended Drum Synth - 8 voices
// ============================================================================

namespace worldrhythm {

class ExtendedDrumSynth {
private:
    MinimalVoice voices[8];
    float sampleRate = 44100.0f;

public:
    void setSampleRate(float sr) {
        sampleRate = sr;
        for (int i = 0; i < 8; i++) {
            voices[i].setSampleRate(sr);
        }
    }

    void setVoiceParams(int voice, SynthMode mode, float freq, float decay, float sweep = 0.f, float bend = 1.f) {
        if (voice < 0 || voice > 7) return;
        voices[voice].setMode(mode);
        voices[voice].setFreq(freq);
        voices[voice].setDecay(decay);
        voices[voice].setSweep(sweep);
        voices[voice].setBend(bend);
    }

    void triggerVoice(int voice, float velocity = 1.0f) {
        if (voice < 0 || voice > 7) return;
        voices[voice].trigger(velocity);
    }

    float processVoice(int voice) {
        if (voice < 0 || voice > 7) return 0.0f;
        return voices[voice].process();
    }
};

// 8-voice style presets
struct ExtendedStylePreset {
    struct VoicePreset {
        SynthMode mode;
        float freq;
        float decay;
        const char* name;
        float sweep = 0.f;
        float bend = 1.f;
    };
    VoicePreset voices[8];
};

// Voice assignments per style (2 voices per role):
// 0-1: Timeline, 2-3: Foundation, 4-5: Groove, 6-7: Lead

const ExtendedStylePreset EXTENDED_PRESETS[10] = {
    // 0: West African
    // Timeline: Bell 3-6kHz, Foundation: 80-150Hz, Groove: 250-400Hz, Lead: high
    {{{SynthMode::SINE, 4500.0f, 60.0f, "Gankogui"},
      {SynthMode::SINE, 3500.0f, 40.0f, "Bell Lo"},
      {SynthMode::SINE, 80.0f, 200.0f, "Dununba"},
      {SynthMode::SINE, 120.0f, 150.0f, "Dunun"},
      {SynthMode::SINE, 250.0f, 80.0f, "Sangban"},
      {SynthMode::SINE, 300.0f, 60.0f, "Kenkeni"},
      {SynthMode::NOISE, 700.0f, 40.0f, "Djembe Slap"},
      {SynthMode::NOISE, 400.0f, 50.0f, "Djembe Tone"}}},

    // 1: Afro-Cuban
    // Timeline: Clave 3-6kHz, Foundation: 80-150Hz, Groove: 250-700Hz, Lead: high
    {{{SynthMode::SINE, 4000.0f, 20.0f, "Clave"},
      {SynthMode::SINE, 2000.0f, 30.0f, "Cowbell"},
      {SynthMode::SINE, 100.0f, 150.0f, "Tumba"},
      {SynthMode::SINE, 150.0f, 120.0f, "Conga Lo"},
      {SynthMode::SINE, 350.0f, 70.0f, "Conga Mid"},
      {SynthMode::SINE, 550.0f, 50.0f, "Quinto"},
      {SynthMode::NOISE, 3000.0f, 40.0f, "Timbales"},
      {SynthMode::NOISE, 5000.0f, 25.0f, "Quinto Slap"}}},

    // 2: Brazilian
    // Timeline: Agogô 3-6kHz, Foundation: Surdo 55-80Hz, Groove: 250-700Hz, Lead: high
    {{{SynthMode::SINE, 4500.0f, 35.0f, "Agogo Hi"},
      {SynthMode::SINE, 3000.0f, 35.0f, "Agogo Lo"},
      {SynthMode::SINE, 55.0f, 250.0f, "Surdo"},
      {SynthMode::SINE, 80.0f, 180.0f, "Surdo 2"},
      {SynthMode::SINE, 400.0f, 40.0f, "Tamborim"},
      {SynthMode::NOISE, 500.0f, 50.0f, "Caixa"},
      {SynthMode::NOISE, 6000.0f, 30.0f, "Ganza"},
      {SynthMode::NOISE, 8000.0f, 20.0f, "Chocalho"}}},

    // 3: Balkan
    // Timeline: Rim 3-6kHz, Foundation: Tapan 90-130Hz, Groove: 250-700Hz, Lead: high
    {{{SynthMode::NOISE, 4000.0f, 25.0f, "Rim"},
      {SynthMode::NOISE, 3500.0f, 15.0f, "Click"},
      {SynthMode::SINE, 90.0f, 180.0f, "Tapan Bass"},
      {SynthMode::SINE, 130.0f, 120.0f, "Tapan Mid"},
      {SynthMode::SINE, 300.0f, 50.0f, "Tarabuka Doum"},
      {SynthMode::SINE, 450.0f, 35.0f, "Tarabuka Tek"},
      {SynthMode::NOISE, 3000.0f, 25.0f, "Tek Hi"},
      {SynthMode::NOISE, 5000.0f, 20.0f, "Ka"}}},

    // 4: Indian
    // Timeline: Manjira 6-12kHz (Air layer), Foundation: Bayan 80-150Hz, Groove: Dayan 250-700Hz
    {{{SynthMode::NOISE, 8000.0f, 150.0f, "Manjira"},
      {SynthMode::NOISE, 6000.0f, 100.0f, "Ghungroo"},
      {SynthMode::SINE, 65.0f, 300.0f, "Baya Ge"},
      {SynthMode::SINE, 90.0f, 200.0f, "Baya Ka"},
      {SynthMode::SINE, 350.0f, 100.0f, "Daya Na"},
      {SynthMode::SINE, 500.0f, 80.0f, "Daya Tin"},
      {SynthMode::NOISE, 1500.0f, 60.0f, "Daya Ti"},
      {SynthMode::NOISE, 2500.0f, 40.0f, "Daya Re"}}},

    // 5: Gamelan
    {{{SynthMode::SINE, 700.0f, 400.0f, "Kenong"},
      {SynthMode::SINE, 600.0f, 350.0f, "Kethuk"},
      {SynthMode::SINE, 90.0f, 800.0f, "Gong"},
      {SynthMode::SINE, 150.0f, 500.0f, "Kempul"},
      {SynthMode::SINE, 800.0f, 200.0f, "Bonang Po"},
      {SynthMode::SINE, 1000.0f, 180.0f, "Bonang Sa"},
      {SynthMode::SINE, 1200.0f, 250.0f, "Gender"},
      {SynthMode::SINE, 1400.0f, 220.0f, "Saron"}}},

    // 6: Jazz
    // Timeline: Ride 3-6kHz (swing pattern), Foundation: Kick 40-80Hz, Groove: Snare 400-700Hz
    {{{SynthMode::NOISE, 4500.0f, 120.0f, "Ride"},
      {SynthMode::NOISE, 2500.0f, 80.0f, "Ride Bell"},
      {SynthMode::SINE, 50.0f, 200.0f, "Kick"},
      {SynthMode::SINE, 80.0f, 150.0f, "Kick Ghost"},
      {SynthMode::NOISE, 500.0f, 100.0f, "Snare"},
      {SynthMode::NOISE, 400.0f, 60.0f, "Snare Ghost"},
      {SynthMode::NOISE, 8000.0f, 35.0f, "HiHat Cl"},
      {SynthMode::NOISE, 6000.0f, 150.0f, "HiHat Op"}}},

    // 7: Electronic
    // Timeline: Hi-hat 6-12kHz, Foundation: 808 Kick 40-80Hz, Groove: Clap 1-3kHz, Lead: variable
    {{{SynthMode::NOISE, 9000.0f, 30.0f, "HiHat"},
      {SynthMode::NOISE, 12000.0f, 20.0f, "HiHat Ac"},
      {SynthMode::SINE, 45.0f, 280.0f, "808 Kick", 120.f, 0.8f},
      {SynthMode::SINE, 60.0f, 200.0f, "Kick 2", 80.f, 1.0f},
      {SynthMode::NOISE, 1500.0f, 70.0f, "Clap"},
      {SynthMode::NOISE, 2500.0f, 50.0f, "Snare"},
      {SynthMode::NOISE, 6000.0f, 150.0f, "Open HH"},
      {SynthMode::SINE, 800.0f, 100.0f, "Perc"}}},

    // 8: Breakbeat
    // Timeline: Hi-hat 6-12kHz, Foundation: Kick 40-80Hz (2-step), Groove: Snare 1-3kHz, Lead: breaks
    {{{SynthMode::NOISE, 8000.0f, 25.0f, "HiHat"},
      {SynthMode::NOISE, 10000.0f, 15.0f, "HiHat Ac"},
      {SynthMode::SINE, 55.0f, 180.0f, "Kick", 140.f, 1.0f},
      {SynthMode::SINE, 70.0f, 120.0f, "Kick Gho", 60.f, 1.2f},
      {SynthMode::NOISE, 2500.0f, 80.0f, "Snare"},
      {SynthMode::NOISE, 2000.0f, 50.0f, "Snare Gh"},
      {SynthMode::NOISE, 4000.0f, 40.0f, "Ghost"},
      {SynthMode::NOISE, 6000.0f, 100.0f, "Open HH"}}},

    // 9: Techno
    // Timeline: Hi-hat 6-12kHz, Foundation: 909 Kick 40-60Hz, Groove: Clap 1-3kHz, Lead: minimal perc
    {{{SynthMode::NOISE, 10000.0f, 20.0f, "HiHat"},
      {SynthMode::NOISE, 12000.0f, 12.0f, "HiHat Ac"},
      {SynthMode::SINE, 42.0f, 250.0f, "909 Kick", 160.f, 1.2f},
      {SynthMode::SINE, 55.0f, 180.0f, "Kick Lay", 100.f, 1.0f},
      {SynthMode::NOISE, 1800.0f, 55.0f, "Clap"},
      {SynthMode::NOISE, 3000.0f, 35.0f, "Rim"},
      {SynthMode::NOISE, 5000.0f, 80.0f, "Open HH"},
      {SynthMode::SINE, 600.0f, 60.0f, "Tom"}}}
};

// Apply preset for specific role (2 voices)
inline void applyRolePreset(ExtendedDrumSynth& synth, int role, int styleIndex) {
    if (styleIndex < 0 || styleIndex > 9) return;
    if (role < 0 || role > 3) return;
    const ExtendedStylePreset& preset = EXTENDED_PRESETS[styleIndex];
    int voiceBase = role * 2;
    synth.setVoiceParams(voiceBase, preset.voices[voiceBase].mode,
                         preset.voices[voiceBase].freq, preset.voices[voiceBase].decay,
                         preset.voices[voiceBase].sweep, preset.voices[voiceBase].bend);
    synth.setVoiceParams(voiceBase + 1, preset.voices[voiceBase + 1].mode,
                         preset.voices[voiceBase + 1].freq, preset.voices[voiceBase + 1].decay,
                         preset.voices[voiceBase + 1].sweep, preset.voices[voiceBase + 1].bend);
}

} // namespace worldrhythm

// ============================================================================
// Pattern storage for 8 voices
// ============================================================================

struct MultiVoicePatterns {
    WorldRhythm::Pattern patterns[8];

    MultiVoicePatterns() {
        for (int i = 0; i < 8; i++) {
            patterns[i] = WorldRhythm::Pattern(16);
        }
    }

    void clear() {
        for (int i = 0; i < 8; i++) {
            patterns[i].clear();
        }
    }
};

// ============================================================================
// Universal Rhythm Module
// ============================================================================

struct UniversalRhythm : Module {
    int panelTheme = madzineDefaultTheme;
    float panelContrast = madzineDefaultContrast; // -1 = Auto (follow VCV)

    enum ParamId {
        // Per-role parameters (4 roles x 5 params: Style, Density, Length, Freq, Decay)
        TIMELINE_STYLE_PARAM,
        TIMELINE_DENSITY_PARAM,
        TIMELINE_LENGTH_PARAM,
        TIMELINE_FREQ_PARAM,
        TIMELINE_DECAY_PARAM,
        FOUNDATION_STYLE_PARAM,
        FOUNDATION_DENSITY_PARAM,
        FOUNDATION_LENGTH_PARAM,
        FOUNDATION_FREQ_PARAM,
        FOUNDATION_DECAY_PARAM,
        GROOVE_STYLE_PARAM,
        GROOVE_DENSITY_PARAM,
        GROOVE_LENGTH_PARAM,
        GROOVE_FREQ_PARAM,
        GROOVE_DECAY_PARAM,
        LEAD_STYLE_PARAM,
        LEAD_DENSITY_PARAM,
        LEAD_LENGTH_PARAM,
        LEAD_FREQ_PARAM,
        LEAD_DECAY_PARAM,
        // Global parameters
        VARIATION_PARAM,
        HUMANIZE_PARAM,     // 2026-12-08 removed (slot kept for saves; not configured, never read)
        SWING_PARAM,
        REST_PARAM,
        // Fill parameter (combined probability + intensity)
        FILL_PARAM,
        // 2026-12-08 removed (slot kept for saves; not configured, never read)
        ARTICULATION_PARAM,
        // Ghost and Accent parameters
        GHOST_PARAM,
        ACCENT_PROB_PARAM,
        // Spread parameter (stereo width)
        SPREAD_PARAM,
        // Buttons
        REGENERATE_PARAM,
        RESET_BUTTON_PARAM,
        // Mix parameters (per-role): 0 = internal synth only, 1 = external only
        TIMELINE_MIX_PARAM,
        FOUNDATION_MIX_PARAM,
        GROOVE_MIX_PARAM,
        LEAD_MIX_PARAM,
        PARAMS_LEN
    };

    enum InputId {
        CLOCK_INPUT,
        RESET_INPUT,
        REGENERATE_INPUT,
        REST_CV_INPUT,  // REST CV input
        FILL_INPUT,     // Fill trigger input
        // Per-role CV inputs (Style, Density, Freq, Decay per role)
        TIMELINE_STYLE_CV_INPUT,
        TIMELINE_DENSITY_CV_INPUT,
        TIMELINE_FREQ_CV_INPUT,
        TIMELINE_DECAY_CV_INPUT,
        FOUNDATION_STYLE_CV_INPUT,
        FOUNDATION_DENSITY_CV_INPUT,
        FOUNDATION_FREQ_CV_INPUT,
        FOUNDATION_DECAY_CV_INPUT,
        GROOVE_STYLE_CV_INPUT,
        GROOVE_DENSITY_CV_INPUT,
        GROOVE_FREQ_CV_INPUT,
        GROOVE_DECAY_CV_INPUT,
        LEAD_STYLE_CV_INPUT,
        LEAD_DENSITY_CV_INPUT,
        LEAD_FREQ_CV_INPUT,
        LEAD_DECAY_CV_INPUT,
        // Audio inputs (2 per role)
        TIMELINE_AUDIO_INPUT_1,
        TIMELINE_AUDIO_INPUT_2,
        FOUNDATION_AUDIO_INPUT_1,
        FOUNDATION_AUDIO_INPUT_2,
        GROOVE_AUDIO_INPUT_1,
        GROOVE_AUDIO_INPUT_2,
        LEAD_AUDIO_INPUT_1,
        LEAD_AUDIO_INPUT_2,
        INPUTS_LEN
    };

    enum OutputId {
        // Audio outputs
        MIX_L_OUTPUT,
        MIX_R_OUTPUT,
        VOICE1_AUDIO_OUTPUT,
        VOICE2_AUDIO_OUTPUT,
        VOICE3_AUDIO_OUTPUT,
        VOICE4_AUDIO_OUTPUT,
        VOICE5_AUDIO_OUTPUT,
        VOICE6_AUDIO_OUTPUT,
        VOICE7_AUDIO_OUTPUT,
        VOICE8_AUDIO_OUTPUT,
        // Gate outputs
        VOICE1_GATE_OUTPUT,
        VOICE2_GATE_OUTPUT,
        VOICE3_GATE_OUTPUT,
        VOICE4_GATE_OUTPUT,
        VOICE5_GATE_OUTPUT,
        VOICE6_GATE_OUTPUT,
        VOICE7_GATE_OUTPUT,
        VOICE8_GATE_OUTPUT,
        // CV outputs (velocity)
        VOICE1_CV_OUTPUT,
        VOICE2_CV_OUTPUT,
        VOICE3_CV_OUTPUT,
        VOICE4_CV_OUTPUT,
        VOICE5_CV_OUTPUT,
        VOICE6_CV_OUTPUT,
        VOICE7_CV_OUTPUT,
        VOICE8_CV_OUTPUT,
        // Accent outputs
        VOICE1_ACCENT_OUTPUT,
        VOICE2_ACCENT_OUTPUT,
        VOICE3_ACCENT_OUTPUT,
        VOICE4_ACCENT_OUTPUT,
        VOICE5_ACCENT_OUTPUT,
        VOICE6_ACCENT_OUTPUT,
        VOICE7_ACCENT_OUTPUT,
        VOICE8_ACCENT_OUTPUT,
        OUTPUTS_LEN
    };

    enum LightId {
        VOICE1_LIGHT,
        VOICE2_LIGHT,
        VOICE3_LIGHT,
        VOICE4_LIGHT,
        VOICE5_LIGHT,
        VOICE6_LIGHT,
        VOICE7_LIGHT,
        VOICE8_LIGHT,
        CLOCK_LIGHT,
        LIGHTS_LEN
    };

    // Engines (2026-12-08: humanize / rest / fill / articulation / llamada removed;
    // rhythm generation and playback follow the AU, see URVcvPlayback.hpp)
    WorldRhythm::PatternGenerator patternGen;
    WorldRhythm::KotekanEngine kotekanEngine;
    WorldRhythm::CrossRhythmEngine crossRhythmEngine;
    WorldRhythm::AsymmetricGroupingEngine asymmetricEngine;
    WorldRhythm::AmenBreakEngine amenBreakEngine;
    worldrhythm::ExtendedDrumSynth drumSynth;
    bool drumSynthSampleRateSet = false;  // per instance (was a function-static shared by all instances)

    // Pattern storage: one bar per voice (base pattern before the phrase overlay)
    MultiVoicePatterns patterns;
    // GROOVE voice 3 (reyong, AU only voice; 2026-12-09): own generator (AU grooveVoice3Generator),
    // internal synth only (no output jack): Mix L/R, GROOVE FREQ / DECAY / MIX apply.
    WorldRhythm::PatternGenerator grooveVoice3Gen;
    WorldRhythm::Pattern grooveVoice3{16};
    worldrhythm::MinimalVoice grooveVoice3Synth;
    float grooveVoice3BaseFreq = 0.0f;
    float grooveVoice3BaseDecay = 0.0f;
    int roleLengths[4] = {16, 16, 16, 16};  // Per-role steps in one bar (1...16)
    int currentSteps[4] = {0, 0, 0, 0};     // Per-role current step (display)
    int currentBar = 0;                     // Current bar in the 4-bar phrase (display)

    // Phrase player (base snapshot, composed snapshot, fill seeds, clock position)
    urvcv::VcvPhrasePlayer player;

    // 2026-12-09 regeneration off the audio thread (AU split, see URVcvRegenWorker.hpp).
    // Audio side: player (play / clock / step keys) and genReader; it only stores parameters
    // into genStore. Worker side (genMutex held): patterns, roleLengths, last*, genPlayer
    // (base / seeds / compose), genState; results go to the audio side through genChannel.
    std::mutex genMutex;
    urvcv::VcvGenStore genStore;
    urvcv::VcvWorkerState genState;
    urvcv::VcvPhrasePlayer genPlayer;
    urvcv::VcvPublished genScratch;
    urvcv::VcvSeqlockChannel<urvcv::VcvPublished> genChannel;
    urvcv::VcvSeqlockReader<urvcv::VcvPublished> genReader;
    int playSel = -1;   // 0 = genReader.live->cur, 1 = ->next, -1 = choose again
    urvcv::VcvTickThread genThread;

    // Cached synth parameters for TUNE/DECAY modification
    float cachedFreqs[8] = {0};
    float cachedDecays[8] = {0};
    float cachedSweeps[8] = {0};
    float cachedBends[8] = {1,1,1,1,1,1,1,1};
    float currentFreqs[8] = {0};  // Actual frequencies after FREQ knob/CV modulation (for Pitch CV output)

    // Triggers and pulses
    dsp::SchmittTrigger clockTrigger;
    dsp::SchmittTrigger resetTrigger;
    dsp::SchmittTrigger resetButtonTrigger;
    dsp::SchmittTrigger regenerateTrigger;
    dsp::SchmittTrigger regenerateButtonTrigger;

    dsp::PulseGenerator gatePulses[8];
    dsp::PulseGenerator accentPulses[8];
    dsp::PulseGenerator clockPulse;

    // Velocity tracking per voice (for CV output)
    float currentVelocities[8] = {0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
    bool currentAccents[8] = {false, false, false, false, false, false, false, false};

    // PPQN setting (1, 2, or 4 pulses per quarter note)
    // 4 PPQN = 16th note clock (default), 2 PPQN = 8th note clock, 1 PPQN = quarter note clock
    int ppqn = 4;

    // Random Exclusive: roles excluded from cmd+R randomization
    // 0=Timeline, 1=Foundation, 2=Groove, 3=Lead
    bool randomExclude[4] = {false, false, false, false};

    // Cache of role params for restoring after randomize (5 params per role)
    float cachedRoleParams[4][5] = {{0}};

    // Change detection (per role)
    int lastStyles[4] = {-1, -1, -1, -1};
    // 2026-12-09 style whose drum sound is applied to each role (AU URSoundCache.style,
    // UniversalRhythmAU.mm URApplySound: compared every block with the stored style, so a
    // patch / preset / undo load that restores lastStyles still re-applies the sound).
    int soundStyles[4] = {-1, -1, -1, -1};
    float lastDensities[4] = {-1.f, -1.f, -1.f, -1.f};
    int lastLengths[4] = {-1, -1, -1, -1};
    // AU UniversalRhythmAU.mm fullGeneratePending: a save without a valid pattern
    // regenerates every role from the restored parameters on the next process().
    bool loadRegenPending = false;
    float lastVariation = -1.0f;
    // FREQ amount (octaves) applied to each voice; index 8 = GROOVE voice 3
    float voiceFreqAmounts[9] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    // Roles with a FREQ / DECAY CV: the sound is updated every kSynthCvInterval samples and a
    // voice that is still ringing moves at most kSynthCvMaxStep octaves per update (the noise
    // band-pass overshoots, or diverges, when its frequency jumps). A hit takes the exact value.
    static constexpr int kSynthCvInterval = 16;
    static constexpr float kSynthCvMaxStep = 0.1f;
    int synthCvCounter = 0;
    float lastRoleDecays[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float lastSwing = 0.5f;

    // CV display modulation values
    // [role][cvType]: 0=Style, 1=Density, 2=Freq, 3=Decay
    float roleCvMod[4][4] = {{0.0f}};
    float restCvMod = 0.0f;

    // External audio VCA envelopes (per voice)
    struct VCAEnvelope {
        float amplitude = 0.0f;
        float decayRate = 0.0f;

        void trigger(float decayTimeMs, float sampleRate, float velocity = 1.0f) {
            amplitude = 1.0f;
            // Velocity affects decay length (same formula as internal synth)
            // vel=1.0 -> 100% decay, vel=0.5 -> 46% decay, vel=0.2 -> 17% decay
            float velScale = 0.1f + 0.9f * std::pow(velocity, 1.5f);
            float actualDecayMs = decayTimeMs * velScale;
            // Convert decay time to decay rate per sample
            decayRate = 1.0f / (actualDecayMs * 0.001f * sampleRate);
        }

        float process() {
            if (amplitude > 0.0f) {
                float current = amplitude;
                amplitude -= decayRate;
                if (amplitude < 0.0f) amplitude = 0.0f;
                return current;
            }
            return 0.0f;
        }

        bool isActive() const {
            return amplitude > 0.001f;
        }
    };

    VCAEnvelope externalVCA[8];  // One VCA per voice for external audio gating
    float currentMix[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // Current mix value per role (0=internal, 1=external)

    // Velocity Envelope for CV output (MADDY+ style AD envelope)
    struct VelocityEnvelope {
        enum Phase { IDLE, ATTACK, DECAY };
        Phase phase = IDLE;
        float output = 0.0f;
        float phaseTime = 0.0f;
        float peakVoltage = 0.0f;  // Set by velocity (0-10V)
        float attackTime = 0.0003f;  // Fixed 0.3ms attack
        float currentDecayTime = 1.0f;
        float curve = -0.95f;  // Fixed curve for percussion-style fast decay

        float applyCurve(float x, float curvature) {
            x = clamp(x, 0.0f, 1.0f);
            if (curvature == 0.0f) return x;
            float k = curvature;
            float abs_x = std::abs(x);
            float denominator = k - 2.0f * k * abs_x + 1.0f;
            if (std::abs(denominator) < 1e-6f) return x;
            return (x - k * x) / denominator;
        }

        void trigger(float decayParam, float sampleRate, float velocity) {
            // decayParam: 0-1 range (converted from UniversalRhythm's 0.2-2.0)
            // velocity: 0-1 range
            peakVoltage = velocity * 8.0f;
            phase = ATTACK;
            phaseTime = 0.0f;

            // Decay time calculation (curve is fixed at -0.8)
            float sqrtDecay = std::pow(decayParam, 0.33f);
            float mappedDecay = rescale(sqrtDecay, 0.0f, 1.0f, 0.0f, 0.8f);
            currentDecayTime = std::pow(10.0f, (mappedDecay - 0.8f) * 5.0f);
            currentDecayTime = std::max(0.01f, currentDecayTime);
        }

        float process(float sampleTime) {
            switch (phase) {
                case IDLE:
                    output = 0.0f;
                    break;

                case ATTACK:
                    phaseTime += sampleTime;
                    if (phaseTime >= attackTime) {
                        phase = DECAY;
                        phaseTime = 0.0f;
                        output = 1.0f;
                    } else {
                        float t = phaseTime / attackTime;
                        output = applyCurve(t, curve);
                    }
                    break;

                case DECAY:
                    phaseTime += sampleTime;
                    if (phaseTime >= currentDecayTime) {
                        output = 0.0f;
                        phase = IDLE;
                        phaseTime = 0.0f;
                    } else {
                        float t = phaseTime / currentDecayTime;
                        output = 1.0f - applyCurve(t, curve);
                    }
                    break;
            }

            output = clamp(output, 0.0f, 1.0f);
            return output * peakVoltage;
        }
    };

    VelocityEnvelope velocityEnv[8];  // One envelope per voice for Velocity CV output

    // ------------------------------------------------------------------
    // 2026-12-08 save migration. A save without "urSaveVersion" in its data is an
    // old save: STYLE 0-5 unchanged, 6 (jazz) -> 0, 7/8/9 -> 6/7/8; LENGTH above 16 -> 16.
    // The raw saved values are read before Rack clamps them to the new ranges.
    // ------------------------------------------------------------------
    bool loadingOldSave = false;

    void fromJson(json_t* rootJ) override {
        json_t* dataJ = json_object_get(rootJ, "data");
        loadingOldSave = !(dataJ && json_object_get(dataJ, "urSaveVersion"));
        Module::fromJson(rootJ);
        loadingOldSave = false;
    }

    void paramsFromJson(json_t* rootJ) override {
        Module::paramsFromJson(rootJ);
        if (!loadingOldSave || !json_is_array(rootJ)) return;
        size_t i;
        json_t* paramJ;
        json_array_foreach(rootJ, i, paramJ) {
            json_t* idJ = json_object_get(paramJ, "id");
            int id = idJ ? (int)json_integer_value(idJ) : (int)i;
            json_t* valueJ = json_object_get(paramJ, "value");
            if (!valueJ || id < 0) continue;
            float raw = (float)json_number_value(valueJ);
            for (int r = 0; r < 4; r++) {
                if (id == TIMELINE_STYLE_PARAM + r * 5) {
                    params[id].setValue((float)urvcv::migrateOldStyle((int)std::round(raw)));
                } else if (id == TIMELINE_LENGTH_PARAM + r * 5) {
                    params[id].setValue(clamp(std::round(raw), (float)UR_MIN_LENGTH, (float)UR_MAX_LENGTH));
                }
            }
        }
    }

    UniversalRhythm() {
        config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);

        // Per-role parameters
        const char* roleNames[4] = {"Timeline", "Foundation", "Groove", "Lead"};
        const float kUrPresetDensity[4] = {0.45f, 0.10f, 0.40f, 0.25f};
        for (int r = 0; r < 4; r++) {
            int baseParam = r * 5;  // STYLE, DENSITY, LENGTH, FREQ, DECAY per role
            configParam<UniversalRhythmStyleParamQuantity>(TIMELINE_STYLE_PARAM + baseParam, 0.0f, 8.0f, 0.0f,
                        std::string(roleNames[r]) + " Style");
            getParamQuantity(TIMELINE_STYLE_PARAM + baseParam)->snapEnabled = true;

            configParam(TIMELINE_DENSITY_PARAM + baseParam, 0.0f, 0.9f,
                        0.0f,  // = AU DENSITY default / reset value (URAUCore.hpp defaultParamValue)
                        std::string(roleNames[r]) + " Density", "%", 0.0f, 100.0f);
            // New-module initial density = AU new preset (URAUCore.hpp kPresetRoleDensity).
            // Model::createModule only constructs the module (no reset afterwards).
            params[TIMELINE_DENSITY_PARAM + baseParam].setValue(kUrPresetDensity[r]);

            // 2026-12-08: LENGTH = one bar cut into N steps (1...16)
            configParam(TIMELINE_LENGTH_PARAM + baseParam, 1.0f, 16.0f, 16.0f,
                        std::string(roleNames[r]) + " Length", " steps/bar");
            getParamQuantity(TIMELINE_LENGTH_PARAM + baseParam)->snapEnabled = true;

            configParam(TIMELINE_FREQ_PARAM + baseParam, -1.0f, 1.0f, 0.0f,
                        std::string(roleNames[r]) + " Freq", " oct");

            configParam(TIMELINE_DECAY_PARAM + baseParam, 0.2f, 2.0f, 1.0f,
                        std::string(roleNames[r]) + " Decay", "x");
        }

        // MIX parameters (per-role): 0 = internal synth, 1 = external input
        for (int r = 0; r < 4; r++) {
            configParam(TIMELINE_MIX_PARAM + r, 0.0f, 1.0f, 0.0f,
                       std::string(roleNames[r]) + " Mix", "%", 0.0f, 100.0f);
        }

        // Global parameters
        configParam(VARIATION_PARAM, 0.0f, 1.0f, 0.0f, "Variation", "%", 0.0f, 100.0f);
        configParam(SWING_PARAM, 0.0f, 1.0f, 0.5f, "Swing", "%", 0.0f, 100.0f);
        configParam(REST_PARAM, 0.0f, 1.0f, 0.0f, "Rest", "%", 0.0f, 100.0f);

        // Fill parameters
        configParam(FILL_PARAM, 0.0f, 1.0f, 0.5f, "Fill", "%", 0.0f, 100.0f);  // = AU phraseFill (global FILL) default 0.5

        // Ghost and Accent parameters
        configParam(GHOST_PARAM, 0.0f, 1.0f, 0.0f, "Ghost Notes", "%", 0.0f, 100.0f);
        configParam(ACCENT_PROB_PARAM, 0.0f, 1.0f, 0.0f, "Accent", "%", 0.0f, 100.0f);
        configParam(SPREAD_PARAM, 0.0f, 1.0f, 1.0f, "Spread", "%", 0.0f, 100.0f);

        // Regenerate button
        configParam(REGENERATE_PARAM, 0.0f, 1.0f, 0.0f, "Regenerate")->randomizeEnabled = false;

        // Reset button
        configParam(RESET_BUTTON_PARAM, 0.0f, 1.0f, 0.0f, "Reset")->randomizeEnabled = false;

        // Mix parameters (per-role: 0=internal synth, 1=external audio)
        // Excluded from Randomize: random MIX can silence the internal drums.
        for (int r = 0; r < 4; r++) {
            configParam(TIMELINE_MIX_PARAM + r, 0.0f, 1.0f, 0.0f, std::string(roleNames[r]) + " Mix (Int/Ext)", "%", 0.0f, 100.0f)->randomizeEnabled = false;
        }

        // Note: TUNE_PARAM and DECAY_PARAM removed - now per-role

        // Inputs
        configInput(CLOCK_INPUT, "Clock");
        configInput(RESET_INPUT, "Reset");
        configInput(REGENERATE_INPUT, "Regenerate");
        configInput(REST_CV_INPUT, "Rest CV");
        // FILL_INPUT: no jack, no function (enum kept for patch compatibility).

        for (int r = 0; r < 4; r++) {
            configInput(TIMELINE_STYLE_CV_INPUT + r * 4, std::string(roleNames[r]) + " Style CV");
            configInput(TIMELINE_DENSITY_CV_INPUT + r * 4, std::string(roleNames[r]) + " Density CV");
            configInput(TIMELINE_FREQ_CV_INPUT + r * 4, std::string(roleNames[r]) + " Freq CV");
            configInput(TIMELINE_DECAY_CV_INPUT + r * 4, std::string(roleNames[r]) + " Decay CV");
        }

        // External audio inputs (2 per role)
        for (int r = 0; r < 4; r++) {
            configInput(TIMELINE_AUDIO_INPUT_1 + r * 2, std::string(roleNames[r]) + " Audio Input 1");
            configInput(TIMELINE_AUDIO_INPUT_2 + r * 2, std::string(roleNames[r]) + " Audio Input 2");
        }

        // Audio inputs (per-role stereo processing)
        for (int r = 0; r < 4; r++) {
            configInput(TIMELINE_AUDIO_INPUT_1 + r * 2, std::string(roleNames[r]) + " Audio Input 1");
            configInput(TIMELINE_AUDIO_INPUT_2 + r * 2, std::string(roleNames[r]) + " Audio Input 2");
        }

        // Outputs
        configOutput(MIX_L_OUTPUT, "Mix L");
        configOutput(MIX_R_OUTPUT, "Mix R");
        const char* voiceLabels[8] = {"Timeline 1", "Timeline 2", "Foundation 1", "Foundation 2",
                                       "Groove 1", "Groove 2", "Lead 1", "Lead 2"};
        for (int i = 0; i < 8; i++) {
            configOutput(VOICE1_AUDIO_OUTPUT + i, std::string(voiceLabels[i]) + " Audio");
            configOutput(VOICE1_GATE_OUTPUT + i, std::string(voiceLabels[i]) + " Gate");
            configOutput(VOICE1_CV_OUTPUT + i, std::string(voiceLabels[i]) + " Pitch CV (1V/Oct, C4=0V)");
            configOutput(VOICE1_ACCENT_OUTPUT + i, std::string(voiceLabels[i]) + " Velocity CV");
        }

        // Initialize
        {
            // Overlay knobs as created (the audio side replaces them, CV included).
            const float ov[5] = {params[VARIATION_PARAM].getValue(), params[REST_PARAM].getValue(),
                                 params[GHOST_PARAM].getValue(), params[ACCENT_PROB_PARAM].getValue(),
                                 params[FILL_PARAM].getValue()};
            genStore.setOverlay(ov);
        }
        regenerateAllPatterns();
        // 2026-12-09 worker thread: regeneration / recompose every 50 ms (AU generateTimerTick).
        genThread.start([this]() { genTick(); });
    }

    ~UniversalRhythm() {
        genThread.stop();   // join before any member the worker uses is destroyed
    }

    void onSampleRateChange() override {
        drumSynth.setSampleRate(APP->engine->getSampleRate());
        grooveVoice3Synth.setSampleRate(APP->engine->getSampleRate());
    }

    void onReset() override {
        resetSteps();
        regenerateAllPatterns();
    }

    // Reset step counters (called by reset input/button)
    void resetSteps() {
        for (int i = 0; i < 4; i++) {
            currentSteps[i] = 0;
        }
        currentBar = 0;
        player.reset();
    }

    // Per-role FREQ / DECAY including CV: the only place these values are calculated for the
    // drum sound (used by the change check and by every update).
    void readRoleModifiers(int role, float& freqAmount, float& decayMult) {
        int baseParam = role * 5;
        freqAmount = params[TIMELINE_FREQ_PARAM + baseParam].getValue();  // -1 to +1 octave
        decayMult = params[TIMELINE_DECAY_PARAM + baseParam].getValue();  // 0.2 to 2.0

        // Apply CV modulation
        if (inputs[TIMELINE_FREQ_CV_INPUT + role * 4].isConnected()) {
            freqAmount += inputs[TIMELINE_FREQ_CV_INPUT + role * 4].getVoltage() * 0.2f;  // ±1V = ±0.2 octave
            freqAmount = clamp(freqAmount, -1.0f, 1.0f);
        }
        if (inputs[TIMELINE_DECAY_CV_INPUT + role * 4].isConnected()) {
            decayMult += inputs[TIMELINE_DECAY_CV_INPUT + role * 4].getVoltage() * 0.18f;  // ±1V = ±0.18
            decayMult = clamp(decayMult, 0.2f, 2.0f);
        }
    }

    bool roleHasSynthCv(int role) {
        return inputs[TIMELINE_FREQ_CV_INPUT + role * 4].isConnected()
            || inputs[TIMELINE_DECAY_CV_INPUT + role * 4].isConnected();
    }

    // Voices of a role: role * 2, role * 2 + 1, and 8 (GROOVE voice 3) for GROOVE.
    static int roleVoiceCount(int role) { return role == 2 ? 3 : 2; }
    static int roleVoiceIndex(int role, int v) { return v == 2 ? 8 : role * 2 + v; }

    // True when a voice is off the given FREQ / DECAY by more than the 0.01 threshold.
    bool roleModifiersChanged(int role, float freqAmount, float decayMult) {
        if (std::abs(decayMult - lastRoleDecays[role]) > 0.01f) return true;
        for (int v = 0; v < roleVoiceCount(role); v++) {
            if (std::abs(freqAmount - voiceFreqAmounts[roleVoiceIndex(role, v)]) > 0.01f) return true;
        }
        return false;
    }

    // Set FREQ / DECAY of one voice. Parameters only: no trigger, phase and envelope go on.
    void applyVoiceModifiers(int voiceIdx, float freqAmount, float decayMult) {
        voiceFreqAmounts[voiceIdx] = freqAmount;
        float freqMult = std::pow(2.0f, freqAmount);
        if (voiceIdx == 8) {
            // GROOVE voice 3 follows the GROOVE FREQ / DECAY like voices 1-2.
            if (grooveVoice3BaseFreq > 0.0f) {
                grooveVoice3Synth.setFreq(grooveVoice3BaseFreq * freqMult);
                grooveVoice3Synth.setDecay(grooveVoice3BaseDecay * decayMult);
            }
            return;
        }
        if (cachedFreqs[voiceIdx] > 0) {
            int role = voiceIdx / 2;
            float newFreq = cachedFreqs[voiceIdx] * freqMult;
            float newDecay = cachedDecays[voiceIdx] * decayMult;
            currentFreqs[voiceIdx] = newFreq;  // Store for Pitch CV output
            // audio side: the style whose sound is applied (lastStyles is worker data)
            int styleIndex = (soundStyles[role] >= 0)
                ? urvcv::ur_style_internal_index(soundStyles[role]) : -1;
            if (styleIndex >= 0 && styleIndex <= 9) {
                const worldrhythm::ExtendedStylePreset& preset = worldrhythm::EXTENDED_PRESETS[styleIndex];
                drumSynth.setVoiceParams(voiceIdx, preset.voices[voiceIdx].mode, newFreq, newDecay,
                                         cachedSweeps[voiceIdx], cachedBends[voiceIdx]);
            }
        }
    }

    // Apply per-role FREQ and DECAY to every voice. Roles with a CV keep the FREQ they are at;
    // updateRoleFromCv moves them.
    void applySynthModifiers() {
        for (int role = 0; role < 4; role++) {
            float freqAmount, decayMult;
            readRoleModifiers(role, freqAmount, decayMult);
            const bool hasCv = roleHasSynthCv(role);
            for (int v = 0; v < roleVoiceCount(role); v++) {
                int voiceIdx = roleVoiceIndex(role, v);
                applyVoiceModifiers(voiceIdx, hasCv ? voiceFreqAmounts[voiceIdx] : freqAmount, decayMult);
            }
            lastRoleDecays[role] = decayMult;
        }
    }

    // Role with a FREQ / DECAY CV, every kSynthCvInterval samples: step towards the value.
    void updateRoleFromCv(int role, float freqAmount, float decayMult) {
        for (int v = 0; v < roleVoiceCount(role); v++) {
            int voiceIdx = roleVoiceIndex(role, v);
            float step = clamp(freqAmount - voiceFreqAmounts[voiceIdx], -kSynthCvMaxStep, kSynthCvMaxStep);
            applyVoiceModifiers(voiceIdx, voiceFreqAmounts[voiceIdx] + step, decayMult);
        }
        lastRoleDecays[role] = decayMult;
    }

    // Right before a hit: the voice takes the exact CV value (the trigger restarts phase,
    // filter and envelope, and latches the decay).
    void syncVoiceToCv(int voiceIdx) {
        int role = (voiceIdx == 8) ? 2 : voiceIdx / 2;
        if (!roleHasSynthCv(role)) return;
        float freqAmount, decayMult;
        readRoleModifiers(role, freqAmount, decayMult);
        applyVoiceModifiers(voiceIdx, freqAmount, decayMult);
    }

    // ------------------------------------------------------------------
    // 2026-12-08: rhythm generation and playback follow the MADZINE AU Bundle
    // Universal Rhythm AU (see URVcvPlayback.hpp for the sources of every rule).
    // Style params hold the public index 0...8 (no jazz); every WorldRhythm table
    // uses ur_style_internal_index().
    // ------------------------------------------------------------------
    urvcv::VcvGenerator makeGenerator() {
        return urvcv::VcvGenerator{patternGen, kotekanEngine, crossRhythmEngine,
                                   asymmetricEngine, amenBreakEngine, patterns.patterns,
                                   &grooveVoice3Gen, &grooveVoice3};
    }

    // Public style index (0...8) including the style CV.
    int readRoleStyle(int role) {
        float styleCV = 0.0f;
        if (inputs[TIMELINE_STYLE_CV_INPUT + role * 4].isConnected()) {
            styleCV = inputs[TIMELINE_STYLE_CV_INPUT + role * 4].getVoltage();
        }
        int styleIndex = static_cast<int>(params[TIMELINE_STYLE_PARAM + role * 5].getValue() + styleCV);
        return clamp(styleIndex, 0, UR_NUM_STYLES - 1);
    }

    // LENGTH = steps in one bar (1...16).
    int readRoleLength(int role) {
        int length = static_cast<int>(std::round(params[TIMELINE_LENGTH_PARAM + role * 5].getValue()));
        return clamp(length, UR_MIN_LENGTH, UR_MAX_LENGTH);
    }

    float timelineStyleSwing() {
        int pub = (lastStyles[0] >= 0) ? lastStyles[0] : 0;
        return WorldRhythm::STYLES[urvcv::ur_style_internal_index(pub)]->swing;
    }

    void cacheRolePreset(int role, int publicStyle) {
        int styleIndex = urvcv::ur_style_internal_index(publicStyle);
        const worldrhythm::ExtendedStylePreset& preset = worldrhythm::EXTENDED_PRESETS[styleIndex];
        int voiceBase = role * 2;
        for (int v = 0; v < 2; v++) {
            cachedFreqs[voiceBase + v] = preset.voices[voiceBase + v].freq;
            cachedDecays[voiceBase + v] = preset.voices[voiceBase + v].decay;
            cachedSweeps[voiceBase + v] = preset.voices[voiceBase + v].sweep;
            cachedBends[voiceBase + v] = preset.voices[voiceBase + v].bend;
        }
        worldrhythm::applyRolePreset(drumSynth, role, styleIndex);
        if (role == 2 && styleIndex >= 0 && styleIndex <= 9) {   // GROOVE voice 3 (AU preset voice 6)
            const urvcv::GrooveVoice3Preset& g3 = urvcv::kGrooveVoice3Presets[styleIndex];
            grooveVoice3BaseFreq = g3.freq;
            grooveVoice3BaseDecay = g3.decay;
            grooveVoice3Synth.setMode(g3.noise ? worldrhythm::SynthMode::NOISE : worldrhythm::SynthMode::SINE);
            grooveVoice3Synth.setFreq(g3.freq);
            grooveVoice3Synth.setDecay(g3.decay);
            grooveVoice3Synth.setSweep(0.0f);
            grooveVoice3Synth.setBend(1.0f);
        }
        soundStyles[role] = publicStyle;
    }

    // AU generateAllInterlocked (module creation / reset / randomize).
    void regenerateAllPatternsInterlocked() {
        int pub[4], internal[4], len[4];
        float dens[4];
        for (int r = 0; r < 4; r++) {
            pub[r] = readRoleStyle(r);
            internal[r] = urvcv::ur_style_internal_index(pub[r]);
            dens[r] = params[TIMELINE_DENSITY_PARAM + r * 5].getValue();
            len[r] = readRoleLength(r);
            player.rescaleKey(r, len[r]);
            roleLengths[r] = len[r];
        }
        makeGenerator().generateAllInterlocked(internal, dens, len);
        for (int r = 0; r < 4; r++) {
            cacheRolePreset(r, pub[r]);
            lastStyles[r] = pub[r];
            lastDensities[r] = dens[r];
            lastLengths[r] = len[r];
        }
        applySynthModifiers();
        genPlayer.buildBase(patterns.patterns, roleLengths, 0xFu, timelineStyleSwing(), &grooveVoice3);
        genPlayer.renewSeeds(true, 0xFu, params[FILL_PARAM].getValue());
        lastSwing = params[SWING_PARAM].getValue();
    }

    // AU regenerateRole (GENERATE button for every role, or one role whose knobs changed).
    // 2026-12-09 worker thread, genMutex held: values come from genStore (what the audio side
    // stored, CV included); the drum sound follows on the audio side (soundStyles).
    void regenerateRolePattern(int role, int pub, float density, int length) {
        pub = clamp(pub, 0, UR_NUM_STYLES - 1);
        density = clamp(density, 0.0f, 0.9f);
        length = clamp(length, UR_MIN_LENGTH, UR_MAX_LENGTH);
        roleLengths[role] = length;

        makeGenerator().regenerateRole(role, urvcv::ur_style_internal_index(pub), density, length);

        lastStyles[role] = pub;
        lastDensities[role] = density;
        lastLengths[role] = length;
        genState.roleGen[role]++;
        genPlayer.buildBase(patterns.patterns, roleLengths, 1u << role, timelineStyleSwing(), &grooveVoice3);
        genPlayer.renewSeeds(false, 1u << role, genStore.overlay[4].load(std::memory_order_relaxed));
    }

    // Creation / reset (UI thread): generate every role, then hand the result to the audio side.
    void regenerateAllPatterns() {
        std::lock_guard<std::mutex> lock(genMutex);
        regenerateAllPatternsInterlocked();
        publishLocked();
    }

    // AU publishLocked (genMutex held): compose the pass the playhead is in and the pass after
    // it (GHOST), publish through the seqlock. The audio side only copies.
    void publishLocked() {
        genState.composedOverlaySerial = genStore.overlaySerial.load(std::memory_order_acquire);
        float ov[5];
        for (int i = 0; i < 5; i++) ov[i] = genStore.overlay[i].load(std::memory_order_relaxed);
        const float bpm = genStore.bpm.load(std::memory_order_relaxed);
        const int cycle = genStore.cycle.load(std::memory_order_relaxed);
        int pub[4];
        for (int r = 0; r < 4; r++) pub[r] = clamp(lastStyles[r], 0, UR_NUM_STYLES - 1);
        urvcv::vcvComposePass(genPlayer, ov, pub, bpm, cycle, &genScratch.cur);
        if (ov[2] > 0.0f) {
            urvcv::vcvComposePass(genPlayer, ov, pub, bpm, cycle + 1, &genScratch.next);
        } else {
            std::memcpy(&genScratch.next, &genScratch.cur, sizeof(urvcv::URPatternSnapshot));
        }
        genScratch.cycle = cycle;
        for (int r = 0; r < 4; r++) {
            genScratch.publicStyle[r] = pub[r];
            genScratch.roleLength[r] = clamp(roleLengths[r], UR_MIN_LENGTH, UR_MAX_LENGTH);
            genScratch.roleGen[r] = genState.roleGen[r];
        }
        genState.publishedTempoClass = urvcv::ur_phrase_tempo_class(bpm);
        genState.ghostCycle = cycle;
        genChannel.publish(genScratch);
    }

    // AU generateChangedRoles (genMutex held): only roles past the VCV thresholds regenerate
    // (style / LENGTH changed, DENSITY moved more than 0.04 or reached 0).
    void generateChangedRolesLocked(uint32_t serial) {
        for (int r = 0; r < 4; r++) {
            const int s = genStore.style[r].load(std::memory_order_relaxed);
            const float d = genStore.density[r].load(std::memory_order_relaxed);
            const int l = genStore.length[r].load(std::memory_order_relaxed);
            if (s < 0 || l < 0) continue;   // audio side has not stored this role yet
            const bool densityBecameZero = (d < 0.01f && lastDensities[r] >= 0.01f);
            const bool densityChanged = std::abs(d - lastDensities[r]) > 0.04f;
            if (s != lastStyles[r] || densityBecameZero || densityChanged || l != lastLengths[r]) {
                regenerateRolePattern(r, s, d, l);
            }
        }
        genState.generatedSerial = serial;
        genState.lastTickSerial = serial;
        publishLocked();
    }

    // AU generateTimerTick, every 50 ms on genThread (never on the audio thread).
    void genTick() {
        const uint32_t serial = genStore.generateSerial.load(std::memory_order_acquire);
        const uint32_t requests = genStore.generateRequests.load(std::memory_order_acquire);
        std::lock_guard<std::mutex> lock(genMutex);
        // GENERATE (button / trigger / save without a pattern): every role regenerates and
        // every fill seed is renewed (VCV GENERATE).
        if (requests != genState.handledRequests) {
            genState.handledRequests = requests;
            for (int r = 0; r < 4; r++) {
                const int s = genStore.style[r].load(std::memory_order_relaxed);
                const int l = genStore.length[r].load(std::memory_order_relaxed);
                if (s < 0 || l < 0) continue;
                regenerateRolePattern(r, s, genStore.density[r].load(std::memory_order_relaxed), l);
            }
            genPlayer.renewSeeds(true, 0u, genStore.overlay[4].load(std::memory_order_relaxed));
            genState.generatedSerial = serial;
            genState.lastTickSerial = serial;
            publishLocked();
            return;
        }
        // Debounce: regenerate once the generation values held still for one tick; while a
        // style / density CV is patched they move continuously, so check every tick (AU
        // generateRampActive). The 0.04 threshold still decides which roles regenerate.
        bool shouldGenerate = false;
        if (serial != genState.generatedSerial) {
            shouldGenerate = (serial == genState.lastTickSerial)
                          || genStore.cvActive.load(std::memory_order_relaxed);
            genState.lastTickSerial = serial;
        }
        if (shouldGenerate) {
            generateChangedRolesLocked(serial);
            return;
        }
        // Overlay knob / tempo class / GHOST loop pass: recompose only.
        const int cycle = genStore.cycle.load(std::memory_order_relaxed);
        const bool cycleChanged = (cycle != genState.ghostCycle)
                               && genStore.overlay[2].load(std::memory_order_relaxed) > 0.0f;
        const int tempoClass = urvcv::ur_phrase_tempo_class(genStore.bpm.load(std::memory_order_relaxed));
        if (genStore.overlaySerial.load(std::memory_order_acquire) != genState.composedOverlaySerial
            || tempoClass != genState.publishedTempoClass || cycleChanged) {
            publishLocked();
        }
    }

    // One hit (replaces the old articulation trigger: no flam / drag / ruff / buzz).
    void fireVoice(int voice, float velocity, bool accent, float decayMult, float sampleRate) {
        if (voice < 0 || voice >= 8) return;
        syncVoiceToCv(voice);
        drumSynth.triggerVoice(voice, velocity);
        gatePulses[voice].trigger(0.001f);
        if (accent) accentPulses[voice].trigger(0.001f);
        currentVelocities[voice] = velocity;
        currentAccents[voice] = accent;
        velocityEnv[voice].trigger((decayMult - 0.2f) / 1.8f, sampleRate, velocity);
        externalVCA[voice].trigger(200.0f * decayMult, sampleRate, velocity);
    }

    void process(const ProcessArgs& args) override {
        // Set sample rate on first process
        if (!drumSynthSampleRateSet) {
            drumSynth.setSampleRate(args.sampleRate);
            grooveVoice3Synth.setSampleRate(args.sampleRate);
            drumSynthSampleRateSet = true;
        }

        // Cache role params for Random Exclusive feature (restore after randomize)
        for (int role = 0; role < 4; role++) {
            int baseParam = role * 5;
            for (int p = 0; p < 5; p++) {
                cachedRoleParams[role][p] = params[TIMELINE_STYLE_PARAM + baseParam + p].getValue();
            }
        }

        // Check each role for parameter changes
        float variation = params[VARIATION_PARAM].getValue();
        float restAmount = params[REST_PARAM].getValue();
        if (inputs[REST_CV_INPUT].isConnected()) {
            float cv = inputs[REST_CV_INPUT].getVoltage();
            restAmount += cv * 0.1f;
            restAmount = clamp(restAmount, 0.0f, 1.0f);
            restCvMod = clamp(cv / 10.0f, -1.0f, 1.0f);
        } else {
            restCvMod = 0.0f;
        }
        // 2026-12-08: VARIATION / REST / GHOST / ACCENT / FILL are playback overlays
        // (ur_compose_phrase); they never regenerate the pattern (AU behaviour).
        bool globalRegenNeeded = false;
        bool genCvActive = false;
        // 2026-12-09: take the worker's latest result (seqlock copy, no lock / allocation).
        if (genReader.pull(genChannel)) {
            for (int r = 0; r < 4; r++) player.rescaleKey(r, genReader.live->roleLength[r]);
            playSel = -1;
        }
        if (loadRegenPending) {
            // AU fullGeneratePending: the worker regenerates every role on its next tick.
            loadRegenPending = false;
            globalRegenNeeded = true;
        }

        // Check per-role FREQ/DECAY changes (don't need full regen, just synth update)
        bool synthUpdateNeeded = false;
        bool synthCvTick = false;
        if (++synthCvCounter >= kSynthCvInterval) {
            synthCvCounter = 0;
            synthCvTick = true;
        }
        for (int r = 0; r < 4; r++) {
            const bool hasCv = roleHasSynthCv(r);
            if (hasCv && !synthCvTick) continue;
            float roleFreq, roleDecay;
            readRoleModifiers(r, roleFreq, roleDecay);
            if (!roleModifiersChanged(r, roleFreq, roleDecay)) continue;
            if (hasCv) {
                updateRoleFromCv(r, roleFreq, roleDecay);
            } else {
                synthUpdateNeeded = true;
            }
        }

        if (regenerateTrigger.process(inputs[REGENERATE_INPUT].getVoltage()) ||
            regenerateButtonTrigger.process(params[REGENERATE_PARAM].getValue())) {
            globalRegenNeeded = true;
        }

        // Update synth params without full regeneration (regeneration is on the worker now)
        if (synthUpdateNeeded) {
            applySynthModifiers();
        }

        for (int r = 0; r < 4; r++) {
            int baseParam = r * 5;

            // Read with CV modulation
            float styleCV = 0.0f;
            if (inputs[TIMELINE_STYLE_CV_INPUT + r * 4].isConnected()) {
                styleCV = inputs[TIMELINE_STYLE_CV_INPUT + r * 4].getVoltage();
                roleCvMod[r][0] = clamp(styleCV / 10.0f, -1.0f, 1.0f);
            } else {
                roleCvMod[r][0] = 0.0f;
            }
            int styleIndex = static_cast<int>(params[TIMELINE_STYLE_PARAM + baseParam].getValue() + styleCV);
            styleIndex = clamp(styleIndex, 0, UR_NUM_STYLES - 1);

            float densityCV = 0.0f;
            if (inputs[TIMELINE_DENSITY_CV_INPUT + r * 4].isConnected()) {
                float cv = inputs[TIMELINE_DENSITY_CV_INPUT + r * 4].getVoltage();
                densityCV = cv * 0.1f;
                roleCvMod[r][1] = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else {
                roleCvMod[r][1] = 0.0f;
            }
            float density = clamp(params[TIMELINE_DENSITY_PARAM + baseParam].getValue() + densityCV, 0.0f, 0.9f);

            // Calculate FREQ and DECAY cvMod values
            if (inputs[TIMELINE_FREQ_CV_INPUT + r * 4].isConnected()) {
                float cv = inputs[TIMELINE_FREQ_CV_INPUT + r * 4].getVoltage();
                roleCvMod[r][2] = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else {
                roleCvMod[r][2] = 0.0f;
            }
            if (inputs[TIMELINE_DECAY_CV_INPUT + r * 4].isConnected()) {
                float cv = inputs[TIMELINE_DECAY_CV_INPUT + r * 4].getVoltage();
                roleCvMod[r][3] = clamp(cv / 10.0f, -1.0f, 1.0f);
            } else {
                roleCvMod[r][3] = 0.0f;
            }

            int length = readRoleLength(r);

            // 2026-12-09 AU split: only store the values (atomics, serial +1 on change); the
            // worker thread decides on its 50 ms tick which roles regenerate (0.04 threshold,
            // density reached 0, style / LENGTH changed). No generation, lock or allocation here.
            genStore.setRole(r, styleIndex, density, length);
            if (inputs[TIMELINE_STYLE_CV_INPUT + r * 4].isConnected() ||
                inputs[TIMELINE_DENSITY_CV_INPUT + r * 4].isConnected()) {
                genCvActive = true;
            }

            // AU URApplySound: the drum sound follows the stored style even when no
            // regeneration happens (patch / preset / undo restore lastStyles).
            if (styleIndex != soundStyles[r]) {
                cacheRolePreset(r, styleIndex);
                applySynthModifiers();
            }
        }

        // GENERATE (also draws a new fill bar plan) runs on the worker: request only.
        genStore.cvActive.store(genCvActive, std::memory_order_relaxed);
        if (globalRegenNeeded) {
            genStore.generateRequests.fetch_add(1, std::memory_order_release);
        }

        // Process reset (input or button)
        bool resetTriggered = resetTrigger.process(inputs[RESET_INPUT].getVoltage()) ||
                              resetButtonTrigger.process(params[RESET_BUTTON_PARAM].getValue());
        if (resetTriggered) {
            resetSteps();
            player.alignResetToRecentClock(args.sampleRate);   // reset just after a clock: that clock = step 0
        }

        // 2026-12-08: FILL_INPUT has no function (the fill is part of the phrase, last bar).

        // ---- Clock: position in the 4-bar phrase (one bar = 4 beats) ----
        player.syncPpqn(ppqn);   // PPQN changed while playing: position stays
        player.tick();
        if (clockTrigger.process(inputs[CLOCK_INPUT].getVoltage())) {
            clockPulse.trigger(0.001f);
            player.clockEdge(ppqn, args.sampleRate);
        }

        double beats = player.beats(ppqn);
        int cycle = 0;
        int bar = 0;
        double barBeatPos = 0.0;
        if (beats >= 0.0) {
            const double phraseBeats = 4.0 * urvcv::kVcvBars;
            double phrasePos = std::fmod(beats, phraseBeats);
            cycle = static_cast<int>(std::floor(beats / phraseBeats));
            bar = clamp(static_cast<int>(phrasePos / 4.0), 0, urvcv::kVcvBars - 1);
            barBeatPos = phrasePos - bar * 4.0;
        }

        // 2026-12-09: compose base -> DEVELOP -> overlay -> fill runs on the worker (AU
        // publishLocked). Audio side: store the overlay values, then copy the published pass
        // the playhead is in (cur, or next = GHOST pass after it) into player.play.
        {
            const float ov[5] = {variation, restAmount,
                                 params[GHOST_PARAM].getValue(),
                                 params[ACCENT_PROB_PARAM].getValue(),
                                 params[FILL_PARAM].getValue()};
            genStore.setOverlay(ov);
            genStore.bpm.store(player.bpm, std::memory_order_relaxed);
            genStore.cycle.store(cycle, std::memory_order_relaxed);
            if (genReader.hasData) {
                const int sel = (cycle == genReader.live->cycle + 1) ? 1 : 0;
                if (sel != playSel) {
                    std::memcpy(&player.play, sel ? &genReader.live->next : &genReader.live->cur,
                                sizeof(urvcv::URPatternSnapshot));
                    playSel = sel;
                }
            }
        }

        if (beats >= 0.0) {
            float swingAmount = params[SWING_PARAM].getValue();
            for (int r = 0; r < 4; r++) {
                int len = clamp(player.lastLen[r], UR_MIN_LENGTH, UR_MAX_LENGTH);
                double stepsPerBeat = len / 4.0;
                int q = urvcv::ur_swung_step(barBeatPos * stepsPerBeat, barBeatPos, stepsPerBeat,
                                             player.bpm, swingAmount);
                q = clamp(q, 0, len - 1);
                long long key = (static_cast<long long>(cycle) * urvcv::kVcvBars + bar) * 64 + q;
                if (key > player.lastKey[r]) {
                    const long long prevKey = player.lastKey[r];
                    player.lastKey[r] = key;
                    float decayMult = params[TIMELINE_DECAY_PARAM + r * 5].getValue();
                    if (inputs[TIMELINE_DECAY_CV_INPUT + r * 4].isConnected()) {
                        decayMult += inputs[TIMELINE_DECAY_CV_INPUT + r * 4].getVoltage() * 0.18f;
                        decayMult = clamp(decayMult, 0.2f, 2.0f);
                    }
                    for (int v = 0; v < 2; v++) {
                        int slot = urvcv::ur_voice_slot(r, v);
                        bool hitAccent = false;   // skipped steps merged in (PPQN 1/2, uneven clock)
                        float vel = player.stepHit(slot, prevKey, key, len, &hitAccent);
                        if (vel > 0.0f) {
                            fireVoice(r * 2 + v, std::min(vel, 1.0f), hitAccent,
                                      decayMult, args.sampleRate);
                        }
                    }
                    // GROOVE voice 3 (AU third GROOVE voice): internal synth only, no jack.
                    if (r == 2) {
                        bool acc3 = false;
                        float vel3 = player.stepHit(urvcv::ur_voice_slot(2, 2), prevKey, key, len, &acc3);
                        if (vel3 > 0.0f) {
                            syncVoiceToCv(8);
                            grooveVoice3Synth.trigger(std::min(vel3, 1.0f));
                        }
                    }
                }
                currentSteps[r] = q;
            }
            currentBar = bar;
        }

        // Process audio with internal/external mix and stereo spread
        float mixL = 0.0f;
        float mixR = 0.0f;

        float spread = params[SPREAD_PARAM].getValue();

        // Role-based stereo panning (based on mixing research)
        // Role indices: 0=Timeline, 1=Foundation, 2=Groove, 3=Lead
        // Pan positions for voice1 and voice2 per role (at spread=1.0)
        // Foundation: both center (low freq rule)
        // Timeline: both slightly right (like hi-hat/clave)
        // Groove: split left/right (like congas/toms)
        // Lead: both left (like bongos, balances Timeline on right)
        const float rolePanV1[4] = { 0.20f,  0.0f, -0.30f, -0.40f};  // Timeline, Foundation, Groove, Lead
        const float rolePanV2[4] = { 0.25f,  0.0f,  0.30f, -0.50f};  // Timeline, Foundation, Groove, Lead

        for (int r = 0; r < 4; r++) {
            int voiceBase = r * 2;
            float mix = params[TIMELINE_MIX_PARAM + r].getValue();  // 0.0 = internal, 1.0 = external
            currentMix[r] = mix;

            // Get pan positions for this role
            float pan1 = rolePanV1[r] * spread;
            float pan2 = rolePanV2[r] * spread;

            // Voice 1 (Primary)
            int v1 = voiceBase;
            float synthAudio1 = drumSynth.processVoice(v1) * 5.0f;

            // Process external audio input 1 with VCA envelope
            float extAudio1 = 0.0f;
            if (inputs[TIMELINE_AUDIO_INPUT_1 + r * 2].isConnected()) {
                float externalSignal = inputs[TIMELINE_AUDIO_INPUT_1 + r * 2].getVoltage();
                float vcaGain = externalVCA[v1].process();
                extAudio1 = externalSignal * vcaGain * currentVelocities[v1];
                if (currentAccents[v1]) {
                    extAudio1 *= 1.5f;  // Accent boost
                }
            }

            // Mix internal synth and external audio based on mix parameter
            float combined1 = synthAudio1 * (1.0f - mix) + extAudio1 * mix;

            outputs[VOICE1_AUDIO_OUTPUT + v1].setVoltage(combined1);

            // Apply stereo panning (linear panning)
            float gainL1 = 0.5f * (1.0f - pan1);
            float gainR1 = 0.5f * (1.0f + pan1);
            mixL += combined1 * gainL1;
            mixR += combined1 * gainR1;

            // Voice 2 (Secondary)
            int v2 = voiceBase + 1;
            float synthAudio2 = drumSynth.processVoice(v2) * 5.0f;

            // Process external audio input 2 with VCA envelope
            float extAudio2 = 0.0f;
            if (inputs[TIMELINE_AUDIO_INPUT_2 + r * 2].isConnected()) {
                float externalSignal = inputs[TIMELINE_AUDIO_INPUT_2 + r * 2].getVoltage();
                float vcaGain = externalVCA[v2].process();
                extAudio2 = externalSignal * vcaGain * currentVelocities[v2];
                if (currentAccents[v2]) {
                    extAudio2 *= 1.5f;  // Accent boost
                }
            }

            // Mix internal synth and external audio based on mix parameter
            float combined2 = synthAudio2 * (1.0f - mix) + extAudio2 * mix;

            outputs[VOICE1_AUDIO_OUTPUT + v2].setVoltage(combined2);

            // Apply stereo panning (linear panning)
            float gainL2 = 0.5f * (1.0f - pan2);
            float gainR2 = 0.5f * (1.0f + pan2);
            mixL += combined2 * gainL2;
            mixR += combined2 * gainR2;

            // GROOVE voice 3: internal synth into Mix L/R only (AU pan 0.2), scaled by the
            // GROOVE MIX like the internal part of voices 1-2 (no external input for it).
            if (r == 2) {
                float synthAudio3 = grooveVoice3Synth.process() * 5.0f * (1.0f - mix);
                float pan3 = urvcv::kGrooveVoice3Pan * spread;
                mixL += synthAudio3 * 0.5f * (1.0f - pan3);
                mixR += synthAudio3 * 0.5f * (1.0f + pan3);
            }
        }

        outputs[MIX_L_OUTPUT].setVoltage(std::tanh(mixL) * 5.0f);
        outputs[MIX_R_OUTPUT].setVoltage(std::tanh(mixR) * 5.0f);

        // Output gates, CV, accents and update lights
        bool clockGate = clockPulse.process(args.sampleTime);
        lights[CLOCK_LIGHT].setBrightness(clockGate ? 1.0f : 0.0f);

        // C4 = 261.63 Hz = 0V (1V/Oct standard)
        const float C4_FREQ = 261.63f;

        for (int i = 0; i < 8; i++) {
            bool gate = gatePulses[i].process(args.sampleTime);

            outputs[VOICE1_GATE_OUTPUT + i].setVoltage(gate ? 10.0f : 0.0f);

            // Pitch CV: 1V/Oct, C4 (261.63Hz) = 0V
            float pitchCV = 0.0f;
            if (currentFreqs[i] > 0) {
                pitchCV = std::log2(currentFreqs[i] / C4_FREQ);
            }
            outputs[VOICE1_CV_OUTPUT + i].setVoltage(pitchCV);

            // Velocity Envelope CV: 0-10V (MADDY+ style AD envelope)
            outputs[VOICE1_ACCENT_OUTPUT + i].setVoltage(velocityEnv[i].process(args.sampleTime));

            lights[VOICE1_LIGHT + i].setBrightness(gate ? 1.0f : 0.0f);
        }
    }

    json_t* dataToJson() override {
        json_t* rootJ = json_object();
        json_object_set_new(rootJ, "panelTheme", json_integer(panelTheme));
        json_object_set_new(rootJ, "panelContrast", json_real(panelContrast));
        json_object_set_new(rootJ, "currentBar", json_integer(currentBar));
        json_object_set_new(rootJ, "ppqn", json_integer(ppqn));
        json_object_set_new(rootJ, "urSaveVersion", json_integer(urvcv::kVcvSaveVersion));
        // 2026-12-09: patterns / last* / seeds are worker data (autosave runs on the UI thread).
        std::lock_guard<std::mutex> genLock(genMutex);
        {
            json_t* seedsJ = json_object();
            json_object_set_new(seedsJ, "version", json_integer(genPlayer.seeds.version));
            json_object_set_new(seedsJ, "global", json_integer(genPlayer.seeds.globalSeed));
            json_object_set_new(seedsJ, "lastFill", json_real(genPlayer.seeds.lastFill));
            json_t* roleJ = json_array();
            json_t* roleFillJ = json_array();
            for (int r = 0; r < 4; r++) {
                json_array_append_new(roleJ, json_integer(genPlayer.seeds.roleSeed[r]));
                json_array_append_new(roleFillJ, json_real(genPlayer.seeds.lastRoleFill[r]));
            }
            json_object_set_new(seedsJ, "role", roleJ);
            json_object_set_new(seedsJ, "lastRoleFill", roleFillJ);
            json_object_set_new(rootJ, "fillSeeds", seedsJ);
        }

        // Save randomExclude settings
        json_t* excludeJ = json_array();
        for (int i = 0; i < 4; i++) {
            json_array_append_new(excludeJ, json_boolean(randomExclude[i]));
        }
        json_object_set_new(rootJ, "randomExclude", excludeJ);

        // Save patterns for undo support
        json_t* patternsJ = json_array();
        for (int i = 0; i < 8; i++) {
            json_t* patternJ = json_object();
            json_object_set_new(patternJ, "length", json_integer(patterns.patterns[i].length));

            json_t* velocitiesJ = json_array();
            for (int j = 0; j < patterns.patterns[i].length; j++) {
                json_array_append_new(velocitiesJ, json_real(patterns.patterns[i].velocities[j]));
            }
            json_object_set_new(patternJ, "velocities", velocitiesJ);

            json_t* accentsJ = json_array();
            for (int j = 0; j < patterns.patterns[i].length; j++) {
                json_array_append_new(accentsJ, json_boolean(patterns.patterns[i].accents[j]));
            }
            json_object_set_new(patternJ, "accents", accentsJ);

            json_array_append_new(patternsJ, patternJ);
        }
        json_object_set_new(rootJ, "patterns", patternsJ);

        // GROOVE voice 3 (2026-12-09; separate key so the 8-pattern block keeps its format)
        {
            json_t* g3J = json_object();
            json_object_set_new(g3J, "length", json_integer(grooveVoice3.length));
            json_t* g3VelJ = json_array();
            json_t* g3AccJ = json_array();
            for (int j = 0; j < grooveVoice3.length; j++) {
                json_array_append_new(g3VelJ, json_real(grooveVoice3.velocities[j]));
                json_array_append_new(g3AccJ, json_boolean(grooveVoice3.accents[j]));
            }
            json_object_set_new(g3J, "velocities", g3VelJ);
            json_object_set_new(g3J, "accents", g3AccJ);
            json_object_set_new(rootJ, "grooveVoice3", g3J);
        }

        // Save change detection state to prevent regeneration on undo
        json_t* lastStylesJ = json_array();
        json_t* lastDensitiesJ = json_array();
        json_t* lastLengthsJ = json_array();
        json_t* roleLengthsJ = json_array();
        for (int i = 0; i < 4; i++) {
            json_array_append_new(lastStylesJ, json_integer(lastStyles[i]));
            json_array_append_new(lastDensitiesJ, json_real(lastDensities[i]));
            json_array_append_new(lastLengthsJ, json_integer(lastLengths[i]));
            json_array_append_new(roleLengthsJ, json_integer(roleLengths[i]));
        }
        json_object_set_new(rootJ, "lastStyles", lastStylesJ);
        json_object_set_new(rootJ, "lastDensities", lastDensitiesJ);
        json_object_set_new(rootJ, "lastLengths", lastLengthsJ);
        json_object_set_new(rootJ, "roleLengths", roleLengthsJ);
        json_object_set_new(rootJ, "lastVariation", json_real(lastVariation));

        return rootJ;
    }

    void dataFromJson(json_t* rootJ) override {
        json_t* themeJ = json_object_get(rootJ, "panelTheme");
        if (themeJ) panelTheme = json_integer_value(themeJ);
        json_t* contrastJ = json_object_get(rootJ, "panelContrast");
        if (contrastJ) {
            panelContrast = json_real_value(contrastJ);
        }
        json_t* barJ = json_object_get(rootJ, "currentBar");
        if (barJ) currentBar = json_is_integer(barJ)
            ? (int)std::max<json_int_t>(0, std::min<json_int_t>(json_integer_value(barJ), urvcv::kVcvBars - 1)) : 0;
        json_t* ppqnJ = json_object_get(rootJ, "ppqn");
        if (ppqnJ) ppqn = json_integer_value(ppqnJ);
        if (ppqn != 1 && ppqn != 2 && ppqn != 4) ppqn = 4;
        const bool oldSave = !json_object_get(rootJ, "urSaveVersion");
        // 2026-12-09: patterns / last* / seeds / GROOVE voice 3 are worker data. Load restores
        // them and publishes without regenerating (AU setFullState); an unusable pattern block
        // asks the worker for a full regeneration (loadRegenPending -> GENERATE request).
        std::lock_guard<std::mutex> genLock(genMutex);

        // Load randomExclude settings
        json_t* excludeJ = json_object_get(rootJ, "randomExclude");
        if (excludeJ && json_is_array(excludeJ)) {
            for (int i = 0; i < 4 && i < (int)json_array_size(excludeJ); i++) {
                randomExclude[i] = json_boolean_value(json_array_get(excludeJ, i));
            }
        }

        // Load patterns for undo support
        // AU ur_snapshot_sanitize / restore (UniversalRhythmAU.mm): an unusable pattern block
        // (missing, not an array, fewer than 8 patterns, an entry that is not an object)
        // is regenerated from the restored parameters; usable fields are clamped.
        json_t* patternsJ = json_object_get(rootJ, "patterns");
        if (!patternsJ || !json_is_array(patternsJ) || json_array_size(patternsJ) < 8) {
            loadRegenPending = true;
        }
        if (patternsJ && json_is_array(patternsJ)) {
            for (int i = 0; i < 8 && i < (int)json_array_size(patternsJ); i++) {
                json_t* patternJ = json_array_get(patternsJ, i);
                if (!patternJ || !json_is_object(patternJ)) {
                    loadRegenPending = true;
                    continue;
                }

                // Length = steps in one bar: missing / not an integer = 16; clamped to 1...16
                // (AU roleLength 1...UR_MAX_LENGTH; saves with length > 16 keep the first
                // 16 cells, the same cells playback already read through roleLengths).
                json_t* lengthJ = json_object_get(patternJ, "length");
                int length = (lengthJ && json_is_integer(lengthJ))
                    ? (int)std::max<json_int_t>(UR_MIN_LENGTH, std::min<json_int_t>(json_integer_value(lengthJ), UR_MAX_LENGTH))
                    : 16;
                patterns.patterns[i] = WorldRhythm::Pattern(length);

                json_t* velocitiesJ = json_object_get(patternJ, "velocities");
                if (velocitiesJ && json_is_array(velocitiesJ)) {
                    for (int j = 0; j < length && j < (int)json_array_size(velocitiesJ); j++) {
                        patterns.patterns[i].velocities[j] = json_real_value(json_array_get(velocitiesJ, j));
                    }
                }

                json_t* accentsJ = json_object_get(patternJ, "accents");
                if (accentsJ && json_is_array(accentsJ)) {
                    for (int j = 0; j < length && j < (int)json_array_size(accentsJ); j++) {
                        patterns.patterns[i].accents[j] = json_boolean_value(json_array_get(accentsJ, j));
                    }
                }

                // Update roleLengths to match loaded patterns
                int role = i / 2;
                if (role < 4) {
                    roleLengths[role] = length;
                }
            }
        }

        // Restore change detection state to prevent regeneration on undo
        // Must be outside the patterns block so it always runs
        json_t* lastStylesJ = json_object_get(rootJ, "lastStyles");
        json_t* lastDensitiesJ = json_object_get(rootJ, "lastDensities");
        json_t* lastLengthsJ = json_object_get(rootJ, "lastLengths");
        json_t* lastVariationJ = json_object_get(rootJ, "lastVariation");

        if (lastStylesJ && json_is_array(lastStylesJ)) {
            for (int i = 0; i < 4 && i < (int)json_array_size(lastStylesJ); i++) {
                // Not an integer = -1 (default: regenerate that role); range -1...1000 before
                // the old-save migration (every old index >= 7 migrates the same way).
                json_t* styleJ = json_array_get(lastStylesJ, i);
                lastStyles[i] = json_is_integer(styleJ)
                    ? (int)std::max<json_int_t>(-1, std::min<json_int_t>(json_integer_value(styleJ), 1000)) : -1;
                if (oldSave && lastStyles[i] >= 0) lastStyles[i] = urvcv::migrateOldStyle(lastStyles[i]);
                if (lastStyles[i] >= UR_NUM_STYLES) lastStyles[i] = UR_NUM_STYLES - 1;
            }
        }
        if (lastDensitiesJ && json_is_array(lastDensitiesJ)) {
            for (int i = 0; i < 4 && i < (int)json_array_size(lastDensitiesJ); i++) {
                lastDensities[i] = json_real_value(json_array_get(lastDensitiesJ, i));
            }
        }
        if (lastLengthsJ && json_is_array(lastLengthsJ)) {
            for (int i = 0; i < 4 && i < (int)json_array_size(lastLengthsJ); i++) {
                // Only 1...16 can match a LENGTH value; anything else (old > 16, wrong type)
                // = -1 (default), which regenerates that role exactly as the raw value did.
                json_t* lenJ = json_array_get(lastLengthsJ, i);
                json_int_t len = json_is_integer(lenJ) ? json_integer_value(lenJ) : -1;
                lastLengths[i] = (len >= UR_MIN_LENGTH && len <= UR_MAX_LENGTH) ? (int)len : -1;
            }
        }
        if (lastVariationJ) {
            lastVariation = json_real_value(lastVariationJ);
        }

        // Restore roleLengths
        json_t* roleLengthsJ = json_object_get(rootJ, "roleLengths");
        if (roleLengthsJ && json_is_array(roleLengthsJ)) {
            for (int i = 0; i < 4 && i < (int)json_array_size(roleLengthsJ); i++) {
                // Not an integer = keep the length taken from the pattern; clamped below.
                json_t* rlJ = json_array_get(roleLengthsJ, i);
                if (json_is_integer(rlJ))
                    roleLengths[i] = (int)std::max<json_int_t>(UR_MIN_LENGTH, std::min<json_int_t>(json_integer_value(rlJ), UR_MAX_LENGTH));
            }
        }
        for (int r = 0; r < 4; r++) {
            roleLengths[r] = clamp(roleLengths[r], UR_MIN_LENGTH, UR_MAX_LENGTH);
            player.lastLen[r] = roleLengths[r];
        }

        // Fill seeds (states without them play seed 0 = the original fixed draw)
        ur_fillseeds_init_vcv();
        json_t* seedsJ = json_object_get(rootJ, "fillSeeds");
        if (seedsJ) {
            urvcv::URFillSeeds s;
            urvcv::ur_fillseeds_init(&s);
            json_t* vJ = json_object_get(seedsJ, "version");
            s.version = vJ ? (uint32_t)json_integer_value(vJ) : 0u;
            json_t* gJ = json_object_get(seedsJ, "global");
            if (gJ) s.globalSeed = (uint32_t)json_integer_value(gJ);
            json_t* lfJ = json_object_get(seedsJ, "lastFill");
            if (lfJ) s.lastFill = (float)json_number_value(lfJ);
            json_t* roleJ = json_object_get(seedsJ, "role");
            json_t* roleFillJ = json_object_get(seedsJ, "lastRoleFill");
            for (int r = 0; r < 4; r++) {
                if (roleJ && r < (int)json_array_size(roleJ))
                    s.roleSeed[r] = (uint32_t)json_integer_value(json_array_get(roleJ, r));
                if (roleFillJ && r < (int)json_array_size(roleFillJ))
                    s.lastRoleFill[r] = (float)json_number_value(json_array_get(roleFillJ, r));
            }
            if (urvcv::ur_fillseeds_sanitize(&s)) genPlayer.seeds = s;
        }

        // GROOVE voice 3: saved key, or (saves before 2026-12-09) generated from the restored
        // GROOVE settings on its own generator (voices 1-2 of every role untouched).
        json_t* g3J = json_object_get(rootJ, "grooveVoice3");
        if (g3J && json_is_object(g3J)) {
            json_t* g3LenJ = json_object_get(g3J, "length");
            int g3Len = (g3LenJ && json_is_integer(g3LenJ))
                ? (int)std::max<json_int_t>(UR_MIN_LENGTH, std::min<json_int_t>(json_integer_value(g3LenJ), UR_MAX_LENGTH))
                : roleLengths[2];
            grooveVoice3 = WorldRhythm::Pattern(g3Len);
            json_t* g3VelJ = json_object_get(g3J, "velocities");
            if (g3VelJ && json_is_array(g3VelJ)) {
                for (int j = 0; j < g3Len && j < (int)json_array_size(g3VelJ); j++)
                    grooveVoice3.velocities[j] = json_real_value(json_array_get(g3VelJ, j));
            }
            json_t* g3AccJ = json_object_get(g3J, "accents");
            if (g3AccJ && json_is_array(g3AccJ)) {
                for (int j = 0; j < g3Len && j < (int)json_array_size(g3AccJ); j++)
                    grooveVoice3.accents[j] = json_boolean_value(json_array_get(g3AccJ, j));
            }
        } else {
            regenerateGrooveVoice3Only();
        }

        // Rebuild the base snapshot from the restored one-bar patterns, hand it to the audio side
        genPlayer.buildBase(patterns.patterns, roleLengths, 0xFu, timelineStyleSwing(), &grooveVoice3);
        publishLocked();
    }

    /// GROOVE voice 3 alone from the current GROOVE settings (old saves without the key).
    void regenerateGrooveVoice3Only() {
        const int pub = (lastStyles[2] >= 0) ? clamp(lastStyles[2], 0, UR_NUM_STYLES - 1) : readRoleStyle(2);
        const int sIdx = urvcv::ur_style_internal_index(pub);
        const int len = clamp(roleLengths[2], UR_MIN_LENGTH, UR_MAX_LENGTH);
        const float d = lastDensities[2];
        if (d < 0.01f) {
            grooveVoice3 = WorldRhythm::Pattern(len);
            return;
        }
        makeGenerator().generateGrooveThirdVoice(2, *WorldRhythm::STYLES[sIdx], sIdx, len, d,
                                                 urvcv::VcvGenerator::kGenerationVariation);
    }

    void ur_fillseeds_init_vcv() {
        urvcv::ur_fillseeds_init(&genPlayer.seeds);
        genPlayer.dirty = true;
    }

    // onRandomize: First let VCV randomize all params, then regenerate patterns.
    // For Random Exclusive roles, save patterns/params before randomization and restore after.
    void onRandomize(const RandomizeEvent& e) override {
        std::lock_guard<std::mutex> genLock(genMutex);   // 2026-12-09: worker data below
        // Save excluded roles' patterns, params, and mix BEFORE randomization
        WorldRhythm::Pattern savedPatterns[8];
        WorldRhythm::Pattern savedGrooveVoice3 = grooveVoice3;
        int savedLastStyles[4];
        float savedLastDensities[4];
        int savedLastLengths[4];
        float savedMix[4];

        for (int role = 0; role < 4; role++) {
            if (randomExclude[role]) {
                savedPatterns[role * 2] = patterns.patterns[role * 2];
                savedPatterns[role * 2 + 1] = patterns.patterns[role * 2 + 1];
                savedLastStyles[role] = lastStyles[role];
                savedLastDensities[role] = lastDensities[role];
                savedLastLengths[role] = lastLengths[role];
                savedMix[role] = params[TIMELINE_MIX_PARAM + role].getValue();
            }
        }

        // Let VCV randomize all params
        Module::onRandomize(e);

        // Restore excluded roles' params from cache (captured before randomization)
        for (int role = 0; role < 4; role++) {
            if (randomExclude[role]) {
                int baseParam = role * 5;
                for (int p = 0; p < 5; p++) {
                    params[TIMELINE_STYLE_PARAM + baseParam + p].setValue(cachedRoleParams[role][p]);
                }
                params[TIMELINE_MIX_PARAM + role].setValue(savedMix[role]);
            }
        }

        // Regenerate patterns with randomized params
        regenerateAllPatternsInterlocked();


        // Restore excluded roles' patterns
        for (int role = 0; role < 4; role++) {
            if (randomExclude[role]) {
                patterns.patterns[role * 2] = savedPatterns[role * 2];
                patterns.patterns[role * 2 + 1] = savedPatterns[role * 2 + 1];
                lastStyles[role] = savedLastStyles[role];
                lastDensities[role] = savedLastDensities[role];
                lastLengths[role] = savedLastLengths[role];
                roleLengths[role] = clamp(savedPatterns[role * 2].length, UR_MIN_LENGTH, UR_MAX_LENGTH);
                if (role == 2) grooveVoice3 = savedGrooveVoice3;
            }
        }
        genPlayer.buildBase(patterns.patterns, roleLengths, 0xFu, timelineStyleSwing(), &grooveVoice3);
        publishLocked();
    }
};

// ============================================================================
// URDynamicRoleTitle::draw implementation (after UniversalRhythm definition)
// ============================================================================

void URDynamicRoleTitle::draw(const DrawArgs &args) {
    NVGcolor color = nvgRGB(255, 255, 255);  // Default white

    if (module) {
        int baseParam = roleIndex * 5;
        float styleValue = module->params[UniversalRhythm::TIMELINE_STYLE_PARAM + baseParam].getValue();
        // v2.3.7: Also read CV input so color updates when CV changes
        if (module->inputs[UniversalRhythm::TIMELINE_STYLE_CV_INPUT + roleIndex * 4].isConnected()) {
            styleValue += module->inputs[UniversalRhythm::TIMELINE_STYLE_CV_INPUT + roleIndex * 4].getVoltage();
        }
        int styleIndex = static_cast<int>(styleValue);
        styleIndex = clamp(styleIndex, 0, UR_NUM_STYLES - 1);
        color = STYLE_COLORS[styleIndex];
    }

    nvgFontSize(args.vg, fontSize);
    nvgFontFaceId(args.vg, APP->window->uiFont->handle);
    nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

    // Draw white outline (1px)
    nvgFillColor(args.vg, nvgRGB(255, 255, 255));
    for (int ix = -1; ix <= 1; ix++) {
        float dx = static_cast<float>(ix);
        for (int iy = -1; iy <= 1; iy++) {
            float dy = static_cast<float>(iy);
            if (dx != 0 || dy != 0) {
                nvgText(args.vg, box.size.x / 2.f + dx, box.size.y / 2.f + dy, text.c_str(), NULL);
            }
        }
    }

    // Draw main text with color
    nvgFillColor(args.vg, color);
    nvgText(args.vg, box.size.x / 2.f, box.size.y / 2.f, text.c_str(), NULL);
}

void URStyleNameDisplay::draw(const DrawArgs &args) {
    NVGcolor color = nvgRGB(255, 255, 255);  // Default white
    const char* styleName = "W.African";  // Default

    if (module) {
        int baseParam = roleIndex * 5;
        float styleValue = module->params[UniversalRhythm::TIMELINE_STYLE_PARAM + baseParam].getValue();
        // v2.3.7: Also read CV input so text updates when CV changes
        if (module->inputs[UniversalRhythm::TIMELINE_STYLE_CV_INPUT + roleIndex * 4].isConnected()) {
            styleValue += module->inputs[UniversalRhythm::TIMELINE_STYLE_CV_INPUT + roleIndex * 4].getVoltage();
        }
        int styleIndex = static_cast<int>(styleValue);
        styleIndex = clamp(styleIndex, 0, UR_NUM_STYLES - 1);
        color = STYLE_COLORS[styleIndex];
        styleName = STYLE_NAMES[styleIndex];
    }

    nvgFontSize(args.vg, fontSize);
    nvgFontFaceId(args.vg, APP->window->uiFont->handle);
    nvgTextAlign(args.vg, NVG_ALIGN_CENTER | NVG_ALIGN_MIDDLE);

    // Draw with slight outline for readability
    nvgFillColor(args.vg, nvgRGBA(0, 0, 0, 100));
    nvgText(args.vg, box.size.x / 2.f + 0.5f, box.size.y / 2.f + 0.5f, styleName, NULL);

    nvgFillColor(args.vg, color);
    nvgText(args.vg, box.size.x / 2.f, box.size.y / 2.f, styleName, NULL);
}

// ============================================================================
// Pattern Display Widget
// ============================================================================

namespace {
struct URPatternDisplay : TransparentWidget {
    UniversalRhythm* module = nullptr;

    void draw(const DrawArgs& args) override {
        nvgBeginPath(args.vg);
        nvgRoundedRect(args.vg, 0, 0, box.size.x, box.size.y, 2.0f);
        nvgFillColor(args.vg, nvgRGB(25, 25, 25));
        nvgFill(args.vg);

        if (!module) return;

        // Safety check: ensure params vector is initialized
        if (module->params.empty()) return;

        float rowHeight = box.size.y / 8.0f;

        // Get colors from each role's style (2 voices per role, secondary is slightly dimmer)
        NVGcolor colors[8];
        for (int role = 0; role < 4; role++) {
            int baseParam = role * 5;
            int paramIdx = UniversalRhythm::TIMELINE_STYLE_PARAM + baseParam;
            // Safety check for param index
            if (paramIdx < 0 || paramIdx >= static_cast<int>(module->params.size())) continue;
            int styleIndex = static_cast<int>(module->params[paramIdx].getValue());
            styleIndex = clamp(styleIndex, 0, UR_NUM_STYLES - 1);
            NVGcolor baseColor = STYLE_COLORS[styleIndex];
            colors[role * 2] = baseColor;  // Primary voice - full color
            // Secondary voice - slightly dimmer
            colors[role * 2 + 1] = nvgRGBA(baseColor.r * 255 * 0.7f, baseColor.g * 255 * 0.7f, baseColor.b * 255 * 0.7f, 200);
        }

        // Draw patterns (each role may have different length)
        // Display order (top to bottom): Lead, Groove, Timeline, Foundation (frequency high to low)
        // Role indices: 0=Timeline, 1=Foundation, 2=Groove, 3=Lead
        // Display row mapping: row 0-1 = Lead(3), row 2-3 = Groove(2), row 4-5 = Timeline(0), row 6-7 = Foundation(1)
        const int displayToRole[4] = {3, 2, 0, 1};  // Lead, Groove, Timeline, Foundation

        for (int displayRow = 0; displayRow < 4; displayRow++) {
            int role = displayToRole[displayRow];
            int length = module->roleLengths[role];

            // Safety check: skip if length is invalid (prevents division by zero and inf)
            if (length <= 0 || length > 64) continue;

            int step = module->currentSteps[role];
            // Clamp step to valid range
            step = clamp(step, 0, length - 1);

            float stepWidth = box.size.x / length;

            // Current step indicator for this role
            int baseParam = role * 5;
            int paramIdx2 = UniversalRhythm::TIMELINE_STYLE_PARAM + baseParam;
            if (paramIdx2 < 0 || paramIdx2 >= static_cast<int>(module->params.size())) continue;
            int styleIndex = static_cast<int>(module->params[paramIdx2].getValue());
            styleIndex = clamp(styleIndex, 0, UR_NUM_STYLES - 1);
            NVGcolor stepColor = STYLE_COLORS[styleIndex];
            nvgBeginPath(args.vg);
            nvgRect(args.vg, step * stepWidth, displayRow * rowHeight * 2, stepWidth, rowHeight * 2);
            nvgFillColor(args.vg, nvgRGBA(stepColor.r * 255, stepColor.g * 255, stepColor.b * 255, 60));
            nvgFill(args.vg);

            // Draw two voices for this role
            for (int voiceIdx = 0; voiceIdx < 2; voiceIdx++) {
                int v = role * 2 + voiceIdx;
                float y = (displayRow * 2 + voiceIdx) * rowHeight + rowHeight / 2.0f;

                // Safety check: ensure pattern is valid
                if (v < 0 || v >= 8) continue;
                // 2026-12-08: show the composed bar that plays (phrase overlay + fill)
                int bar = clamp(module->currentBar, 0, UR_MAX_BARS - 1);
                int slot = urvcv::ur_voice_slot(role, voiceIdx);
                if (slot < 0) continue;
                int patternLength = std::min(length, UR_MAX_STEPS);

                for (int i = 0; i < patternLength; i++) {
                    float vel = module->player.play.velocity[bar][slot][i];
                    if (vel > 0.0f) {
                        vel = std::min(vel, 1.0f);
                        float x = i * stepWidth + stepWidth / 2.0f;
                        float radius = 1.5f + vel * 1.5f;

                        nvgBeginPath(args.vg);
                        nvgCircle(args.vg, x, y, radius);
                        nvgFillColor(args.vg, colors[v]);
                        nvgFill(args.vg);
                    }
                }
            }
        }
    }
};
} // anonymous namespace

// ============================================================================
// Module Widget - 40HP
// ============================================================================

struct UniversalRhythmWidget : ModuleWidget {
    PanelThemeHelper panelThemeHelper;

    // CV display knob pointers
    madzine::widgets::BaseCustomKnob* restKnob = nullptr;
    // [role][cvType]: 0=Style, 1=Density, 2=Freq, 3=Decay
    madzine::widgets::BaseCustomKnob* roleKnobs[4][4] = {{nullptr}};

    UniversalRhythmWidget(UniversalRhythm* module) {
        setModule(module);
        panelThemeHelper.init(this, "40HP", module ? &module->panelContrast : nullptr);

        box.size = Vec(40 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT);

        // Title (MADDY+ style - left aligned with spacing)
        NVGcolor titleColor = nvgRGB(255, 200, 0);
        addChild(new URTextLabel(Vec(27, 1), Vec(box.size.x, 20), "U N I V E R S A L  R H Y T H M", 14.f, titleColor, true));
        addChild(new URTextLabel(Vec(27, 13), Vec(box.size.x, 20), "MADZINE", 10.f, titleColor, false));

        // Pattern display
        {
            URPatternDisplay* display = new URPatternDisplay();
            display->box.pos = Vec(15, 42);
            display->box.size = Vec(box.size.x - 30, 50);
            display->module = module;
            addChild(display);
        }

        // Clock / Reset / Regen inputs (+2px down)
        float ctrlY = 120;  // +2px more
        float ctrlLabelY = 101;  // Labels stay fixed
        float ctrlSpacing = 38;  // More spacing for labels

        // Labels centered over inputs (adjust X position)
        addChild(new URTextLabel(Vec(5, ctrlLabelY), Vec(40, 12), "CLOCK", 8.f, nvgRGB(255, 255, 255), true));
        addInput(createInputCentered<PJ301MPort>(Vec(25, ctrlY + 5), module, UniversalRhythm::CLOCK_INPUT));
        addChild(createLightCentered<SmallLight<YellowLight>>(Vec(37, ctrlY - 2), module, UniversalRhythm::CLOCK_LIGHT));

        // Reset button (where RESET input used to be)
        addChild(new URTextLabel(Vec(5 + ctrlSpacing, ctrlLabelY), Vec(40, 12), "RESET", 8.f, nvgRGB(255, 255, 255), true));
        addParam(createParamCentered<VCVButton>(Vec(25 + ctrlSpacing, ctrlY + 5), module, UniversalRhythm::RESET_BUTTON_PARAM));
        // Reset input moved to right of button
        addInput(createInputCentered<PJ301MPort>(Vec(48 + ctrlSpacing, ctrlY + 5), module, UniversalRhythm::RESET_INPUT));

        addChild(new URTextLabel(Vec(5 + ctrlSpacing * 2 + 10, ctrlLabelY), Vec(40, 12), "REGEN", 8.f, nvgRGB(255, 255, 255), true));
        addParam(createParamCentered<VCVButton>(Vec(25 + ctrlSpacing * 2 + 10, ctrlY + 5), module, UniversalRhythm::REGENERATE_PARAM));
        addInput(createInputCentered<PJ301MPort>(Vec(48 + ctrlSpacing * 2 + 10, ctrlY + 5), module, UniversalRhythm::REGENERATE_INPUT));

        // Global parameters (right side of control row) - shifted right
        float globalX = 175;
        float globalSpacing = 35;
        addChild(new URTextLabel(Vec(globalX - 20, ctrlLabelY), Vec(40, 12), "VARI", 8.f, nvgRGB(255, 255, 255), true));
        addParam(createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(globalX, ctrlY + 5), module, UniversalRhythm::VARIATION_PARAM));

        globalX += globalSpacing;
        // 2026-12-08: GHOST takes former HUMANIZE slot
        addParam(createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(globalX, ctrlY + 5), module, UniversalRhythm::GHOST_PARAM));
        addChild(new URTextLabel(Vec(globalX - 20, ctrlLabelY), Vec(40, 12), "GHOST", 8.f, nvgRGB(255, 255, 255), true));

        globalX += globalSpacing;
        addChild(new URTextLabel(Vec(globalX - 20, ctrlLabelY), Vec(40, 12), "SWING", 8.f, nvgRGB(255, 255, 255), true));
        addParam(createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(globalX, ctrlY + 5), module, UniversalRhythm::SWING_PARAM));

        globalX += globalSpacing;
        addChild(new URTextLabel(Vec(globalX - 20, ctrlLabelY), Vec(40, 12), "REST", 8.f, nvgRGB(255, 255, 255), true));
        restKnob = createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(globalX, ctrlY + 5), module, UniversalRhythm::REST_PARAM);
        addParam(restKnob);
        addInput(createInputCentered<PJ301MPort>(Vec(globalX + 25, ctrlY + 5), module, UniversalRhythm::REST_CV_INPUT));

        // Fill section (REST CV input X + 35)
        float fillX = globalX + 25 + 35;  // REST CV input + 35
        addChild(new URTextLabel(Vec(fillX - 10, ctrlLabelY), Vec(20, 12), "FILL", 8.f, nvgRGB(255, 255, 255), true));
        addParam(createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(fillX, ctrlY + 5), module, UniversalRhythm::FILL_PARAM));
        // 2026-12-08: FILL_INPUT has no function; jack removed from panel (same as AU).
        // Enum entry kept for old patch compatibility; configInput removed.

        // Accent / Spread section (Uses same style as SPREAD: WhiteKnob)
        float artX = fillX + globalSpacing;  // FILL knob + 35 (FILL CV jack removed)
        // 2026-12-08: ACCENT takes former ARTICULATION slot
        addParam(createParamCentered<madzine::widgets::WhiteKnob>(Vec(artX, ctrlY + 5), module, UniversalRhythm::ACCENT_PROB_PARAM));
        addChild(new URTextLabel(Vec(artX - 24, ctrlLabelY), Vec(48, 12), "ACCENT", 8.f, nvgRGB(255, 255, 255), true));

        artX += 43;  // Spacing before SPREAD
        addChild(new URTextLabel(Vec(artX - 15, ctrlLabelY), Vec(30, 12), "SPREAD", 8.f, nvgRGB(255, 255, 255), true));
        addParam(createParamCentered<madzine::widgets::WhiteKnob>(Vec(artX, ctrlY + 5), module, UniversalRhythm::SPREAD_PARAM));

        // Separators (at vertical separator top position Y=151)
        addChild(new URHorizontalLine(Vec(0, 151), Vec(box.size.x, 1)));  // Below global controls

        // ===== Per-Role Section =====
        float roleY = 180;  // +10px more
        // 40HP = 609.6px, divide evenly for 4 roles
        float roleSpacing = 152;  // 609.6 / 4 = ~152
        float roleStartX = 76;    // Center of first role section (152/2)
        float knobVSpacing = 49;  // Vertical spacing between knobs (+4)
        float labelToKnob = 25;   // Distance from label to knob center (+2)

        // Role display order (left to right): Foundation, Timeline, Groove, Lead
        // Role indices: 0=Timeline, 1=Foundation, 2=Groove, 3=Lead
        // UI position mapping: pos 0 = Foundation(1), pos 1 = Timeline(0), pos 2 = Groove(2), pos 3 = Lead(3)
        const int uiToRole[4] = {1, 0, 2, 3};  // Foundation, Timeline, Groove, Lead
        const char* roleNames[4] = {"FOUNDATION", "TIMELINE", "GROOVE", "LEAD"};
        NVGcolor white = nvgRGB(255, 255, 255);

        for (int uiPos = 0; uiPos < 4; uiPos++) {
            int role = uiToRole[uiPos];
            float x = roleStartX + uiPos * roleSpacing;
            int baseParam = role * 5;  // 5 params per role

            // Role name - dynamic color based on style (Y-3 more)
            URDynamicRoleTitle* roleTitle = new URDynamicRoleTitle(Vec(x - 55, roleY - 24), Vec(110, 18), roleNames[uiPos], role, 17.5f, true);
            roleTitle->module = module;
            addChild(roleTitle);

            // Style name display below role title (2x size = 16f, Y-3 more)
            URStyleNameDisplay* styleDisplay = new URStyleNameDisplay(Vec(x - 40, roleY - 9), Vec(80, 14), role, 16.f);
            styleDisplay->module = module;
            addChild(styleDisplay);

            // Left column: STY, DNS, LEN with CV inputs
            float leftCol = x - 45 - 4 - 4;  // X-8 total

            // Style (label above knob) - Y+6
            addChild(new URTextLabel(Vec(leftCol - 14, roleY + 8), Vec(30, 10), "STYLE", 8.f, white, true));
            roleKnobs[role][0] = createParamCentered<madzine::widgets::WhiteKnob>(Vec(leftCol, roleY + 8 + labelToKnob), module,
                     UniversalRhythm::TIMELINE_STYLE_PARAM + baseParam);
            addParam(roleKnobs[role][0]);
            addInput(createInputCentered<PJ301MPort>(Vec(leftCol + 28, roleY + 8 + labelToKnob), module,
                     UniversalRhythm::TIMELINE_STYLE_CV_INPUT + role * 4));

            // Density (label above knob) - Y+3
            addChild(new URTextLabel(Vec(leftCol - 14, roleY + 5 + knobVSpacing), Vec(30, 10), "DENSITY", 8.f, white, true));
            roleKnobs[role][1] = createParamCentered<madzine::widgets::WhiteKnob>(Vec(leftCol, roleY + 5 + knobVSpacing + labelToKnob), module,
                     UniversalRhythm::TIMELINE_DENSITY_PARAM + baseParam);
            addParam(roleKnobs[role][1]);
            addInput(createInputCentered<PJ301MPort>(Vec(leftCol + 28, roleY + 5 + knobVSpacing + labelToKnob), module,
                     UniversalRhythm::TIMELINE_DENSITY_CV_INPUT + role * 4));

            // Length (label above knob)
            addChild(new URTextLabel(Vec(leftCol - 14, roleY + 2 + knobVSpacing * 2), Vec(30, 10), "LENGTH", 8.f, white, true));
            addParam(createParamCentered<madzine::widgets::WhiteKnob>(Vec(leftCol, roleY + 2 + knobVSpacing * 2 + labelToKnob), module,
                     UniversalRhythm::TIMELINE_LENGTH_PARAM + baseParam));

            // Right column: FRQ, DEC with CV inputs
            float rightCol = x + 15;  // X-10 for new CV inputs

            // Freq (label above knob) - Y+6
            addChild(new URTextLabel(Vec(rightCol - 14, roleY + 8), Vec(30, 10), "FREQ", 8.f, white, true));
            roleKnobs[role][2] = createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(rightCol, roleY + 8 + labelToKnob), module,
                     UniversalRhythm::TIMELINE_FREQ_PARAM + baseParam);
            addParam(roleKnobs[role][2]);
            addInput(createInputCentered<PJ301MPort>(Vec(rightCol + 28, roleY + 8 + labelToKnob), module,
                     UniversalRhythm::TIMELINE_FREQ_CV_INPUT + role * 4));

            // Decay (label above knob) - Y+3
            addChild(new URTextLabel(Vec(rightCol - 14, roleY + 5 + knobVSpacing), Vec(30, 10), "DECAY", 8.f, white, true));
            roleKnobs[role][3] = createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(rightCol, roleY + 5 + knobVSpacing + labelToKnob), module,
                     UniversalRhythm::TIMELINE_DECAY_PARAM + baseParam);
            addParam(roleKnobs[role][3]);
            addInput(createInputCentered<PJ301MPort>(Vec(rightCol + 28, roleY + 5 + knobVSpacing + labelToKnob), module,
                     UniversalRhythm::TIMELINE_DECAY_CV_INPUT + role * 4));

            // Row 3 right side: IN1, SPR, IN2 (using same Y as Length row)
            // X coordinates: leftCol + 28 (Density CV), rightCol (Decay), rightCol + 28 (Decay CV)
            float row3LabelY = roleY + 2 + knobVSpacing * 2;
            float row3ElementY = row3LabelY + labelToKnob;

            // EXT IN 1 at leftCol + 28 + 12 position (compensate for leftCol X-8)
            addChild(new URTextLabel(Vec(leftCol + 28 + 12 - 14, row3LabelY), Vec(30, 10), "EXT IN 1", 8.f, white, true));
            addInput(createInputCentered<PJ301MPort>(Vec(leftCol + 28 + 12, row3ElementY), module,
                     UniversalRhythm::TIMELINE_AUDIO_INPUT_1 + role * 2));

            // MIX at rightCol position (same X as Decay knob) - 0=internal, 1=external
            addChild(new URTextLabel(Vec(rightCol - 15, row3LabelY), Vec(30, 10), "MIX", 8.f, white, true));
            addParam(createParamCentered<madzine::widgets::MediumGrayKnob>(Vec(rightCol, row3ElementY), module,
                     UniversalRhythm::TIMELINE_MIX_PARAM + role));

            // EXT IN 2 at rightCol + 28 position (same X as Decay CV input)
            addChild(new URTextLabel(Vec(rightCol + 28 - 14, row3LabelY), Vec(30, 10), "EXT IN 2", 8.f, white, true));
            addInput(createInputCentered<PJ301MPort>(Vec(rightCol + 28, row3ElementY), module,
                     UniversalRhythm::TIMELINE_AUDIO_INPUT_2 + role * 2));
        }

        // Vertical separators between roles
        for (int r = 0; r < 3; r++) {
            float sepX = (r + 1) * roleSpacing;
            addChild(new URVerticalLine(Vec(sepX, 151), Vec(1, 110)));
        }

        // ===== White Output Area at Y=330 (MADDY+ style) =====
        addChild(new URWhiteBackgroundBox(Vec(0, 330), Vec(box.size.x, 50)));

        // Output layout: ~598px total
        // Left labels (40px) + 8 voices x 4 outputs + gaps + MIX
        NVGcolor labelColor = nvgRGB(255, 133, 133);  // MADDY+ pink labels
        float row1Y = 343;
        float row2Y = 368;
        float mixY = (row1Y + row2Y) / 2;  // Centered between two rows (355.5)

        // Left side labels (type indicators) - 40px width
        addChild(new URTextLabel(Vec(3, 337), Vec(18, 15), "Audio", 7.f, labelColor, true));
        addChild(new URTextLabel(Vec(21, 337), Vec(18, 15), "Gate", 7.f, labelColor, true));
        addChild(new URTextLabel(Vec(3, 362), Vec(18, 15), "Freq", 7.f, labelColor, true));
        addChild(new URTextLabel(Vec(21, 362), Vec(18, 15), "Velo", 7.f, labelColor, true));

        // 8 voices: each voice has 4 outputs (AUD, GATE on row1; CV, ACC on row2)
        // Port spacing within voice: 30px (26+4), voice name centered above
        float voiceStartX = 50;  // After label area (40px + margin)
        float portSpacing = 30;  // AUD to GATE, CV to ACC
        float voiceWidth = portSpacing * 2;  // Two ports per row
        float voiceGap = 8 - 2;  // Gap between voices, X-2 as requested

        // Voice display order matches role UI order: Foundation, Timeline, Groove, Lead
        const char* voiceNames[8] = {"FD1", "FD2", "TL1", "TL2", "GR1", "GR2", "LD1", "LD2"};
        // Voice index mapping: UI position to actual voice index
        // Role indices: 0=Timeline, 1=Foundation, 2=Groove, 3=Lead
        // UI order: Foundation(1), Timeline(0), Groove(2), Lead(3)
        const int voiceUIToActual[8] = {2, 3, 0, 1, 4, 5, 6, 7};  // FD1,FD2,TL1,TL2,GR1,GR2,LD1,LD2

        for (int i = 0; i < 8; i++) {
            float voiceX = voiceStartX + i * (voiceWidth + voiceGap);
            int actualVoice = voiceUIToActual[i];  // Map UI position to actual voice index

            // Voice name label (centered above the two ports, same Y as MIX output)
            addChild(new URTextLabel(Vec(voiceX + portSpacing/2 - 10, mixY - 5), Vec(20, 10), voiceNames[i], 7.f, labelColor, true));

            // Row 1: AUD output, GATE output
            addOutput(createOutputCentered<PJ301MPort>(Vec(voiceX, row1Y), module, UniversalRhythm::VOICE1_AUDIO_OUTPUT + actualVoice));
            addOutput(createOutputCentered<PJ301MPort>(Vec(voiceX + portSpacing, row1Y), module, UniversalRhythm::VOICE1_GATE_OUTPUT + actualVoice));

            // Row 2: CV output, ACC output
            addOutput(createOutputCentered<PJ301MPort>(Vec(voiceX, row2Y), module, UniversalRhythm::VOICE1_CV_OUTPUT + actualVoice));
            addOutput(createOutputCentered<PJ301MPort>(Vec(voiceX + portSpacing, row2Y), module, UniversalRhythm::VOICE1_ACCENT_OUTPUT + actualVoice));
        }

        // MIX L/R outputs at the end (vertically stacked)
        float mixOutputX = voiceStartX + 8 * (voiceWidth + voiceGap) + 1;  // Output X position
        float mixLabelCenterX = mixOutputX - 18;  // Label center X (left of outputs)
        // MIX label - box.pos.x = centerX - box.size.x/2 for proper centering
        addChild(new URTextLabel(Vec(mixLabelCenterX - 10, mixY - 5), Vec(20, 10), "MIX", 7.f, labelColor, true));
        // MIX outputs
        addOutput(createOutputCentered<PJ301MPort>(Vec(mixOutputX, row1Y), module, UniversalRhythm::MIX_L_OUTPUT));
        addOutput(createOutputCentered<PJ301MPort>(Vec(mixOutputX, row2Y), module, UniversalRhythm::MIX_R_OUTPUT));
    }

    void step() override {
        UniversalRhythm* module = dynamic_cast<UniversalRhythm*>(this->module);
        if (module) {
            panelThemeHelper.step(module);

            // CV display updates
            auto updateKnob = [&](madzine::widgets::BaseCustomKnob* knob, int inputId, float cvMod) {
                if (knob) {
                    bool connected = module->inputs[inputId].isConnected();
                    knob->setModulationEnabled(connected);
                    if (connected) knob->setModulation(cvMod);
                }
            };

            // REST knob
            updateKnob(restKnob, UniversalRhythm::REST_CV_INPUT, module->restCvMod);

            // Role knobs (4 roles × 4 CVs)
            for (int r = 0; r < 4; r++) {
                updateKnob(roleKnobs[r][0], UniversalRhythm::TIMELINE_STYLE_CV_INPUT + r * 4, module->roleCvMod[r][0]);
                updateKnob(roleKnobs[r][1], UniversalRhythm::TIMELINE_DENSITY_CV_INPUT + r * 4, module->roleCvMod[r][1]);
                updateKnob(roleKnobs[r][2], UniversalRhythm::TIMELINE_FREQ_CV_INPUT + r * 4, module->roleCvMod[r][2]);
                updateKnob(roleKnobs[r][3], UniversalRhythm::TIMELINE_DECAY_CV_INPUT + r * 4, module->roleCvMod[r][3]);
            }
        }
        ModuleWidget::step();
    }

    void appendContextMenu(ui::Menu* menu) override {
        UniversalRhythm* module = dynamic_cast<UniversalRhythm*>(this->module);
        if (!module) return;

        menu->addChild(new MenuSeparator());

        // PPQN selection menu
        menu->addChild(createSubmenuItem("Clock PPQN", "",
            [=](Menu* menu) {
                menu->addChild(createCheckMenuItem("1 PPQN (Quarter note)", "",
                    [=]() { return module->ppqn == 1; },
                    [=]() { module->ppqn = 1; }
                ));
                menu->addChild(createCheckMenuItem("2 PPQN (8th note)", "",
                    [=]() { return module->ppqn == 2; },
                    [=]() { module->ppqn = 2; }
                ));
                menu->addChild(createCheckMenuItem("4 PPQN (16th note)", "",
                    [=]() { return module->ppqn == 4; },
                    [=]() { module->ppqn = 4; }
                ));
            }
        ));

        // Random Exclusive menu - roles excluded from Cmd+R randomization
        // Display order matches panel: Lead, Groove, Timeline, Foundation (top to bottom)
        menu->addChild(createSubmenuItem("Random Exclusive", "",
            [=](Menu* menu) {
                const int displayOrder[4] = {3, 2, 0, 1};  // Lead, Groove, Timeline, Foundation
                const char* roleNames[4] = {"Timeline", "Foundation", "Groove", "Lead"};
                for (int d = 0; d < 4; d++) {
                    int i = displayOrder[d];
                    menu->addChild(createCheckMenuItem(roleNames[i], "",
                        [=]() { return module->randomExclude[i]; },
                        [=]() { module->randomExclude[i] = !module->randomExclude[i]; }
                    ));
                }
            }
        ));

        addPanelThemeMenu(menu, module);
    }
};

Model* modelUniversalRhythm = createModel<UniversalRhythm, UniversalRhythmWidget>("UniversalRhythm");
