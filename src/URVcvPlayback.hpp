#pragma once
// =============================================================================
// URVcvPlayback.hpp - shared by UniversalRhythm.cpp and UniRhythm.cpp (2026-12-08)
//
// Rhythm generation and playback follow the MADZINE AU Bundle "Universal Rhythm" AU:
//   - generation: UniversalRhythm-AU/UniversalRhythmKit/Sources/Core/RhythmEngine.hpp
//     lines 668-1006 (regenerateRole / generateAllInterlocked / Voice2Shadow /
//     applyBreakbeat / applyStyleOverlays), generation variation fixed 0
//     (kGenerationVariation, user ruling 2026-11-30 原 #1; voice 2 no +0.2, 2026-12-01).
//     GROOVE voice 3 (reyong, 2026-12-09): AU generateGrooveThirdVoice, own generator
//     (AU grooveVoice3Generator, 原 #2) so the main generator stream is untouched; stored
//     outside the 8 patterns (VcvGenerator::grooveVoice3), base slot ur_voice_slot(2, 2).
//   - base snapshot: UniversalRhythmCore.cpp fillSnapshotRoles (one bar copied to all bars).
//   - phrase: ur_compose_phrase (URPhraseEngine.hpp) = DEVELOP -> overlay -> event fill.
//   - timing: one bar = 4 beats cut into LENGTH steps (AU StandaloneSequencer
//     roleStepsPerBeat = length / 4), SWING = ur_swung_step, per-role step keys fire once
//     per new step in play order (paper 6.2).
// Style indices: the modules store the public index 0...8 (no jazz); every WorldRhythm
// table (STYLES, interlock config, engines, EXTENDED_PRESETS) gets the internal index from
// ur_style_internal_index (public 6/7/8 -> internal 7/8/9).
// =============================================================================

#include "URPhraseEngine.hpp"
#include "WorldRhythm/PatternGenerator.hpp"
#include "WorldRhythm/StyleProfiles.hpp"
#include "WorldRhythm/KotekanEngine.hpp"
#include "WorldRhythm/CrossRhythmEngine.hpp"
#include "WorldRhythm/AsymmetricGroupingEngine.hpp"
#include "WorldRhythm/AmenBreakEngine.hpp"
#include <cstdint>
#include <cmath>

namespace urvcv {

// Fixed phrase settings (user ruling 2026-12-08: no new knobs).
static constexpr int kVcvBars = 4;                 // BARS = 4
static constexpr float kVcvDevelop = 0.5f;         // DEVELOP = 0.5
static constexpr float kVcvRoleFill[UR_NUM_ROLES] = {0.0f, 0.3f, 0.8f, 1.0f};   // AU role FILL defaults
static constexpr int kVcvSaveVersion = 1;          // "urSaveVersion" JSON key

/// Old VCV save (10 styles incl. jazz at 6) -> new public index 0...8.
inline int migrateOldStyle(int oldIdx) {
    if (oldIdx < 0) return 0;
    if (oldIdx == 6) return 0;          // jazz -> W.African (user ruling 2026-12-08)
    if (oldIdx >= 7) return std::min(oldIdx - 1, UR_NUM_STYLES - 1);
    return oldIdx;
}

// =============================================================================
// Generation (port of the AU RhythmEngine generation part)
// =============================================================================
struct VcvGenerator {
    WorldRhythm::PatternGenerator& generator;
    WorldRhythm::KotekanEngine& kotekanEngine;
    WorldRhythm::CrossRhythmEngine& crossRhythmEngine;
    WorldRhythm::AsymmetricGroupingEngine& asymmetricEngine;
    WorldRhythm::AmenBreakEngine& amenBreakEngine;
    WorldRhythm::Pattern* pats;   // 8 patterns, role r voice v = pats[r * 2 + v]
    // GROOVE voice 3 (AU only voice, 2026-12-09). nullptr = not generated.
    WorldRhythm::PatternGenerator* grooveVoice3Generator = nullptr;   // own draw stream (AU 原 #2)
    WorldRhythm::Pattern* grooveVoice3 = nullptr;

    static constexpr float kGenerationVariation = 0.0f;
    static constexpr float kVcvSecondVoiceScatter = 0.2f;   // drives the VCV stream only

    struct Voice2Shadow {
        bool active = false;
        WorldRhythm::Pattern au{16};
        WorldRhythm::Pattern vcv{16};
    };

    WorldRhythm::Pattern& P(int role, int voice) { return pats[role * 2 + voice]; }

    /// AU vcvPrimary: the generator argument (shadows the member on purpose) is the main
    /// generator, or grooveVoice3Generator for GROOVE voice 3 (AU generateGrooveThirdVoice).
    WorldRhythm::Pattern vcvPrimary(int role, const WorldRhythm::StyleProfile& style, int styleIdx,
                                    int length, float density, float variation,
                                    WorldRhythm::PatternGenerator& generator) {
        using namespace WorldRhythm;
        const Role roleType = static_cast<Role>(role);
        if (role == TIMELINE) return generator.generate(roleType, style, length, density, variation);
        const PatternGenerator::InterlockConfig config = PatternGenerator::getStyleInterlockConfig(styleIdx);
        if (role == FOUNDATION) {
            if (config.avoidFoundationOnTimeline)
                return generator.generateFoundationWithInterlock(style, length, density, variation,
                                                                 P(TIMELINE, 0), config.avoidanceStrength);
            return generator.generateFoundation(style, length, density, variation);
        }
        if (role == GROOVE) {
            if (config.grooveComplementsFoundation)
                return generator.generateGrooveWithComplement(style, length, density, variation,
                                                              P(FOUNDATION, 0), P(TIMELINE, 0), config);
            return generator.generate(roleType, style, length, density, variation);
        }
        if (config.leadAvoidsGroove)
            return generator.generateWithInterlock(roleType, style, length, density * 0.6f, variation, P(GROOVE, 0));
        return generator.generate(roleType, style, length, density * 0.6f, variation);
    }

    void generateSecondVoice(int role, const WorldRhythm::StyleProfile& style, int length, float density2,
                             float variation, Voice2Shadow& s) {
        const WorldRhythm::Role roleType = static_cast<WorldRhythm::Role>(role);
        const WorldRhythm::Pattern& voice1 = P(role, 0);
        WorldRhythm::PatternGenerator auGen = generator;
        s.au = auGen.generateWithInterlock(roleType, style, length, density2, variation, voice1);
        s.vcv = generator.generateWithInterlock(roleType, style, length, density2,
                                                variation + kVcvSecondVoiceScatter, voice1);
        s.active = true;
    }

    void accentSecondVoice(int role, const WorldRhythm::StyleProfile& style, Voice2Shadow& s) {
        const WorldRhythm::Role roleType = static_cast<WorldRhythm::Role>(role);
        if (!s.active) {
            generator.generateAccents(P(role, 1), roleType, style);
            return;
        }
        WorldRhythm::PatternGenerator auGen = generator;
        auGen.generateAccents(P(role, 1), roleType, style);
        generator.generateAccents(s.vcv, roleType, style);
    }

    void applyBreakbeat(int role, const WorldRhythm::StyleProfile& style, int length, float density,
                        float variation, Voice2Shadow& shadow) {
        if (role == 1) {
            P(role, 0) = amenBreakEngine.generateKick(length, density);
            P(role, 1) = amenBreakEngine.generateKick(length, density * 0.7f);
        } else if (role == 2) {
            P(role, 0) = amenBreakEngine.generateSnare(length, density);
            P(role, 1) = amenBreakEngine.generateSnare(length, density * 0.6f);
        } else if (role == 3) {
            float chopIntensity = variation;
            P(role, 0) = amenBreakEngine.generateRandomChop(length, density, chopIntensity);
            P(role, 1) = amenBreakEngine.generateHihat(length, density * 0.8f);
        } else {
            generateSecondVoice(role, style, length, density * 0.5f, variation, shadow);
            P(role, 1) = shadow.au;
        }
    }

    void applyStyleOverlays(int role, int styleIdx, Voice2Shadow& shadow) {
        using namespace WorldRhythm;
        if ((styleIdx == 0 || styleIdx == 1 || styleIdx == 2) && role == 2) {
            CrossRhythmType crType = crossRhythmEngine.getStyleCrossRhythm(styleIdx);
            float crIntensity = crossRhythmEngine.getStyleCrossRhythmIntensity(styleIdx);
            crossRhythmEngine.applyCrossRhythmOverlay(P(role, 0), crType, crIntensity, 0.6f);
            if (shadow.active) {
                CrossRhythmEngine auCross = crossRhythmEngine;
                auCross.applyCrossRhythmOverlay(P(role, 1), crType, crIntensity * 0.7f, 0.4f);
                crossRhythmEngine.applyCrossRhythmOverlay(shadow.vcv, crType, crIntensity * 0.7f, 0.4f);
            } else {
                crossRhythmEngine.applyCrossRhythmOverlay(P(role, 1), crType, crIntensity * 0.7f, 0.4f);
            }
        }
        if (styleIdx == 3 || styleIdx == 4) {
            GroupingType groupType = AsymmetricGroupingEngine::getStyleDefaultGrouping(styleIdx);
            asymmetricEngine.setGroupingType(groupType);
            float intensity = (styleIdx == 3) ? 0.8f : 0.6f;
            float secondaryIntensity = (styleIdx == 3) ? 0.6f : 0.45f;
            asymmetricEngine.applyToPattern(P(role, 0), intensity);
            asymmetricEngine.applyToPattern(P(role, 1), secondaryIntensity);
        }
    }

    /// AU regenerateRole. styleIdx = internal index; density already clamped 0...0.9 by the caller.
    void regenerateRole(int role, int styleIdx, float density, int length) {
        using namespace WorldRhythm;
        if (role < 0 || role >= 4) return;
        if (density < 0.01f) {
            P(role, 0) = Pattern(length);
            P(role, 1) = Pattern(length);
            if (role == GROOVE && grooveVoice3) *grooveVoice3 = Pattern(length);   // AU: every voice of the role
            return;
        }
        const float variation = kGenerationVariation;
        const StyleProfile& style = *STYLES[styleIdx];
        const Role roleType = static_cast<Role>(role);

        P(role, 0) = vcvPrimary(role, style, styleIdx, length, density, variation, generator);

        Voice2Shadow shadow;
        if (styleIdx == 5 && (role == 2 || role == 3)) {
            KotekanType kotekanType = kotekanEngine.getRecommendedType(styleIdx);
            kotekanEngine.setType(kotekanType);
            kotekanEngine.setIntensity(density);
            KotekanPair kotekan = kotekanEngine.splitIntoKotekan(P(role, 0), 0.5f);
            P(role, 0) = kotekan.polos;
            P(role, 1) = kotekan.sangsih;
        } else if (styleIdx == 8) {
            applyBreakbeat(role, style, length, density, variation, shadow);
        } else {
            generateSecondVoice(role, style, length, density * 0.5f, variation, shadow);
            P(role, 1) = shadow.au;
        }

        applyStyleOverlays(role, styleIdx, shadow);
        generator.generateAccents(P(role, 0), roleType, style);
        accentSecondVoice(role, style, shadow);

        generateGrooveThirdVoice(role, style, styleIdx, length, density, variation);
    }

    /// AU generateGrooveThirdVoice (RhythmEngine.hpp 977-983): VCV primary call + style accents,
    /// both on grooveVoice3Generator, so the main generator stream (voices 1-2 of every role)
    /// is identical with or without this voice.
    void generateGrooveThirdVoice(int role, const WorldRhythm::StyleProfile& style, int styleIdx, int length,
                                  float density, float variation) {
        if (role != WorldRhythm::GROOVE || !grooveVoice3Generator || !grooveVoice3) return;
        *grooveVoice3 = vcvPrimary(role, style, styleIdx, length, density, variation, *grooveVoice3Generator);
        grooveVoice3Generator->generateAccents(*grooveVoice3, static_cast<WorldRhythm::Role>(role), style);
    }

    /// AU generateAllInterlocked. styleIdx[r] = internal index, density[r] / length[r] as the
    /// module reads them (VCV regenerateAllPatternsInterlocked: density not clamped here).
    void generateAllInterlocked(const int styleIdx[4], const float density[4], const int length[4]) {
        using namespace WorldRhythm;
        const float variation = kGenerationVariation;
        const int mainStyleIndex = styleIdx[0];
        const StyleProfile& mainStyle = *STYLES[mainStyleIndex];
        const PatternGenerator::InterlockConfig config = PatternGenerator::getStyleInterlockConfig(mainStyleIndex);
        const int baseLength = std::max(1, length[0]);
        const float baseDensity = density[0];

        PatternGenerator::RolePatterns interlocked =
            generator.generateInterlocked(mainStyle, baseLength, baseDensity, variation, config);
        P(TIMELINE, 0) = interlocked.timeline;
        P(FOUNDATION, 0) = interlocked.foundation;
        P(GROOVE, 0) = interlocked.groove;
        P(LEAD, 0) = interlocked.lead;

        for (int r = 0; r < 4; r++) {
            const Role roleType = static_cast<Role>(r);
            const int sIdx = styleIdx[r];
            const float d = density[r];
            const int len = std::max(1, length[r]);
            const StyleProfile& style = *STYLES[sIdx];

            if (d < 0.01f) {
                P(r, 0) = Pattern(len);
                P(r, 1) = Pattern(len);
                if (r == GROOVE && grooveVoice3) *grooveVoice3 = Pattern(len);   // AU: every voice of the role
                continue;
            }
            if (len != baseLength || std::abs(d - baseDensity) > 0.05f || sIdx != mainStyleIndex) {
                P(r, 0) = generator.generate(roleType, style, len, d, variation);
            }

            Voice2Shadow shadow;
            if (sIdx == 5 && (r == 2 || r == 3)) {
                KotekanType kotekanType = kotekanEngine.getRecommendedType(sIdx);
                kotekanEngine.setType(kotekanType);
                kotekanEngine.setIntensity(1.0f);
                KotekanPair kotekan = kotekanEngine.generate(len, 0.8f, d);
                P(r, 0) = kotekan.polos;
                P(r, 1) = kotekan.sangsih;
            } else if (sIdx == 8) {
                applyBreakbeat(r, style, len, d, variation, shadow);
            } else {
                generateSecondVoice(r, style, len, d * 0.5f, variation, shadow);
                P(r, 1) = shadow.au;
            }

            applyStyleOverlays(r, sIdx, shadow);
            generator.generateAccents(P(r, 0), roleType, style);
            accentSecondVoice(r, style, shadow);

            generateGrooveThirdVoice(r, style, sIdx, len, d, variation);
        }
    }
};

/// Internal synth sound of GROOVE voice 3 per internal style 0...9 = AU MinimalDrumSynth
/// STYLE_SYNTH_PRESETS_9 voice 6 (AU label "Clap"; Gamelan "Reyong"). AU pan PAN[6] = 0.2.
struct GrooveVoice3Preset { bool noise; float freq; float decay; };
static constexpr GrooveVoice3Preset kGrooveVoice3Presets[10] = {
    {true, 1500.0f, 40.0f},    // 0 West African: Hand
    {true, 1200.0f, 35.0f},    // 1 Afro-Cuban: Clap
    {true, 1200.0f, 30.0f},    // 2 Brazilian: Palmas
    {true, 2500.0f, 30.0f},    // 3 Balkan: Tek
    {false, 500.0f, 60.0f},    // 4 Indian: Tin
    {false, 900.0f, 120.0f},   // 5 Gamelan: Reyong
    {true, 1500.0f, 50.0f},    // 6 Jazz: Cross-stick
    {true, 1200.0f, 40.0f},    // 7 Electronic: 808
    {true, 4000.0f, 36.0f},    // 8 Breakbeat: Ghost
    {true, 1200.0f, 30.0f},    // 9 Techno: Rim
};
static constexpr float kGrooveVoice3Pan = 0.2f;

// =============================================================================
// Phrase player: base snapshot, composed snapshot, fill seeds, clock position, step keys.
// Everything is fixed-size; the audio thread never allocates.
// =============================================================================
struct VcvPhrasePlayer {
    URPatternSnapshot base;
    URPatternSnapshot play;
    URFillSeeds seeds;
    uint64_t rng = 0x9E3779B97F4A7C15ull;

    // Recompose tracking
    bool dirty = true;
    float lastOv[5] = {-1.f, -1.f, -1.f, -1.f, -1.f};   // variation, rest, ghost, accent, fill
    int lastTempoClass = -1;
    int composedCycle = -1;

    // Clock position
    bool started = false;
    long long pulseCount = 0;
    double samplesSince = 0.0;
    double intervalSamples = 0.0;
    float bpm = 0.0f;          // 0 = unknown (no two clocks yet); last value kept without clock
    double beatOffset = 0.0;   // PPQN changed while playing: keeps the beat position continuous
    int lastPpqn = 0;          // PPQN seen by syncPpqn (0 = not yet)
    bool intervalRejected = false;  // last edge came after a stop (gap not used as tempo)
    double resetEdgeAge = -1.0;     // samples since the last clock when reset() ran (-1 = none)

    // Per-role play order
    long long lastKey[UR_NUM_ROLES] = {-1, -1, -1, -1};
    int lastLen[UR_NUM_ROLES] = {16, 16, 16, 16};

    VcvPhrasePlayer() {
        std::memset(&base, 0, sizeof(base));
        std::memset(&play, 0, sizeof(play));
        base.magic = play.magic = UR_SNAPSHOT_MAGIC;
        base.version = play.version = UR_SNAPSHOT_VERSION;
        base.numBars = play.numBars = kVcvBars;
        for (int r = 0; r < UR_NUM_ROLES; r++) base.roleLength[r] = play.roleLength[r] = 16;
        base.baseSwing = play.baseSwing = 0.5f;
        ur_fillseeds_init(&seeds);
    }

    void seedRng(uint64_t s) { rng = s ? s : 0x9E3779B97F4A7C15ull; }

    /// AU fillSnapshotRoles: copy roles in mask into every stored bar, cells past the length cleared.
    /// grooveVoice3 = GROOVE voice 3 (slot ur_voice_slot(2, 2)); nullptr = that lane stays empty.
    void buildBase(const WorldRhythm::Pattern* pats, const int roleLengths[4], uint32_t mask, float timelineStyleSwing,
                   const WorldRhythm::Pattern* grooveVoice3 = nullptr) {
        base.magic = UR_SNAPSHOT_MAGIC;
        base.version = UR_SNAPSHOT_VERSION;
        base.numBars = kVcvBars;
        base.baseSwing = std::clamp(timelineStyleSwing, 0.5f, 0.75f);
        for (int r = 0; r < UR_NUM_ROLES; r++) {
            if (!(mask & (1u << r))) continue;
            const int len = std::clamp(roleLengths[r], UR_MIN_LENGTH, UR_MAX_LENGTH);
            base.roleLength[r] = len;
            for (int b = 0; b < UR_MAX_BARS; b++) {
                for (int v = 0; v < ur_role_voice_count(r); v++) {
                    const int slot = ur_voice_slot(r, v);
                    const WorldRhythm::Pattern* p = (v < 2) ? &pats[r * 2 + v]
                                                  : ((r == 2 && v == 2) ? grooveVoice3 : nullptr);
                    for (int s = 0; s < UR_MAX_STEPS; s++) {
                        const bool inside = p && s < len && p->length > 0;
                        base.velocity[b][slot][s] = inside ? p->getVelocity(s) : 0.0f;
                        base.accent[b][slot][s] = (inside && p->accents[s % p->length]) ? 1 : 0;
                    }
                }
            }
        }
        dirty = true;
    }

    /// GENERATE / creation: renew every seed; a single role regeneration renews that role.
    void renewSeeds(bool global, uint32_t roleMask, float phraseFill) {
        ur_fillseeds_renew(&seeds, &rng, global, roleMask, phraseFill, kVcvRoleFill);
        dirty = true;
    }

    /// Recompose when needed. publicStyles = module style per role (0...8).
    void composeIfNeeded(float variation, float rest, float ghost, float accent, float phraseFill,
                         const int publicStyles[4], int cycle) {
        const float ov[5] = {variation, rest, ghost, accent, phraseFill};
        bool need = dirty;
        for (int i = 0; i < 5; i++)
            if (std::fabs(ov[i] - lastOv[i]) > 0.001f) need = true;
        const int tc = ur_phrase_tempo_class(bpm);
        if (tc != lastTempoClass) need = true;
        if (cycle != composedCycle) need = true;
        if (!need) return;

        URRoleOverlay overlay[UR_NUM_ROLES];
        for (int r = 0; r < UR_NUM_ROLES; r++) {
            overlay[r].variation = variation;
            overlay[r].rest = rest;
            overlay[r].ghost = ghost;
            overlay[r].accent = accent;
            overlay[r].fill = kVcvRoleFill[r];
        }
        URPhraseParams phrase;
        phrase.develop = kVcvDevelop;
        phrase.fill = phraseFill;
        for (int r = 0; r < UR_NUM_ROLES; r++) phrase.internalStyle[r] = ur_style_internal_index(publicStyles[r]);
        ur_fillseeds_update(&seeds, &rng, phraseFill, kVcvRoleFill);
        ur_fillseeds_apply(&seeds, &phrase);
        phrase.tempo = bpm;
        phrase.ghostCycle = cycle;
        ur_compose_phrase(&base, overlay, nullptr, &phrase, &play, nullptr);

        for (int i = 0; i < 5; i++) lastOv[i] = ov[i];
        lastTempoClass = tc;
        composedCycle = cycle;
        dirty = false;
    }

    // ---- clock ----
    void reset() {
        resetEdgeAge = started ? samplesSince : -1.0;
        started = false;
        pulseCount = 0;
        samplesSince = 0.0;
        beatOffset = 0.0;
        intervalRejected = false;
        for (int r = 0; r < UR_NUM_ROLES; r++) lastKey[r] = -1;
    }

    /// Call right after reset() for a RESET input / button. A reset that arrives up to 1 ms
    /// after a clock edge (and before half a clock interval) makes that clock step 0, so a
    /// reset a few samples late does not shift the whole pattern one pulse behind. Otherwise
    /// the next clock is step 0 (unchanged). The 1 ms window is the reset window of VCV
    /// Fundamental SEQ-3 (resetPulse 1e-3 s, clocks inside it ignored).
    void alignResetToRecentClock(float sampleRate) {
        if (started || resetEdgeAge < 0.0) return;
        if (!(resetEdgeAge < 0.001 * (double)sampleRate)) return;
        if (intervalSamples > 0.0 && !(resetEdgeAge < 0.5 * intervalSamples)) return;
        started = true;
        samplesSince = resetEdgeAge;
    }

    /// Call once per sample before beats(). PPQN changed while playing: the beat position
    /// stays where it is (no silence, no jump); BPM follows the new PPQN.
    void syncPpqn(int ppqn) {
        ppqn = std::max(1, ppqn);
        if (lastPpqn > 0 && ppqn != lastPpqn) {
            if (started) {
                double frac = 0.0;
                if (intervalSamples > 0.0) frac = std::min(samplesSince / intervalSamples, 0.999);
                const double p = (double)pulseCount + frac;
                beatOffset += p / (double)lastPpqn - p / (double)ppqn;
            }
            if (bpm > 0.0f) bpm = bpm * (float)lastPpqn / (float)ppqn;
        }
        lastPpqn = ppqn;
    }

    /// Call once per sample before clockEdge().
    void tick() { if (started) samplesSince += 1.0; }

    /// Rising clock edge. BPM from the interval between clocks and PPQN.
    void clockEdge(int ppqn, float sampleRate) {
        if (!started) {
            started = true;
            pulseCount = 0;
        } else {
            pulseCount++;
            if (samplesSince > 0.0) {
                // Gap over 4 intervals = clock stopped and restarted: keep the previous interval
                // for the pulse that follows. Only once in a row, so a real slowdown is taken at
                // the next edge. (Own choice, no source.)
                if (intervalSamples > 0.0 && samplesSince > 4.0 * intervalSamples && !intervalRejected) {
                    intervalRejected = true;
                } else {
                    intervalRejected = false;
                    intervalSamples = samplesSince;
                    bpm = (float)(60.0 * (double)sampleRate / (intervalSamples * (double)std::max(1, ppqn)));
                }
            }
        }
        samplesSince = 0.0;
    }

    /// Beats since the first clock (interpolated between clocks, never past the next pulse).
    double beats(int ppqn) const {
        if (!started) return -1.0;
        double frac = 0.0;
        if (intervalSamples > 0.0) frac = std::min(samplesSince / intervalSamples, 0.999);
        return ((double)pulseCount + frac) / (double)std::max(1, ppqn) + beatOffset;
    }

    /// Velocity to fire for a voice slot when a role's step key moves from prevKey to key.
    /// Steps skipped on the way (uneven / accelerating clock, PPQN 1 or 2 with several steps
    /// per pulse, steps shorter than a sample) are merged into this trigger: loudest velocity,
    /// accent if any of them had one. Consecutive steps give the cell at key, as before.
    /// Gaps longer than one bar are not merged (cell at key only).
    float stepHit(int slot, long long prevKey, long long key, int len, bool* accentOut) const {
        *accentOut = false;
        if (key < 0 || slot < 0 || slot >= UR_NUM_VOICE_SLOTS) return 0.0f;
        len = std::clamp(len, 1, UR_MAX_STEPS);
        float skipVel = 0.0f;
        bool skipAcc = false;
        if (prevKey >= 0 && prevKey < key) {
            long long w = prevKey;
            for (int n = 0; n <= len; n++) {
                const long long wq = w & 63;
                w = (wq + 1 < len) ? w + 1 : (((w >> 6) + 1) << 6);
                if (w >= key) break;
                if (n == len) { skipVel = 0.0f; skipAcc = false; break; }
                const int sb = (int)((w >> 6) % kVcvBars);
                const int sq = (int)(w & 63);
                if (sq < UR_MAX_STEPS) {
                    const float v = play.velocity[sb][slot][sq];
                    if (v > skipVel) skipVel = v;
                    if (v > 0.0f && play.accent[sb][slot][sq] != 0) skipAcc = true;
                }
            }
        }
        const int b = (int)((key >> 6) % kVcvBars);
        const int q = (int)(key & 63);
        float vel = 0.0f;
        if (q < UR_MAX_STEPS) {
            vel = play.velocity[b][slot][q];
            *accentOut = play.accent[b][slot][q] != 0;
        }
        if (skipVel > vel) vel = skipVel;
        if (skipAcc) *accentOut = true;
        return vel;
    }

    /// LENGTH changed while playing: keep the same time position (no repeat, no skip ahead).
    void rescaleKey(int r, int newLen) {
        if (r < 0 || r >= UR_NUM_ROLES) return;
        const int oldLen = lastLen[r];
        lastLen[r] = newLen;
        if (lastKey[r] < 0 || oldLen <= 0 || oldLen == newLen) return;
        const long long s0 = lastKey[r] & 63;
        lastKey[r] = (lastKey[r] - s0) + (s0 * newLen) / oldLen;
    }
};

} // namespace urvcv
