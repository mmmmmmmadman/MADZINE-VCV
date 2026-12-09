#pragma once
// =============================================================================
// URPhraseEngine.hpp - MADZINE AU Bundle "Universal Rhythm" phrase layer for VCV
// (UniversalRhythm.cpp / UniRhythm.cpp). 2026-12-08.
//
// Verbatim copy (no rhythm change) of:
//   UniversalRhythm-AU/UniversalRhythmKit/include/UniversalRhythmAUState.h
//     - constants, ur_style_internal_index, URPatternSnapshot, voice slots, URLockMap,
//       playback overlay (ur_compose_role_bar_cycle), phrase params, fill seeds, fill types,
//       ur_swung_step
//   UniversalRhythm-AU/UniversalRhythmKit/Sources/Core/UniversalRhythmCore.cpp
//     - 8-bar phrase: DEVELOP + event-based FILL + ur_compose_phrase
// VCV adaptations (no behaviour change):
//   - everything sits in namespace urvcv (the AU C header is extern "C" at global scope);
//   - the AU's non-inline functions are marked inline (header included by two modules);
//   - WorldRhythm StyleProfiles / PatternGenerator come from the shared VCV headers
//     (identical to the AU copies for the parts used here; AU Pattern has an extra
//     `ornaments` vector that this code does not read).
// Sources of every rhythm rule: see the comments below and
// UniversalRhythm/files/WorldRhythm_Paper_zh.md chapter 6.
// =============================================================================

#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <algorithm>
#include <cstring>
#include <cmath>
#include "WorldRhythm/StyleProfiles.hpp"
#include "WorldRhythm/PatternGenerator.hpp"

namespace urvcv {

// ---- UniversalRhythmAUState.h lines 40-60 ----
#define UR_MAX_BARS 8
#define UR_DEFAULT_BARS 4
#define UR_LEGACY_BARS 4                /* states saved before 2026-11-18 BARS: always 4 bars */
#define UR_MAX_STEPS 32                 /* storage per bar */
#define UR_MAX_LENGTH 16                /* role LENGTH maximum */
#define UR_MIN_LENGTH 1                 /* role LENGTH minimum (2026-11-19, was 4) */
#define UR_NUM_ROLES 4
#define UR_NUM_VOICE_SLOTS 9
#define UR_NUM_STYLES 9

#define UR_SNAPSHOT_MAGIC 0x55525053u   /* 'URPS' */
#define UR_SNAPSHOT_VERSION 3u          /* 3 = 8 stored bars (2 = 4 bars, converted on load) */

/// Public style index (0...8, HONKI StyleLibrary.all order: West African, Afro-Cuban,
/// Brazilian, Balkan, Indian, Gamelan, Electronic, Breakbeat, Techno) -> internal WorldRhythm
/// table index (0...9, Jazz = 6 is never used). Same mapping as HONKI HONKIDrumSynth.cpp
/// lines 568-569: `if (honkiStyleIndex >= 6) uniIdx = honkiStyleIndex + 1;`.
static inline int ur_style_internal_index(int publicIndex) {
    if (publicIndex < 0) return 0;
    if (publicIndex >= UR_NUM_STYLES) publicIndex = UR_NUM_STYLES - 1;
    return publicIndex >= 6 ? publicIndex + 1 : publicIndex;
}

// ---- UniversalRhythmAUState.h lines 187-209 ----
typedef struct URPatternSnapshot {
    uint32_t magic;
    uint32_t version;
    int32_t numBars;                                        // playing bars 1...UR_MAX_BARS
    int32_t roleLength[UR_NUM_ROLES];                       // 1...UR_MAX_LENGTH
    float baseSwing;                                        // global style swing (0.5 = straight)
    float velocity[UR_MAX_BARS][UR_NUM_VOICE_SLOTS][UR_MAX_STEPS];   // 0 = no onset
    uint8_t accent[UR_MAX_BARS][UR_NUM_VOICE_SLOTS][UR_MAX_STEPS];
} URPatternSnapshot;

/// Voices per role: Timeline 2, Foundation 2, Groove 3, Lead 2.
static inline int ur_role_voice_count(int role) {
    static const int counts[UR_NUM_ROLES] = {2, 2, 3, 2};
    return (role >= 0 && role < UR_NUM_ROLES) ? counts[role] : 0;
}

/// (role, voice) -> voice slot 0...8, or -1.
static inline int ur_voice_slot(int role, int voice) {
    static const int first[UR_NUM_ROLES] = {0, 2, 4, 7};
    if (role < 0 || role >= UR_NUM_ROLES) return -1;
    if (voice < 0 || voice >= ur_role_voice_count(role)) return -1;
    return first[role] + voice;
}


// ---- UniversalRhythmAUState.h lines 314-320 ----
typedef struct URLockMap {
    uint32_t magic;
    uint32_t version;
    uint8_t locked[UR_MAX_BARS][UR_NUM_VOICE_SLOTS][UR_MAX_STEPS];
    float velocity[UR_MAX_BARS][UR_NUM_VOICE_SLOTS][UR_MAX_STEPS];   // protected content
    uint8_t accent[UR_MAX_BARS][UR_NUM_VOICE_SLOTS][UR_MAX_STEPS];
} URLockMap;

// ---- UniversalRhythmAUState.h lines 444-888 ----
// =============================================================================
// Per-role playback overlay (VARIATION / REST / GHOST / ACCENT / FILL)
// =============================================================================
//
// Line-by-line port of HONKI PhraseOverlay.applyDrumLanes (PhraseOverlay.swift 288-436) with
// its helpers splitmix64 / unit / isStrongBeat / fillLength / nearestSlot (lines 93-158).
// Deterministic (no RNG state): the same base pattern + knobs + locks always produce the same
// result, so knob moves never re-roll the pattern (HONKI behaviour). All knobs 0 = identity.
//
// Mapping to HONKI's context:
//   lanes       = the role's voice slots (Timeline 2, Foundation 2, Groove 3, Lead 2)
//   trackIndex  = 4 + role (HONKI drum tracks are indices 4-7)
//   segmentIndex = 0, loop window = 0 ... roleLength - 1
//   barPhase    = bar index % 4 (HONKI 4-bar cycle, SequencerEngine.swift `bar % 4`; only FILL
//                 uses it). 2026-11-18 BARS 1...8: the cycle counts from the first bar of the
//                 loop and restarts at the loop point: main fill on bars 4 and 8, minor fill
//                 (FILL > 0.3) on bars 2 and 6; 1 bar = no fill, 2-3 bars = minor fill only.
//   lockedSteps = any lane of the role locked at that step (HONKI: "any locked lane exempts
//                 the whole step")
// Velocity: HONKI notes are integers 1-127, the snapshot stores 0...1. Cells the overlay does
// not touch keep their exact value; FILL / GHOST / ACCENT compute in the 1-127 domain and store
// n / 127 (the sequencer rounds back with lround, so the MIDI velocity equals HONKI's integer).

typedef struct URRoleOverlay {
    float variation;
    float rest;
    float ghost;
    float accent;
    float fill;
} URRoleOverlay;

#define UR_OVERLAY_TAG_REST  0x72657374ull        /* "rest"  */
#define UR_OVERLAY_TAG_VARY  0x00766172ull        /* "var"   */
#define UR_OVERLAY_TAG_FILL  0x66696c6cull        /* "fill"  */
#define UR_OVERLAY_TAG_GHOST 0x67686f7374ull      /* "ghost" */

static inline bool ur_overlay_is_neutral(const URRoleOverlay *k) {
    return !(k->variation > 0.0f) && !(k->rest > 0.0f) && !(k->ghost > 0.0f)
        && !(k->accent > 0.0f) && !(k->fill > 0.0f);
}

static inline uint64_t ur_splitmix64(uint64_t x) {
    uint64_t z = x + 0x9E3779B97F4A7C15ull;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

/// hash(track, seg, slot, tag, extra) -> [0, 1). Same as HONKI PhraseOverlay.unit.
static inline float ur_overlay_unit(int track, int seg, int slot, uint64_t tag, int extra) {
    uint64_t h = ur_splitmix64((uint64_t)(int64_t)track + 0x9E3779B9ull);
    h = ur_splitmix64(h ^ (uint64_t)(int64_t)seg);
    h = ur_splitmix64(h ^ (uint64_t)(int64_t)slot);
    h = ur_splitmix64(h ^ tag);
    h = ur_splitmix64(h ^ (uint64_t)(int64_t)extra);
    return (float)(h >> 40) * (1.0f / 16777216.0f);
}

static inline bool ur_overlay_strong_beat(int slot) { return slot % 4 == 0; }

/// FILL length: barPhase 3 -> min(8, len / 2); barPhase 1 and fill > 0.3 -> min(4, len / 2).
static inline int ur_overlay_fill_length(int windowLen, int barPhase, float fill) {
    if (windowLen <= 0) return 0;
    const int half = windowLen / 2;
    if (barPhase == 3) return half < 8 ? half : 8;
    if (barPhase == 1) return fill > 0.3f ? (half < 4 ? half : 4) : 0;
    return 0;
}

/// Velocity 0...1 -> HONKI integer velocity 1...127.
static inline int ur_overlay_vel_int(float v) {
    int n = (int)roundf(v * 127.0f);
    if (n < 1) n = 1;
    if (n > 127) n = 127;
    return n;
}

/// One role, one bar, in place on `s`. Locked steps are untouched.
typedef struct URComposeLane {
    float *vel;      // s->velocity[bar][slot]
    uint8_t *acc;    // s->accent[bar][slot]
} URComposeLane;

static inline bool ur_compose_has_hit(const URComposeLane *ln, int n, int st) {
    for (int i = 0; i < n; i++) if (ln[i].vel[st] > 0.0f) return true;
    return false;
}

static inline int ur_compose_first_hit_lane(const URComposeLane *ln, int n, int st) {
    for (int i = 0; i < n; i++) if (ln[i].vel[st] > 0.0f) return i;
    return -1;
}

/// Nearest hit step to `slot` inside [0, le] (left before right at equal distance).
/// `excludeSelf` = VARIATION's predicate `hasHit($0) && $0 != slot`.
static inline int ur_compose_nearest_hit(const URComposeLane *ln, int n, int slot, int le, bool excludeSelf) {
    if (!excludeSelf && ur_compose_has_hit(ln, n, slot)) return slot;
    for (int d = 1; slot - d >= 0 || slot + d <= le; d++) {
        const int l = slot - d;
        if (l >= 0 && ur_compose_has_hit(ln, n, l)) return l;
        const int r = slot + d;
        if (r <= le && ur_compose_has_hit(ln, n, r)) return r;
    }
    return -1;
}

/// 2026-11-28 `ghostCycle` = loop pass index (0 = first pass after play). Only the GHOST draw
/// uses it (HONKI `extra` slot of unit()), so the ghost cells are re-drawn on every pass of the
/// loop; REST / VARIATION / FILL / ACCENT draws ignore it (same result on every pass).
/// ghostCycle 0 = the draw before this change (bit-identical).
static inline void ur_compose_role_bar_cycle(URPatternSnapshot *s, const URRoleOverlay *k,
                                             const URLockMap *locks, int role, int bar,
                                             int ghostCycle) {
    URComposeLane ln[3] = {};
    const int n = ur_role_voice_count(role);
    int len = s->roleLength[role];
    if (len > UR_MAX_STEPS) len = UR_MAX_STEPS;
    if (n <= 0 || len <= 0) return;
    for (int i = 0; i < n; i++) {
        const int slot = ur_voice_slot(role, i);
        ln[i].vel = s->velocity[bar][slot];
        ln[i].acc = s->accent[bar][slot];
    }
    bool locked[UR_MAX_STEPS];
    for (int st = 0; st < UR_MAX_STEPS; st++) {
        locked[st] = false;
        if (!locks) continue;
        for (int i = 0; i < n; i++)
            if (locks->locked[bar][ur_voice_slot(role, i)][st]) locked[st] = true;
    }
    const int le = len - 1;
    const int track = 4 + role;
    const int seg = 0;
    const int barPhase = ((bar % 4) + 4) % 4;

    // 1. REST
    if (k->rest > 0.0f) {
        for (int st = 0; st <= le; st++) {
            if (!ur_compose_has_hit(ln, n, st) || locked[st]) continue;
            const float u = ur_overlay_unit(track, seg, st, UR_OVERLAY_TAG_REST, 0);
            const float threshold = ur_overlay_strong_beat(st) ? k->rest * 0.5f : k->rest;
            if (u < threshold) {
                for (int i = 0; i < n; i++) { ln[i].vel[st] = 0.0f; ln[i].acc[st] = 0; }
            }
        }
    }

    // 2. VARIATION: move a whole step (+1 first, -1 fallback); empty step copies the nearest hit.
    if (k->variation > 0.0f) {
        bool movedInto[UR_MAX_STEPS];
        for (int st = 0; st < UR_MAX_STEPS; st++) movedInto[st] = false;
        for (int st = 0; st <= le; st++) {
            if (movedInto[st] || locked[st]) continue;
            const float u = ur_overlay_unit(track, seg, st, UR_OVERLAY_TAG_VARY, 0);
            if (ur_compose_has_hit(ln, n, st)) {
                if (!(u < k->variation * 0.6f)) continue;
                const int plus = st + 1, minus = st - 1;
                int to = -1;
                if (plus <= le && !ur_compose_has_hit(ln, n, plus) && !locked[plus]) to = plus;
                else if (minus >= 0 && !ur_compose_has_hit(ln, n, minus) && !locked[minus]) to = minus;
                if (to >= 0) {
                    for (int i = 0; i < n; i++) {
                        ln[i].vel[to] = ln[i].vel[st]; ln[i].acc[to] = ln[i].acc[st];
                        ln[i].vel[st] = 0.0f; ln[i].acc[st] = 0;
                    }
                    movedInto[to] = true;
                }
            } else if (u < k->variation * 0.25f) {
                const int src = ur_compose_nearest_hit(ln, n, st, le, true);
                const int li = src >= 0 ? ur_compose_first_hit_lane(ln, n, src) : -1;
                if (li >= 0) {
                    ln[li].vel[st] = ln[li].vel[src];
                    ln[li].acc[st] = ln[li].acc[src];
                    movedInto[st] = true;
                }
            }
        }
    }

    // 3. FILL: hit step -> each lane velocity raised to max(v, 90 + progress * 30);
    //    empty step -> nearest hit's first lane gets a note at that velocity.
    const int fLen = ur_overlay_fill_length(len, barPhase, k->fill);
    if (k->fill > 0.0f && fLen > 0) {
        const int fillStart = le - fLen + 1;
        for (int st = fillStart; st <= le; st++) {
            if (locked[st]) continue;
            const float u = ur_overlay_unit(track, seg, st, UR_OVERLAY_TAG_FILL, barPhase);
            const int pos = st - fillStart;
            const float progress = fLen > 1 ? (float)pos / (float)(fLen - 1) : 1.0f;
            if (!(u < k->fill * (0.3f + 0.7f * progress))) continue;
            int boost = (int)roundf(90.0f + progress * 30.0f);
            if (boost > 127) boost = 127;
            if (ur_compose_has_hit(ln, n, st)) {
                for (int i = 0; i < n; i++) {
                    if (!(ln[i].vel[st] > 0.0f)) continue;
                    if (boost > ur_overlay_vel_int(ln[i].vel[st])) ln[i].vel[st] = (float)boost / 127.0f;
                }
            } else {
                const int src = ur_compose_nearest_hit(ln, n, st, le, false);
                const int li = src >= 0 ? ur_compose_first_hit_lane(ln, n, src) : -1;
                if (li >= 0) { ln[li].vel[st] = (float)boost / 127.0f; ln[li].acc[st] = 0; }
            }
        }
    }

    // 4. GHOST: empty weak-beat step -> nearest hit's first lane gets velocity 35.
    if (k->ghost > 0.0f) {
        for (int st = 0; st <= le; st++) {
            if (ur_compose_has_hit(ln, n, st) || ur_overlay_strong_beat(st) || locked[st]) continue;
            const float u = ur_overlay_unit(track, seg, st, UR_OVERLAY_TAG_GHOST, ghostCycle);
            if (!(u < k->ghost * 0.7f)) continue;
            const int src = ur_compose_nearest_hit(ln, n, st, le, false);
            const int li = src >= 0 ? ur_compose_first_hit_lane(ln, n, src) : -1;
            if (li >= 0) { ln[li].vel[st] = 35.0f / 127.0f; ln[li].acc[st] = 0; }
        }
    }

    // 5. ACCENT: weak-beat velocities *= (1 - accent * 0.5).
    if (k->accent > 0.0f) {
        const float factor = 1.0f - k->accent * 0.5f;
        for (int st = 0; st <= le; st++) {
            if (ur_overlay_strong_beat(st) || locked[st]) continue;
            for (int i = 0; i < n; i++) {
                if (!(ln[i].vel[st] > 0.0f)) continue;
                int v = (int)roundf((float)ur_overlay_vel_int(ln[i].vel[st]) * factor);
                if (v < 1) v = 1;
                ln[i].vel[st] = (float)v / 127.0f;
            }
        }
    }
}

/// First loop pass (ghostCycle 0) = the original fixed draw.
static inline void ur_compose_role_bar(URPatternSnapshot *s, const URRoleOverlay *k,
                                       const URLockMap *locks, int role, int bar) {
    ur_compose_role_bar_cycle(s, k, locks, role, bar, 0);
}

/// 2026-11-28 any role has GHOST > 0 (= the composition depends on the loop pass).
static inline bool ur_overlay_has_ghost(const URRoleOverlay *overlay) {
    if (!overlay) return false;
    for (int r = 0; r < UR_NUM_ROLES; r++) if (overlay[r].ghost > 0.0f) return true;
    return false;
}

/// out = base with each role's overlay applied to every bar (base is never modified;
/// out may alias base). `locks` may be NULL. Fixed-size loops, no allocation.
static inline void ur_compose(const URPatternSnapshot *base, const URRoleOverlay *overlay,
                              const URLockMap *locks, URPatternSnapshot *out) {
    if (!base || !out) return;
    if (out != base) *out = *base;
    if (!overlay) return;
    int bars = out->numBars;
    if (bars > UR_MAX_BARS) bars = UR_MAX_BARS;
    for (int r = 0; r < UR_NUM_ROLES; r++) {
        if (ur_overlay_is_neutral(&overlay[r])) continue;
        for (int b = 0; b < bars; b++) ur_compose_role_bar(out, &overlay[r], locks, r, b);
    }
}

// =============================================================================
// 8-bar phrase: DEVELOP + FILL (2026-11-19, user-approved proposal)
//
// The stored bars are the theme (VCV generates one bar, copied to every bar). Playback only:
// the stored cells are never rewritten. Per role and bar:
// (Sources and labels follow WorldRhythm_Paper_zh.md chapter 6.)
//   1. DEVELOP (rewritten 2026-11-29, paper 6.4): adds and removes notes by each style's own
//      generator rules (theme bars 1 and 5 never change; TIMELINE never changes); bar weights
//      0 / .3 / .3 / 1 / 0 / .3 / .3 / 1 (most change in bars 4 and 8: Butler 2006 via Iler
//      2011, Pantaleoni 1972; numbers 推桿對應), role ratios FOUNDATION 0.25 / GROOVE 0.6 /
//      LEAD 1.0 (order sourced, numbers 推桿對應). Sources in UniversalRhythmCore.cpp.
//   2. ur_compose_role_bar with FILL = 0 (REST / VARIATION / GHOST / ACCENT, unchanged).
//   3. FILL (rewritten 2026-11-19, continuous since 2026-11-29, paper 6.5-6.6): event-based
//      phrase fills (patterns named with their sources in UniversalRhythmCore.cpp;
//      FillGenerator / LlamadaEngine no longer used here). Bar plan (暫定, 自訂): BARS 1
//      none; BARS 2-3 light on the last bar; BARS 4 heavy on bar 4; BARS >= 5 heavy on the
//      last bar plus light on bar 4 when tier >= 2. One type and one time structure for every
//      role. The event style = the LEAD role's style. The role's own FILL knob = intensity
//      I = global FILL x role FILL (0 = plays the theme). Fills may remove notes;
//      the landing is step 0 of the next bar (last bar -> bar 1). Locked cells and TIMELINE
//      are never written. (The old GLOBAL FILL offset 61 stays in the parameter tree for old
//      states but is not applied; the global FILL fader is URAUParamPhraseFill 65.)
// Deterministic: every random draw is seeded from (role, bar, style) plus the fill seeds
// below, so the same project (same saved seeds) always plays the same phrase. All zero =
// ur_compose with FILL = 0.
//
// 2026-11-19 fill seeds: GENERATE, a role regeneration, a global FILL change past the VCV
// density threshold and a role FILL change past it draw new seeds (= new fills). Seed 0 =
// the original fixed draw (states saved before the seeds play exactly as before).
// =============================================================================

typedef struct URPhraseParams {
    float develop;                          // 0...1
    float fill;                             // 0...1 (global FILL fader)
    int32_t internalStyle[UR_NUM_ROLES];    // WorldRhythm table index 0...9 (ur_style_internal_index)
    uint32_t fillSeed;                      // which bars get a fill (0 = original draw)
    uint32_t roleFillSeed[UR_NUM_ROLES];    // fill pattern variant draws per role (0 = original); 2026-11-29 participation is no longer a draw
    float tempo;                            // BPM for tempo-dependent fills; <= 0 = unknown (slow form)
    int32_t ghostCycle;                     // 2026-11-28 loop pass index for the GHOST draw (0 = first pass)
} URPhraseParams;

/// Fast-tempo threshold (門檻設定, 推桿對應, 非文獻). Cuba compares Rendón's quarter-note
/// tempo = 2 x engine BPM with it (rim shot instead of the abanico roll: Etudes p.13; Bishop
/// 2013), so its switch sits at engine 72.5 BPM; Balkan compares the engine BPM (145).
#define UR_PHRASE_FAST_TEMPO 145.0f

/// 2026-11-30 tempo class for recomposing: 0 = below both thresholds, 1 = Cuba fast only
/// (2 x BPM >= 145), 2 = both (BPM >= 145). A change of class changes the composed fills, so
/// the host / standalone recomposes when it changes (the old check only saw the 145 crossing).
static inline int ur_phrase_tempo_class(float tempo) {
    return (tempo * 2.0f >= UR_PHRASE_FAST_TEMPO ? 1 : 0) + (tempo >= UR_PHRASE_FAST_TEMPO ? 1 : 0);
}

/// Fill seeds + the FILL values at their last renewal. Saved in the AU state
/// (kURStateFillSeedsKey) so a reopened project plays the same fills. 2026-11-30: seeds are
/// renewed only by GENERATE / role regeneration; moving FILL never renews them
/// (ur_fillseeds_update). The last values are kept for the saved-state format.
typedef struct URFillSeeds {
    uint32_t version;                       // UR_FILL_SEEDS_VERSION
    uint32_t globalSeed;
    uint32_t roleSeed[UR_NUM_ROLES];
    float lastFill;                         // global FILL at the last renewal; < 0 = not yet known
    float lastRoleFill[UR_NUM_ROLES];       // effective role FILL at the last renewal; < 0 = not yet known
} URFillSeeds;

#define UR_FILL_SEEDS_VERSION 1u

static inline void ur_fillseeds_init(URFillSeeds *s) {
    if (!s) return;
    s->version = UR_FILL_SEEDS_VERSION;
    s->globalSeed = 0u;
    s->lastFill = -1.0f;
    for (int r = 0; r < UR_NUM_ROLES; r++) { s->roleSeed[r] = 0u; s->lastRoleFill[r] = -1.0f; }
}

/// Next non-zero seed from a main-thread generator state (splitmix64 stream).
static inline uint32_t ur_fillseed_next(uint64_t *rng) {
    *rng = ur_splitmix64(*rng);
    const uint32_t s = (uint32_t)(*rng >> 32);
    return s ? s : 1u;
}

/// VCV UniversalRhythm process(): densityBecameZero || densityChanged (lines 1825-1826).
/// 2026-11-30: no longer called by the program (moving FILL does not renew seeds); kept only
/// for tools/test_au_core. last < 0 (not yet known) never triggers.
static inline bool ur_fill_threshold_crossed(float v, float last) {
    if (!(last >= 0.0f)) return false;
    const bool becameZero = v < 0.01f && last >= 0.01f;
    const bool changed = fabsf(v - last) > 0.04f;
    return becameZero || changed;
}

/// New seeds: the global seed (bar plan) when `global`, and every role in `roleMask`.
/// The renewed entries record the current FILL values (VCV: lastDensities = density).
static inline void ur_fillseeds_renew(URFillSeeds *s, uint64_t *rng, bool global, uint32_t roleMask,
                                      float fill, const float roleFill[UR_NUM_ROLES]) {
    if (!s || !rng) return;
    if (global) { s->globalSeed = ur_fillseed_next(rng); s->lastFill = fill; }
    for (int r = 0; r < UR_NUM_ROLES; r++) {
        if (!(roleMask & (1u << r))) continue;
        s->roleSeed[r] = ur_fillseed_next(rng);
        s->lastRoleFill[r] = roleFill ? roleFill[r] : 0.0f;
    }
}

/// Recompose-time seed check (main thread). 2026-11-30: moving the global or a role FILL no
/// longer renews any seed (user rule: FILL is continuous; the old VCV density threshold redrew
/// the fills every 0.04 of FILL, so an automation ramp swapped the form mid-push). Seeds are
/// renewed only by GENERATE / role regeneration (ur_fillseeds_renew). Unknown last values adopt
/// the current value. Returns false (no seed changed).
static inline bool ur_fillseeds_update(URFillSeeds *s, uint64_t *rng, float fill,
                                       const float roleFill[UR_NUM_ROLES]) {
    if (!s || !rng || !roleFill) return false;
    if (!(s->lastFill >= 0.0f)) s->lastFill = fill;
    for (int r = 0; r < UR_NUM_ROLES; r++)
        if (!(s->lastRoleFill[r] >= 0.0f)) s->lastRoleFill[r] = roleFill[r];
    return false;
}

/// Restored data check: version, finite last values (out of range -> "not yet known").
static inline bool ur_fillseeds_sanitize(URFillSeeds *s) {
    if (!s || s->version != UR_FILL_SEEDS_VERSION) return false;
    if (!(s->lastFill >= 0.0f && s->lastFill <= 1.0f)) s->lastFill = -1.0f;
    for (int r = 0; r < UR_NUM_ROLES; r++)
        if (!(s->lastRoleFill[r] >= 0.0f && s->lastRoleFill[r] <= 1.0f)) s->lastRoleFill[r] = -1.0f;
    return true;
}

static inline void ur_fillseeds_apply(const URFillSeeds *s, URPhraseParams *p) {
    if (!p) return;
    p->fillSeed = s ? s->globalSeed : 0u;
    for (int r = 0; r < UR_NUM_ROLES; r++) p->roleFillSeed[r] = s ? s->roleSeed[r] : 0u;
}

#define UR_FILL_BAR_NONE  0
#define UR_FILL_BAR_SHORT 1
#define UR_FILL_BAR_BIG   2

/// Fill event types (URPhraseInfo.fillType). One type per event, shared by every role it
/// touches. Sources: see the fill section of UniversalRhythmCore.cpp.
#define UR_FILL_TYPE_NONE        0
#define UR_FILL_TYPE_WA_BREAK    2   // West Africa: lead djembe break (Polak 2010; djembefoley)
#define UR_FILL_TYPE_CU_ABANICO  3   // Cuba: timbales abanico (Rendón 1991 p.13)
#define UR_FILL_TYPE_CU_RIMSHOT  4   // Cuba: fast-tempo abanico = one rim shot (Bishop 2013)
#define UR_FILL_TYPE_CU_BREAK    5   // Cuba: two-bar tutti break (Rendón, Etudes p.12 (Etude #1))
#define UR_FILL_TYPE_BR_ENDING   6   // Brazil: batucada ending, cut figure (De Assis 2003; Paula 2003)
#define UR_FILL_TYPE_BR_CHAMADA  7   // Brazil: repinique chamada (Gonçalves e Costa 2000 p.25 via Marcelino 2010)
#define UR_FILL_TYPE_BR_ENTRY    8   // Brazil: two-bar entry (De Assis 2003 p.24)
#define UR_FILL_TYPE_BK_LEADIN   9   // Balkan: last-step lead-in (Goldberg 2019; Goldberg 2020; Kirilov 2021)
#define UR_FILL_TYPE_IN_TIHAI   10   // India: tihai ending on the next bar's first step
#define UR_FILL_TYPE_GA_SHORT   11   // Gamelan: short ending figure
#define UR_FILL_TYPE_GA_ANGSEL  12   // Gamelan: angsel (accents, then a break; Yasa 2018)
#define UR_FILL_TYPE_EL_BUILD   13   // Electronic: build-up roll + kick removal (Solberg 2014)
#define UR_FILL_TYPE_EL_HINT    14   // Electronic: short roll hint
#define UR_FILL_TYPE_TE_KICKDROP 15  // Techno: kick removed at the bar end
#define UR_FILL_TYPE_TE_DENSIFY 16   // Techno: short snare densification
#define UR_FILL_TYPE_BB_AMEN    17   // Breakbeat: Amen bar-4 style snare shift (Amen transcription)
#define UR_FILL_TYPE_BB_ROLL    18   // Breakbeat: snare roll, soft to loud (Hockman 2014)

typedef struct URPhraseInfo {
    uint8_t fillBar[UR_MAX_BARS];                   // UR_FILL_BAR_* of the event on this bar (something was written)
    int8_t fillType[UR_MAX_BARS][UR_NUM_ROLES];     // UR_FILL_TYPE_*, 0 = none (landings alone do not set it)
    int8_t fillSteps[UR_MAX_BARS][UR_NUM_ROLES];    // steps from the first fill step to the bar end
    /// 2026-11-29: base + DEVELOP (before the overlay knobs and fills). DEVELOP is part of the
    /// original pattern: the grid draws these cells filled and compares the overlays with it.
    URPatternSnapshot developed;
} URPhraseInfo;

/// out = base + phrase development + overlay knobs + phrase fills. `out` may alias `base`;
/// `locks` and `info` may be NULL. No allocation; main thread by convention.
inline void ur_compose_phrase(const URPatternSnapshot *base, const URRoleOverlay *overlay,
                       const URLockMap *locks, const URPhraseParams *phrase,
                       URPatternSnapshot *out, URPhraseInfo *info);

/// DEVELOP weight of bar `bar` (0-based) and role ratio - exposed for tests and docs.
inline float ur_phrase_develop_amount(float develop, int bar, int role);
/// FILL tier 0...4: 0 = off, then (0, .25], (.25, .5], (.5, .75], (.75, 1] (paper 6.5).
/// 2026-11-29: only chooses between sourced forms (which figure / whether a long form may take
/// the bar before); window length and velocity follow FILL continuously.
inline int ur_phrase_fill_tier(float fill);
/// 2026-11-29 continuous fill window in beats: heavy = straight lines through
/// 0 / 1 / 2 / 4 / 8 beats at FILL 0 / .25 / .5 / .75 / 1; light = 2 x FILL (自訂).
/// Window steps per role = clamp(round(beats x length / 4), 1, length) (2 x length when a long
/// form took the bar before).
inline float ur_phrase_fill_beats(float fill, int heavy);

// ---- UniversalRhythmAUState.h lines 1234-1253 ----
/// 2026-11-19 SWING = VCV Universal Rhythm (reference/UniversalRhythm.cpp process(), lines
/// 1947-1951): steps with an odd index (counted from 0) are delayed by swing x 40 ms when
/// swing > 0.01; even steps are not moved. SWING never regenerates the pattern. The style's
/// fixed swing value is not used for timing: in VCV it only reaches the timing through the
/// HUMANIZE post-processing (humanize.setSwing, run when HUMANIZE > 0.01), and this program
/// has no HUMANIZE.
/// Returns the step index (before wrapping to the role length) at bar position `barBeatPos`
/// for a role with `stepsPerBeat` steps per beat at `bpm`.
/// AU adaptation: VCV queues each delayed trigger independently; here an odd step that has
/// not started yet keeps the previous step, so the delay is limited to 0.95 of a step
/// (reached only above 0.95 x step length; at 120 BPM a 16-step role's step is 125 ms).
static inline int ur_swung_step(double rawStep, double barBeatPos, double stepsPerBeat,
                                double bpm, float swingAmount) {
    float amount = swingAmount;
    if (!(amount > 0.0f)) amount = 0.0f;             /* NaN / negative -> off */
    if (amount > 1.0f) amount = 1.0f;
    const int baseStep = (int)rawStep;
    if (!(amount > 0.01f)) return baseStep;          /* VCV: swingAmount > 0.01f */
    if (baseStep % 2 != 1) return baseStep;
    if (!(stepsPerBeat > 0.0) || !(bpm > 0.0)) return baseStep;
    double delayBeats = (double)amount * 0.040 * bpm / 60.0;   /* swing x 40 ms in beats */
    const double maxDelayBeats = 0.95 / stepsPerBeat;   /* 推桿對應，非文獻（原 #3，使用者 2026-11-30 裁示） */
    if (delayBeats > maxDelayBeats) delayBeats = maxDelayBeats;
    const double stepStartBeat = (double)baseStep / stepsPerBeat;
    /* 1e-9 beat tolerance: a delayed start that falls exactly on a sample (e.g. 20 ms at 48 kHz)
       must resolve to the same sample in every bar, independent of rounding in the sum.
       推桿對應，非文獻（原 #3，使用者 2026-11-30 裁示） */
    return (barBeatPos + 1e-9 >= stepStartBeat + delayBeats) ? baseStep : baseStep - 1;
}


// ---- UniversalRhythmCore.cpp lines 343-3142 ----
// =============================================================================
// 8-bar phrase: DEVELOP + FILL. Declared in UniversalRhythmAUState.h.
//
// Sources follow WorldRhythm_Paper_zh.md chapter 6 (AU implementation) and its "AU 版補充文獻".
//
// DEVELOP (2026-11-19, HANDOFF 第十五段; sources revised 2026-11-29): bar-weight shape and
// role-ratio order sourced (see kBarWeight / kRoleRatio), numbers = 推桿對應 (paper 6.4).
// DEVELOP rewritten 2026-11-29 (see "Phrase development" below): it adds AND removes hits
// with the rules of the generator that made the role (PatternGenerator / AmenBreakEngine /
// KotekanEngine / AsymmetricGroupingEngine / CrossRhythmEngine), not a hash move/copy. Its
// result counts as part of the original pattern (URPhraseInfo.developed; drawn filled).
//
// FILL (rewritten 2026-11-19, HANDOFF 第十七段): event-based engine built from the research
// files UniversalRhythm/files/docs/fills_research_*_2026-11-19.md. FillGenerator and
// LlamadaEngine are no longer used on this path. Rules:
//   - Every pattern names its source next to it. A rhythm behaviour without a source is
//     removed (2026-11-29); fader mapping numbers are marked 推桿對應，非文獻. Research items marked 意見 / 本份判讀 / 二手換算 / 未核實
//     are never presented as sourced. Not used at all: Cuban quinto (second-hand), Javanese
//     suwuk, samba-reggae / maracatu 32nd-note phrases, Brazilian subida triplets, Moore
//     efecto 15 (triplet). (Bar-end T D D T of drummer Ivan Nikolov in Goldberg 2019 Ex.7e-g: used
//     since 2026-11-29, Balkan FILL top.)
//   - One event per occurrence: one type (UR_FILL_TYPE_*), one time structure for all roles.
//     The role's own FILL knob = intensity I = global FILL x role FILL (0 = that role plays
//     the theme; paper 6.5).
//   - Placement: one event on the last bar of the phrase (BARS 2-3 light, BARS >= 4 heavy);
//     BARS 1 none. Source: the fill sits in the last bar (or its last beats) of a four- or
//     eight-bar phrase (Habersat, shedthemusic.net "Verse Chorus Songwriting", n.d.; Maurisson
//     Music Hub "Drum Fills and Breaks", n.d.; both low reliability; Iler 2011 p.7 note 17 via
//     Butler 2006: 4-bar hypermeasures, p.11 fill in bar 4 pushing to bar 5, EDM only; Iler
//     2011 未核實, all page numbers). Fills
//     are rare events at section ends (Dahale et al. 2022 §1), so a one-bar loop gets none.
//     2026-11-29: the light event on bar 4 of BARS >= 5 is removed (查無; Maurisson: in an
//     eight-bar phrase "the first seven carry the original pattern untouched"). Light / heavy
//     by BARS = 推桿對應 (length mapping), 非文獻. A long form may take the bar before it, never
//     bar 1 or 5 (使用者 2026-11-30 裁示保留（原 #5）：限制無出處). Landing = step 0 of the next bar, lane 0,
//     accent (last bar -> bar 1).
//   - Playback overlay only; locked cells are never written (per cell: role, voice, step; 2026-12-01); TIMELINE is never written.
//   - When a sourced pattern has no source for the role length, the role plays no fill (no
//     landing either; 2026-11-29 integration). 2026-11-29: the common end-of-compose fallback
//     (every taking-part role lands) had no source except for Balkan; it now applies to Balkan
//     only (Kirilov 2021 pp.57-59; Goldberg 2019 pp.95-96); other styles play no fill there.
//     Trigger (論文 6.5): the event touched no window cell at all AND left no landing. A window
//     cell counts as touched when the engine cleared or wrote an unlocked cell (a clear alone
//     counts, even on a cell that was already empty; a locked cell never counts), so an event
//     that only cleared cells does not take the fallback.
// =============================================================================

namespace {

constexpr uint64_t kTagDevelop    = 0x6465766cull;   // "devl"
constexpr uint64_t kTagFillVariant = 0x66766172ull;  // "fvar"
constexpr uint64_t kPhraseSeedSalt = 0x5552504852ull; // "URPHR"

/// DEVELOP weight per bar (0-based), 2026-11-29 develop round.
/// Shape (sourced): the most change in bars 4 and 8, the bar just before a hypermetrical
/// downbeat (Butler 2006 p.189 via Iler 2011 p.38, 未核實: "variation almost always occur just before
/// a metrical or hypermetrical downbeat"; Iler 2011 p.38, 未核實, the fourth bar of hypermeter; Pantaleoni
/// 1972 pp.79-80 negative rhyming AAABA, the most different variant in 4th place = high point).
/// Bar 1 = the theme itself (0). Bar 5 = 0: it is the hypermetrical downbeat of the second
/// 4-bar group, the stable bar in the same Butler / Iler reading. Bars 2 / 3 / 6 / 7 equal
/// and lower (the old "bar 2 > bar 3" and "bar 7 highest" had no source and are removed).
/// The numbers 0.3 / 1.0 = 推桿對應，非文獻.
constexpr float kBarWeight[UR_MAX_BARS] = {0.0f, 0.3f, 0.3f, 1.0f, 0.0f, 0.3f, 0.3f, 1.0f};
/// DEVELOP ratio per role. Order (sourced): TIMELINE never changes (Locke Agbadza pp.4-5 bell
/// "never change"; Pantaleoni 1972 p.64 "unchanging ostinati"; Paula 2003 p.13 tamborins "sem
/// variações") < FOUNDATION (Polak 2010 ¶53 dunun: a standard variation omits one stroke)
/// < GROOVE (Pantaleoni 1972 p.64 middle range "varied patterns"; Locke pp.4-5 kidi changes only
/// in long phrases) < LEAD most free (Pantaleoni 1972 p.64, p.74; Polak 2010 ¶58-60; Locke p.62).
/// Exception noted: Paula 2003 pp.13-14 surdo de terceira is expected to improvise.
/// The numbers 0 / 0.25 / 0.6 / 1.0 = 推桿對應，非文獻.
constexpr float kRoleRatio[UR_NUM_ROLES] = {0.0f, 0.25f, 0.6f, 1.0f};

inline float clamp01(float v) { return v > 0.0f ? (v < 1.0f ? v : 1.0f) : 0.0f; }   // NaN -> 0

// Lock rule (2026-12-01, per cell; 論文 6.5, AU CLAUDE.md "鎖定格優先"): a lock covers one cell
// = (role, voice, step). Every writer below (fill windows, landings, boosts, Techno lowering,
// Gamelan rest, DEVELOP) skips only the locked cell itself; the other, unlocked voices of the
// same step are still written by their own rule. Before (round 5 and earlier) roleLanes marked
// the whole step as locked when any one voice of the role was locked, so unlocked voices of
// that step were left as they were (e.g. a Brazil entry answer bar kept LEAD voice 2 hits
// beside a locked LEAD voice 1 cell). Not covered: the VARIATION / REST / GHOST / ACCENT overlay
// (ur_compose_role_bar_cycle, UniversalRhythmAUState.h) still keeps whole steps, because
// VARIATION moves a whole step (all voices together) and would move a locked cell otherwise.
struct RoleLanes {
    URComposeLane ln[3] = {};
    int n = 0;
    int len = 0;
    bool locked[3][UR_MAX_STEPS] = {};   // [voice][step], per cell
    bool lk(int lane, int st) const {
        return lane >= 0 && lane < n && st >= 0 && st < UR_MAX_STEPS && locked[lane][st];
    }
};

bool roleLanes(URPatternSnapshot* s, const URLockMap* locks, int role, int bar, RoleLanes& out) {
    out.n = ur_role_voice_count(role);
    out.len = std::min((int)s->roleLength[role], UR_MAX_STEPS);
    if (out.n <= 0 || out.n > 3 || out.len <= 0 || bar < 0 || bar >= UR_MAX_BARS) return false;
    for (int i = 0; i < out.n; i++) {
        const int slot = ur_voice_slot(role, i);
        out.ln[i].vel = s->velocity[bar][slot];
        out.ln[i].acc = s->accent[bar][slot];
        for (int st = 0; st < UR_MAX_STEPS; st++)
            out.locked[i][st] = locks && locks->locked[bar][slot][st];
    }
    return true;
}

inline float storeVelocity(float v) {
    if (!(v > 0.0f)) return 0.0f;
    return (float)ur_overlay_vel_int(std::min(v, 1.0f)) / 127.0f;
}

} // namespace

inline float ur_phrase_develop_amount(float develop, int bar, int role) {
    if (bar < 0 || bar >= UR_MAX_BARS || role < 0 || role >= UR_NUM_ROLES) return 0.0f;
    return clamp01(develop) * kBarWeight[bar] * kRoleRatio[role];
}

inline int ur_phrase_fill_tier(float fill) {
    const float f = clamp01(fill);
    if (!(f > 0.0f)) return 0;
    if (f <= 0.25f) return 1;
    if (f <= 0.5f) return 2;
    if (f <= 0.75f) return 3;
    return 4;
}

// 2026-11-29 continuous window (user ruling "FILL 不能這樣分段數"): every FILL position gives
// its own length. Heavy = straight lines through the old tier tops (0 / 25 / 50 / 75 / 100% ->
// 0 / 1 / 2 / 4 / 8 beats); light = 2 x FILL beats (old light 1-2 beats). Order source:
// Maurisson Music Hub "Drum Fills and Breaks" (n.d., low reliability): one-beat fill -> two-beat
// fill -> full-bar fill -> "a full bar or more" for the largest transitions. The numbers, the
// FILL anchors, the straight lines between them and light = 2 x FILL = 推桿對應, 非文獻.
inline float ur_phrase_fill_beats(float fill, int heavy) {
    const float f = clamp01(fill);
    if (!heavy) return 2.0f * f;
    static const float kHeavy[5] = {0.0f, 1.0f, 2.0f, 4.0f, 8.0f};   // at 0 / .25 / .5 / .75 / 1
    const float x = f * 4.0f;
    const int i = std::min(3, (int)x);
    return kHeavy[i] + (kHeavy[i + 1] - kHeavy[i]) * (x - (float)i);
}

// =============================================================================
// Fill engine (2026-11-19). See the header comment of this section for the rules.
//
// 2026-11-29 source register (research files files/docs/fill_research_{techno,cuban,brazil,
// india,westafrica,balkan}_2026-11-29.md; user rules: a rhythm behaviour without a source is
// removed; a self-made marker is not a licence; fader mapping numbers stay as 推桿對應，非文獻):
//   推桿對應, 非文獻: continuous FILL -> window beats (0/1/2/4/8 heavy, 2 x FILL light; order
//         only = Maurisson n.d.); FILL -> velocity 0.6 + 0.4 x I, +0.25 boost, 1.0 / 0.75 / 0.5;
//         FILL -> stage index (Cuba, Techno ladders) and ladder order; light / heavy by BARS;
//         Brazil window floor of one beat and the 3-4 beat form split; Techno lowering amount,
//         densify interpolation and velocity end points below the top; West Africa échauffement
//         length, main-part rounding and crescendo 0.6 -> 1.0; Balkan stroke count, pickup /
//         Ivan Nikolov thresholds; Gamelan 2- / 4-beat example by window length; the 145 BPM
//         fast threshold (門檻設定).
//   使用者 2026-11-30 裁示紀錄 (old numbers #1-#26 = the former list in
//         WorldRhythm_Paper_zh.md 6.7, which now carries the same-named record; one line each):
//     #1 generation variation fixed 0 (RhythmEngine.hpp): kept; the weight-mix scatter has no
//        source, so 0 adds no unsourced behaviour (AU VARIATION acts only on the playback overlay).
//     #2 GROOVE voice 3 own generator (RhythmEngine.hpp): kept; it only picks which random stream
//        is used, positions still follow the style weight table; voice 1 stays identical to VCV
//        (voice 2: see the 2026-12-01 line below).
//     使用者 2026-12-01 裁示：第 2 聲部產生時不打散（移除 VCV 的 variation+0.2，無文獻）
//        (RhythmEngine.hpp generateSecondVoice): voice 2 = generateWithInterlock with variation 0,
//        weight = style weight (x0.2 / x1.3 interlock), a style-weight-0 cell is never chosen. Drawn
//        on the VCV random numbers with the VCV generator stream kept, so voice 1 of every role is
//        still identical to VCV; voice 2 is not. DEVELOP voice-2 adds already used the unblended
//        style weight (devWeights), so generation and DEVELOP now follow the same rule.
//     #3 SWING 0.95 step cap and 1e-9 tolerance (UniversalRhythmAUState.h): kept, 推桿對應，非文獻.
//     #4 standalone GHOST pass count: changed; restart continues from the pass where it stopped
//        (UniversalRhythmSynth / ViewModel togglePlayback); AU unaffected (host position).
//     #5 claimableBar never bar 1 or 5: 使用者裁示保留; the restriction has no source.
//     #6 flam / roll as two lanes: kept, 換算 (AU path has no ArticulationEngine, one hit per
//        cell per lane).
//     #7 West Africa break pick by theme hash: 使用者裁示保留; the pick rule has no source, it only
//        chooses among sourced breaks.
//     #8 Brazil paradinha, non-12-step FOUNDATION / GROOVE play the theme: kept; only the 12-step
//        score is used, no conversion, not playing adds no unsourced behaviour.
//     #9 India one step = one matra: kept, 換算 (as Cuba and Gamelan).
//     #10 India tihai accent on phrases 1-2: removed; only the final landing (sam) is accented.
//     #11 Gamelan 2-beat example draw: 使用者裁示保留; the pick rule has no source.
//     #12 Techno kick drop / densify 50 / 50: 使用者裁示保留; the ratio has no source.
//     #13 Breakbeat heavy Amen / Hockman roll 50 / 50: 使用者裁示保留; the ratio has no source.
//     #14 DEVELOP does not run smoothVelocities: kept; not smoothing adds no behaviour.
//     #15 notation letters 'B' / 'R' -> lanes 0 / 1: kept, 換算.
//     #16 Brazil chamada 16-step string: 使用者裁示保留; the per-step positions have no source.
//     #17 Brazil entry answer-bar LEAD hit on step 0: removed; the answer bar LEAD rests the whole
//         bar (De Assis 2003 p.24).
//     #18 India landing roles: changed; LEAD, FOUNDATION and GROOVE all land on sam (使用者裁示).
//     #19 Balkan 7-step add order from the 14-step chart: 使用者裁示保留; the source only has the
//         14-step elenino data (2+2+1+2 vs 2+2+3).
//     #20 Cuba 3-2 tutti: changed; 2-3 strings shifted 8 steps (Moore 2012 p.93).
//     #21 Cuba clave tie -> direction unknown: 使用者裁示保留; the sources do not treat a tie.
//     #22 Electronic LEAD last-beat rest: changed; every length rests its last beat (one beat =
//         round(steps / 4), 換算).
//     #23 DEVELOP Breakbeat extra-weight tables: removed; after filling Amen gaps only removes.
//     #24 Brazil chamada / entry internal landing fallback: removed (dead path; the role plays the
//         theme in that bar).
//     #25 Techno densify clears the window's theme GROOVE hits: 使用者裁示保留; the clearing has
//         no source.
//     #26 Gamelan angsel rest: changed to Hynson 2020 p.18; reyong + kendang rest one cycle,
//         kantilan + gong keep playing; voice mapping and cycle length 換算.
//     Round-5 notes on #26 (2026-11-30): the rest follows an angsel only when the angsel was
//         written (Hynson 2020 p.16 score, p.18 note 3: the rest comes after the angsel); a
//         locked cell is kept per cell, the other lanes of that step still rest.
//   Round-5 code rules (2026-11-30 / 2026-12-01; 論文 6.5 and 6.7 「第五輪壓力測試後的程式修正」;
//         rules, not numbered rulings):
//     R5-1 reporting: report only when the output changed, and always when it changed; every
//          cell the engine changed belongs to the phrase's one event (event bar, claimed /
//          set-up bar, next-bar step-0 landing, Gamelan rest bars). fillType / fillSteps only on
//          changed role bars (Electronic build landing exception). See the compose tail.
//     R5-2 landings follow fill notes: a landing that follows a role's fill notes is taken back
//          (cell restored) when that role wrote no fill note (put / boost with velocity > 0 on
//          an unlocked cell; a note on a cell the theme already had still counts as written).
//          Three landings may stand alone: Balkan (Kirilov 2021 p.59), India sam (原 #18),
//          Electronic build (使用者 2026-11-30 裁示（總表 28）). Breakbeat FOUNDATION follows
//          the GROOVE roll; Cuba and Brazil follow the role's own notes. See land().
//     R5-3 locks per cell: a lock covers one (role, voice, step) cell; every fill writer, the
//          landings and DEVELOP skip only that cell, the unlocked voices of the step follow
//          their own rule. Exception: the VARIATION / REST / GHOST / ACCENT overlay
//          (UniversalRhythmAUState.h) still keeps whole steps, because VARIATION moves a whole
//          step. See the lock rule above RoleLanes.
//     R5-4 DEVELOP kotekan add (Gamelan two-voice unit): allowed when both voices are empty on
//          that step and at least one of them is unlocked; a draw on the locked voice writes
//          the other voice; the locked cell is never written. See devUnitEmptyAt.
//     R5-5 Balkan lock check reads only the LEAD voice-1 cell (lane 0) at a step; a lock on
//          LEAD voice 2 does not block a voice-1 fill stroke. See runBalkan.
//     R5-6 Gamelan rest only after a written angsel (see #26 note above).
//   使用者 2026-11-30 裁示紀錄, the other items of the same register (總表 numbers of
//         pending_decisions.md; one line each; 論文處理 = paper / HTML only, no code here):
//     B1 (總表 23) one type switch at a stage boundary: accepted; the sources give no in-between
//        form (paper states the reason; code unchanged).
//     B2 (總表 24) more FILL can change fewer cells: accepted; a higher stage swaps to another
//        sourced form (e.g. Balkan Ivan Nikolov form from FILL 90% clears LEAD steps 10-13 (to bar end) and writes
//        10 / 13 + FOUNDATION 11 / 12; Cuba ponche -> rim shot, the rim shot reuses a lane-1 (voice 2) hit
//        the theme already has). Code unchanged.
//     B3 (總表 9) window at least 1 step: kept, 推桿對應，非文獻.
//     使用者 2026-11-30 裁示（總表 28）: Electronic build, FOUNDATION window already empty, only
//        the landing velocity changes: counts as a fill, velocity changed and reported (compose tail).
//     31 "taking part" = role FILL > 0, the theme has hits, length > 0 (joins()); 論文處理.
//     32 Smith 2021 ¶3.11 wording: the source thins the whole texture down to cue sounds; the
//        program only drops the kick. Rewritten in the Techno lines (the source does not
//        directly support kick-only).
//     33 Smith 2021 ¶4.6 8:4:2:1: 換算 (Electronic build sections).
//     34 Gamelan Seh one cycle = 2 bars: accepted, 換算.
//     35 Goldberg 2019 pp.74-75 last-step lead-in: citation kept, 譜例為圖片，文字未核實.
//     36 Goldberg 2019 p.95 Fig.4a: 部分核實（n=540 已核）.
//     37 DEVELOP weight table checked cell by cell against chapter 3: 論文處理.
//     38 Hockman year: 2014 kept (cover 2013); 論文處理.
//     39 Pryatna & Santosa: issue year 2020 (as cited here); 論文處理.
//     40 sources not obtained: citation kept, each marked 未核實 (here: Iler 2011, every page
//        cited, including Butler 2006 pages read via Iler; Kilroe-Smith 2010; Solberg 2014
//        pp.67-74 and pp.70-71; Pressing 1983 is not cited in this file).
//     41 no bibliographic record: each marked 查無; the Techno kick lowering amount stays
//        推桿對應，非文獻.
//     42 Rendón page numbers: 依 OCR，未對紙本 (Rendón 1991 p.13 / p.14 in the Cuba block).
//     43 Friberg 2002: VCV version only, journal text not obtained; 論文處理.
//     44 Matsuo 25%: 未核實 kept; 論文處理.
//     45 baseVariance wording matches the code values; 論文處理.
//     46 Algorithm_Paper appendix C synced into the three papers; 論文處理.
//     47 the two HTML files: style unchanged, text kept consistent; 論文處理.
//     48 four uncited references (8, 11, 14, 15) deleted; 論文處理.
//   有來源 (as WorldRhythm_Paper_zh.md 6.6; source in the comment of each style block):
//     West Africa: preparatory -> main échauffement -> break (Polak 2010 ¶138, ¶62), shares
//       5 : 4 : 1 (Polak 2010 ¶138), preparatory / main strokes (¶140, ¶141, ¶144),
//       accompaniment keeps playing (Polak 2010 note 38), start moving earlier (Pantaleoni 1972
//       p.72), louder (Kassa, Williams, Percussive Notes), break one whole bar (Polak 2010 ¶61),
//       12 / 16 native forms (Polak 2010 ¶146; djembefoley collection, Paul Nas et al.), dundun
//       line over the échauffement window (djembefoley collection). 8 / 6 / odd steps: no fill.
//     Balkan: last-step lead-in (Goldberg 2019 pp.74-75, 譜例為圖片，文字未核實; Goldberg 2020 p.388
//       Ex.5a), fill order by step frequency (Goldberg 2019 p.95 Fig.4a, 部分核實（n=540 已核）), optional fill strokes (Kisslinger 2021),
//       low upbeat on grid-14 step 12 (Goldberg 2019 p.92, drummer Dimov, Ex.7e, anacrusis at
//       positions 13-14; p.99), landing hyperbeat (Kirilov 2021 p.59), bar-end T D D T of drummer
//       Ivan Nikolov (Goldberg 2019 p.92 Ex.7e-g), roles LEAD = switch / FOUNDATION = beater (Goldberg
//       2019 p.96; Kilroe-Smith 2010 pp.58-59, 未核實), accents only on sourced positions (7 steps:
//       Kirilov 2021 pp.57-58, p.60 Table 2; 14 steps: Goldberg 2019 p.92 Ex.7e-g); fallback when
//       the event touched no window cell and left no landing = every taking-part role lands (Kirilov 2021 pp.57-59; Goldberg 2019
//       pp.95-96). Only 7 / 14 steps; every other length: no fill (查無).
//     Gamelan: LEAD angsel figures read from Yasa 2018 pp.88-90: 2 beats (Kemong p.88, one-
//       birama example p.90; 16 steps only), 4 beats (Jauk / Baris p.88; 8 / 16 steps); light =
//       no Seh, heavy = Baris Seh in the cycle before (Yasa p.88 "kurang berat"); no accent,
//       gong beat not played; Seh louder (Pryatna & Santosa 2020 p.82); at the angsel the
//       reyong (GROOVE voice 3) and kendang (LEAD voice 1) rest one gong cycle (2 bars, 換算),
//       the kantilan pair and the gong (LEAD voice 2) keep playing (Hynson 2020 p.18, Oyod-Oyod note 3). Other LEAD lengths:
//       no fill.
//     16 -> 12 step conversion by pulse names (Peñalosa, The Clave Matrix 2009/2010, via
//       Wikipedia "Clave (rhythm)" / "Tresillo"; Gómez et al. 2007, BRIDGES pp.99-108). Cuba and
//       Brazil only; every other length (8 and 6 included): no conversion, no fill.
//     Cuba: ponche without landing (Fernandez Denlinger 2016 p.10), abanico (Rendón 1991 p.13, 依 OCR，未對紙本;
//       Etudes p.12: roll on beat 4 into the next downbeat), rim shot fast (Etudes p.13; Bishop
//       2013; Rendón quarter = 2 steps, so tempo x 2), cierre (Fernandez Denlinger 2016 p.10),
//       tutti (Rendón, Etudes p.12 (Etude #1)), set-up only in the bar before the tutti (Etudes p.12),
//       3-2 shift by 8 steps (Moore 2012 p.93), clave direction (Rendón 1991 p.14; tie =
//       unknown -> no direction-dependent form).
//     Brazil: cut figures (De Assis 2003 p.50 batucada ending), start moving earlier (Paula 2003
//       pp.21-22), shortest one beat (Paula 2003 p.21), two-bar entry (De Assis 2003 p.24; Paula
//       2003 note 8 gives 4 or 8 beats), whole-ensemble answer (Paula 2003 p.20), chamada
//       (Gonçalves e Costa 2000 p.25 via Marcelino 2010 Figura 9), paradinha x..xxxx..... at
//       12 steps, repinique rests (Paula 2003 Anexo 2 p.40).
//     India: tihai over cycles, at most two bars (DigiTabla "Tihāī"), mukhra (Courtney 2003),
//       N = 3 mukhra + tihai (DigiTabla rupak page), rupak start matra 3 / 6 (Lipiczky 1985,
//       Musical Quarterly 71(2) p.163, via Wikipedia), bedam first then a stock pattern with
//       rests (Clayton 2000 pp.176-177), GROOVE with LEAD = korvai by all percussionists
//       (Narayanan; Sadie (ed.) 2000 New Grove p.210 via Humble 2002 p.32), tala step lengths 5-12 / 15 / 16
//       (Clayton 2000 Ex.5.1 pp.58-59; Humble 2002 p.28); 13 / 14 / 1-4 steps: no fill (查無).
//     Techno: velocity-lowered kick over the whole event bar (Solberg 2014 pp.70-71, 未核實; Smith 2025
//       p.424; amount 查無, 推桿對應), 4/4 grids only (other lengths: no Techno fill),
//       drop 1 / 2 beats / bar (Smith 2021 ¶3.11 = breaks of 1 / 2 beats / a bar in which the whole
//       texture thins down to cue sounds; here only the kick is dropped, so ¶3.11 gives the break
//       lengths, not kick-only; Iler 2011 pp.25-35, 未核實; Computer Music 2012), one
//       device per drop (Iler 2011 p.13 note 22, 未核實), pickups before beats 2 / 4 (Stroh 1997),
//       last-beat kick (Iler 2011 p.51, 未核實), densify (Iler 2011 pp.11-13, 未核實, Attack Magazine Roll 9,
//       Native Instruments 2024, Computer Music 2017, MusicRadar 2019). The single snare cue was
//       removed (exact step 查無, Smith 2021 ¶3.11 / ¶3.16 / ¶4.9).
//     Breakbeat: Amen bars 3 / 4 (16 steps only); the Hockman 2014 roll only on a 16-step
//       GROOVE (otherwise no fill).
// =============================================================================
namespace {

enum : int { kTL = 0, kFD = 1, kGR = 2, kLD = 3 };
enum : int { kStWA = 0, kStCuba = 1, kStBrazil = 2, kStBalkan = 3, kStIndia = 4, kStGamelan = 5,
             kStJazz = 6, kStElectronic = 7, kStBreakbeat = 8, kStTechno = 9 };

// Random-draw tags (event-level draws use role -1, per-role content uses the role).
enum : uint64_t { kRWaPick16 = 1, kRWaPick12, kRCuSetup, kRBrPick, kRBkPickup, kRInAlt, kRGaS,
                  kRGaK, kRElGap, kRTeKind, kRTeLen, kRBbPick, kRBbE };

// Velocities: 推桿對應, 非文獻 (no source gives fill velocities as numbers).
constexpr float kVelAccent = 1.0f, kVelNormal = 0.75f, kVelSoft = 0.5f;

// Bars a long form may take before its event: never bar 1 (index 0) or bar 5 (index 4),
// the theme bars (使用者 2026-11-30 裁示保留（原 #5）：限制無出處; same rule as DEVELOP).
inline bool claimableBar(int c) { return c >= 1 && c != 4; }

struct FillEvent {
    int bar = -1;
    bool heavy = false;
    int tier = 0;
    float beats = 0.0f;      // window length in beats (ur_phrase_fill_beats, continuous)
    int type = UR_FILL_TYPE_NONE;
    int variant = 0;         // style-specific form
    int claimBar = -1;       // bar before the event taken by a long form (-1 = none)
    int setupBar = -1;       // Cuba set-up fill bar (-1 = none)
    int param = 0;           // style-specific event-level number
    bool written = false;    // a window cell was touched (pass 1); a landing alone does not count
    // 2026-11-30 round 5 (landing follows notes): roles that wrote at least one fill note
    // (put / boost in pass 1, the cell not locked), and per role the landing's need:
    // -2 = no landing, -1 = the landing may stand alone (sourced or ruled: Balkan, India (原 #18),
    // Electronic build (使用者 2026-11-30 裁示（總表 28）)), >= 0 = kept only if that role wrote a
    // fill note (velocity > 0; a note on a cell the theme already had still counts). The cell under the
    // landing before it was written is kept so the landing can be taken back.
    uint8_t noteRoles = 0;
    uint8_t nbTouched = 0;   // roles whose step 0 of the landing bar a pass-1 window touched
    bool landedAny = false;
    int8_t landNeed[UR_NUM_ROLES] = {-2, -2, -2, -2};
    float landPrevVel[UR_NUM_ROLES] = {};
    int landPrevAcc[UR_NUM_ROLES] = {};
};

struct FillCtx {
    const URPatternSnapshot* base = nullptr;
    URPatternSnapshot* out = nullptr;
    const URLockMap* locks = nullptr;
    int bars = 0;
    int pass = 0;            // 0 = landings, 1 = windows (a window overrides a landing)
    int style = 0;
    float fill = 0.0f;       // global FILL 0...1 (continuous intensity)
    uint32_t fillSeed = 0;
    uint32_t roleSeed[UR_NUM_ROLES] = {};
    bool hasHits[UR_NUM_ROLES] = {};
    float part[UR_NUM_ROLES] = {};
    bool fast = false;
    float tempo = 0.0f;      // host / standalone BPM (Cuba converts it to Rendón's quarter note)
    int clave = 0;           // Cuba clave direction: +1 = 2-3, -1 = 3-2, 0 = unknown (no fill form
                             // that depends on the direction is used)
    bool used[UR_MAX_BARS] = {};
    FillEvent* ev = nullptr;
    int8_t type[UR_MAX_BARS][UR_NUM_ROLES] = {};
    int minStep[UR_MAX_BARS][UR_NUM_ROLES] = {};
};

int roleLen(const FillCtx& c, int r) {
    return std::clamp((int)c.out->roleLength[r], 0, UR_MAX_STEPS);
}

float evRand(const FillCtx& c, int bar, int role, uint64_t tag) {
    uint64_t h = ur_splitmix64(kTagFillVariant ^ kPhraseSeedSalt ^ (uint64_t)c.fillSeed);
    h = ur_splitmix64(h ^ (uint64_t)(int64_t)bar);
    h = ur_splitmix64(h ^ (uint64_t)(int64_t)c.style);
    h = ur_splitmix64(h ^ tag);
    if (role >= 0)
        h = ur_splitmix64(h ^ ((uint64_t)c.roleSeed[role] | ((uint64_t)(role + 1) << 32)));
    return (float)(h >> 40) / (float)(1ull << 24);
}

int pickWeighted(float u, const int* w, int n) {
    int sum = 0;
    for (int i = 0; i < n; i++) sum += w[i];
    float x = u * (float)sum;
    for (int i = 0; i < n; i++) {
        if (x < (float)w[i]) return i;
        x -= (float)w[i];
    }
    return n - 1;
}

/// The role takes part in this event: own FILL knob > 0, not silent in the theme.
/// 2026-11-29: no longer a random draw (the draw left FILL 100 without any fill whenever every
/// role the style's form uses missed it, e.g. Techno kick drop with FOUNDATION FILL 0.3).
/// The role knob now scales the role's fill intensity instead (VCV FillGenerator::
/// getRoleFillIntensity: role intensity = FILL x role factor; here the factor = role FILL).
bool joins(const FillCtx& c, int r) {
    if (r < 1 || r >= UR_NUM_ROLES || !c.ev) return false;
    return c.part[r] > 0.0f && c.hasHits[r] && roleLen(c, r) > 0;
}

/// Role fill intensity 0...1 = global FILL x role FILL (VCV getRoleFillIntensity shape).
float roleIntensity(const FillCtx& c, int r) {
    if (r < 0 || r >= UR_NUM_ROLES) return 0.0f;
    return clamp01(c.fill * c.part[r]);
}

/// Fill hit velocity scale (推桿對應, 非文獻; shape from VCV FillGenerator velocities
/// 0.5 + up to 0.4-0.5 x intensity). Intensity 1 = the written value unchanged.
float velScale(const FillCtx& c, int r) { return 0.6f + 0.4f * roleIntensity(c, r); }

bool anyJoins(const FillCtx& c) { return joins(c, kFD) || joins(c, kGR) || joins(c, kLD); }

bool canClaim(const FillCtx& c, int bar) {
    return claimableBar(bar) && bar < c.bars && c.ev && bar != c.ev->bar && !c.used[bar] && anyJoins(c);
}

int windowSteps(const FillCtx& c, int r) {
    const int L = roleLen(c, r);
    if (L <= 0) return 0;
    return std::clamp((int)lroundf((float)c.ev->beats * (float)L / 4.0f), 1, L);
}

/// Span position p (0...T-1) -> bar and step: the last T steps ending at the event bar's end;
/// when the event claimed the bar before and T > L, the first T - L steps sit at the end of
/// the claimed bar (2026-11-29 continuous span; T = 2L = the old two whole bars).
void spanAt(const FillEvent& e, int L, int T, int p, int& bar, int& st) {
    if (e.claimBar >= 0 && T > L) {
        const int x = T - L;
        if (p < x) { bar = e.claimBar; st = L - x + p; }
        else { bar = e.bar; st = p - x; }
    } else { bar = e.bar; st = L - T + p; }
}

/// 2026-11-29 continuous span steps: the window in steps, up to 2L when a long form took the
/// bar before (heavy FILL 75-100% grows 4 -> 8 beats).
int spanSteps(const FillCtx& c, int r) {
    const int L = roleLen(c, r);
    if (L <= 0) return 0;
    const int maxT = c.ev->claimBar >= 0 ? 2 * L : L;
    return std::clamp((int)lroundf(c.ev->beats * (float)L / 4.0f), 1, maxT);
}

void touch(FillCtx& c, int r, int bar, int st) {
    c.type[bar][r] = (int8_t)c.ev->type;
    if (st < c.minStep[bar][r]) c.minStep[bar][r] = st;
    c.ev->written = true;
    if (st == 0 && c.bars > 0 && bar == (c.ev->bar + 1) % c.bars) c.ev->nbTouched |= (uint8_t)(1u << r);
}

/// Silence [from, to) of role r in bar `bar` (all lanes). Pass 1 only; locked cells kept per
/// cell (the unlocked lanes of the same step are still silenced).
void clearRange(FillCtx& c, int r, int bar, int from, int to) {
    if (c.pass != 1 || r == kTL || bar < 0 || bar >= c.bars) return;
    RoleLanes L;
    if (!roleLanes(c.out, c.locks, r, bar, L)) return;
    from = std::max(from, 0);
    to = std::min(to, L.len);
    for (int st = from; st < to; st++) {
        bool any = false;
        for (int i = 0; i < L.n; i++) {
            if (L.lk(i, st)) continue;
            L.ln[i].vel[st] = 0.0f; L.ln[i].acc[st] = 0;
            any = true;
        }
        if (any) touch(c, r, bar, st);
    }
}

/// One hit. Pass 1 only; a locked cell (this lane, this step) is kept; lane clamped to the
/// role's lanes. A lock on another lane of the step does not block this lane.
void put(FillCtx& c, int r, int bar, int st, int lane, float vel, bool accent) {
    if (c.pass != 1 || r == kTL || bar < 0 || bar >= c.bars) return;
    RoleLanes L;
    if (!roleLanes(c.out, c.locks, r, bar, L)) return;
    if (st < 0 || st >= L.len) return;
    lane = std::clamp(lane, 0, L.n - 1);
    if (L.lk(lane, st)) return;
    L.ln[lane].vel[st] = storeVelocity(vel * velScale(c, r));   // 2026-11-29 continuous intensity
    L.ln[lane].acc[st] = accent ? 1 : 0;
    touch(c, r, bar, st);
    if (L.ln[lane].vel[st] > 0.0f) c.ev->noteRoles |= (uint8_t)(1u << r);
}

constexpr int kLandAlone = -1;   // landing need: may stand alone (see FillEvent::landNeed)

/// Landing: lane 0 accent on step 0 of the bar after the event (last bar -> bar 1).
/// Pass 0 only, so a window written in pass 1 always wins. Does not set fillType.
/// `needRole`: the role whose fill notes the landing follows, or kLandAlone.
/// 2026-11-30 round 5 (論文 6.5「落點與退路」: a landing follows the fill notes; three landings
/// may stand alone: Balkan, India sam, Electronic build; the Balkan-only fallback runs only when
/// the event touched no window cell and left no landing): a landing that follows notes is
/// taken back after pass 1 when `needRole` wrote no fill note (e.g. every window cell locked).
/// A note written on a cell the theme already had still counts as written, so that landing
/// stays. Before, land() also marked the event as written, so a lone landing was played in
/// styles without a sourced lone landing.
void land(FillCtx& c, int r, int needRole) {
    if (c.pass != 0 || r == kTL || c.bars <= 0) return;
    const int nb = (c.ev->bar + 1) % c.bars;
    RoleLanes L;
    if (!roleLanes(c.out, c.locks, r, nb, L) || L.len <= 0 || L.lk(0, 0)) return;   // the landing cell
    FillEvent& e = *c.ev;
    if (e.landNeed[r] == -2) {
        e.landPrevVel[r] = L.ln[0].vel[0];
        e.landPrevAcc[r] = (int)L.ln[0].acc[0];
        e.landNeed[r] = (int8_t)needRole;
    } else if (needRole == kLandAlone) {
        e.landNeed[r] = (int8_t)kLandAlone;
    }
    L.ln[0].vel[0] = storeVelocity(kVelAccent);
    L.ln[0].acc[0] = 1;
    e.landedAny = true;
}

/// Landing after the role's own fill notes.
void land(FillCtx& c, int r) { land(c, r, r); }

/// After pass 1: take back each landing whose role of need wrote no fill note, unless a pass-1
/// window has since written that cell.
void undoLonelyLandings(FillCtx& c) {
    FillEvent& e = *c.ev;
    if (c.bars <= 0) return;
    const int nb = (e.bar + 1) % c.bars;
    for (int r = kFD; r <= kLD; r++) {
        const int need = e.landNeed[r];
        if (need < 0) continue;
        if (e.noteRoles & (1u << need)) continue;
        if (e.nbTouched & (1u << r)) continue;
        RoleLanes L;
        if (!roleLanes(c.out, c.locks, r, nb, L) || L.len <= 0 || L.lk(0, 0)) continue;
        L.ln[0].vel[0] = e.landPrevVel[r];
        L.ln[0].acc[0] = (decltype(L.ln[0].acc[0]))e.landPrevAcc[r];
        e.landNeed[r] = -2;
    }
    e.landedAny = false;
    for (int r = kFD; r <= kLD; r++) if (e.landNeed[r] != -2) e.landedAny = true;
}

/// Existing hits in [from, to) louder (+0.25 x velScale, 2026-11-29; 推桿對應, 非文獻) and
/// accented. Pass 1 only; locked cells kept per cell.
void boost(FillCtx& c, int r, int bar, int from, int to) {
    if (c.pass != 1 || r == kTL || bar < 0 || bar >= c.bars) return;
    RoleLanes L;
    if (!roleLanes(c.out, c.locks, r, bar, L)) return;
    const float add = 0.25f * velScale(c, r);
    from = std::max(from, 0);
    to = std::min(to, L.len);
    for (int st = from; st < to; st++) {
        bool any = false;
        for (int i = 0; i < L.n; i++) {
            if (L.lk(i, st) || !(L.ln[i].vel[st] > 0.0f)) continue;
            L.ln[i].vel[st] = storeVelocity(L.ln[i].vel[st] + add);
            L.ln[i].acc[st] = 1;
            any = true;
        }
        if (any) { touch(c, r, bar, st); c.ev->noteRoles |= (uint8_t)(1u << r); }
    }
}

// Numbering in this file: lane n counts from 0, voice n counts from 1, so lane 0 = voice 1
// (論文 / CLAUDE.md 第 1 聲部), lane 1 = voice 2 (第 2 聲部), lane 2 = voice 3 (第 3 聲部).
// Pattern strings: one char per step of a grid G = strlen. A hit on grid step g lands on role
// step g x L / G and only if that is a whole number; otherwise the pattern does not fit.
//   '.' rest   'T' lane 0 normal   'S' lane 1 normal   'B' bass, lane 0 normal (notation-to-lane mapping = 換算, 原 #15, 使用者 2026-11-30 裁示)
//   'A' lane 0 accent   'R' rim shot = lane 1 accent (notation-to-lane mapping = 換算, 原 #15, 使用者 2026-11-30 裁示)
//   'F' flam on lane 0 (lane 0 accent + lane 1 soft)   'G' flam on lane 1 (lane 1 accent + lane 0 soft)
//   'L' roll start = lane 0 accent + lane 1 soft   'r' roll = both lanes soft
//   'b' roll = both lanes normal   (roll / flam as two lanes = 換算, 原 #6, 使用者 2026-11-30 裁示. Digard et al. 2022: a flam
//   is one softer grace note slightly ahead of the main note on the same drum, two strikes.
//   The snapshot grid has one hit per lane per step and no sub-step field, so that form cannot
//   be written; kept as 換算 (old #6).)
bool patternFits(const char* p, int L) {
    const int G = (int)strlen(p);
    if (G <= 0 || L <= 0) return false;
    for (int g = 0; g < G; g++)
        if (p[g] != '.' && ((g * L) % G) != 0) return false;
    return true;
}

// 2026-12-01 (r9): a fill that clears before it writes only clears when at least one of its own
// notes can be written. Before, a figure whose every note cell was locked still cleared the
// unlocked cells around it (e.g. Cuba rim shot with LEAD voice 2 step 14 locked: LEAD step 14 to
// the bar end was silenced and a rim shot that cannot be heard was reported). Rule: a role that
// cannot write one note of the figure skips that figure (no clear, no report, no landing). The
// helpers below read only the lock map, so pass 0 (landings) and pass 1 (windows) agree.

/// Cell (lane clamped to the role's lanes, as in put) can take a note: inside the role, unlocked.
bool cellFree(const FillCtx& c, int r, int bar, int st, int lane) {
    if (r == kTL || bar < 0 || bar >= c.bars) return false;
    RoleLanes L;
    if (!roleLanes(c.out, c.locks, r, bar, L) || st < 0 || st >= L.len) return false;
    return !L.lk(std::clamp(lane, 0, L.n - 1), st);
}

/// At least one note of pattern character `ch` (writePattern / putChar mapping) can be written.
bool charWritable(const FillCtx& c, int r, int bar, int st, char ch) {
    switch (ch) {
        case 'T': case 'B': case 'A': case 's': return cellFree(c, r, bar, st, 0);
        case 'S': case 'R': return cellFree(c, r, bar, st, 1);
        case 'F': case 'L': case 'G': case 'r': case 'b':
            return cellFree(c, r, bar, st, 0) || cellFree(c, r, bar, st, 1);
        default: return false;
    }
}

/// At least one note of pattern `p` (grid strlen(p), same placement as writePattern) on a role
/// step >= `fromStep` can be written.
bool patternWritable(const FillCtx& c, int r, int bar, const char* p, int fromStep = 0) {
    const int G = (int)strlen(p);
    const int L = roleLen(c, r);
    if (G <= 0 || L <= 0) return false;
    for (int g = 0; g < G; g++) {
        if (p[g] == '.' || ((g * L) % G) != 0) continue;
        const int st = g * L / G;
        if (st >= fromStep && charWritable(c, r, bar, st, p[g])) return true;
    }
    return false;
}

/// Clears from grid step `clearFromG` (rounded up) to the bar end, then writes the pattern.
/// Caller checks patternFits first. Returns false and changes nothing when no note of the
/// pattern can be written (2026-12-01 r9, see above).
bool writePattern(FillCtx& c, int r, int bar, const char* p, int clearFromG) {
    const int G = (int)strlen(p);
    const int L = roleLen(c, r);
    if (G <= 0 || L <= 0) return false;
    if (!patternWritable(c, r, bar, p)) return false;
    clearRange(c, r, bar, (clearFromG * L + G - 1) / G, L);
    for (int g = 0; g < G; g++) {
        if (p[g] == '.' || ((g * L) % G) != 0) continue;
        const int st = g * L / G;
        switch (p[g]) {
            case 'T': case 'B': put(c, r, bar, st, 0, kVelNormal, false); break;
            case 'S': put(c, r, bar, st, 1, kVelNormal, false); break;
            case 'A': put(c, r, bar, st, 0, kVelAccent, true); break;
            case 'R': put(c, r, bar, st, 1, kVelAccent, true); break;
            case 'F': case 'L': put(c, r, bar, st, 0, kVelAccent, true); put(c, r, bar, st, 1, kVelSoft, false); break;
            case 'G': put(c, r, bar, st, 1, kVelAccent, true); put(c, r, bar, st, 0, kVelSoft, false); break;
            case 'r': put(c, r, bar, st, 0, kVelSoft, false); put(c, r, bar, st, 1, kVelSoft, false); break;
            case 'b': put(c, r, bar, st, 0, kVelNormal, false); put(c, r, bar, st, 1, kVelNormal, false); break;
            default: break;
        }
    }
    return true;
}

/// One pattern character on one role step (same mapping as writePattern, plus 's' = lane 0
/// soft), velocity x `mul` (2026-11-29, West Africa crescendo / Balkan grid-14 forms).
void putChar(FillCtx& c, int r, int bar, int st, char ch, float mul) {
    switch (ch) {
        case 'T': case 'B': put(c, r, bar, st, 0, kVelNormal * mul, false); break;
        case 's': put(c, r, bar, st, 0, kVelSoft * mul, false); break;
        case 'S': put(c, r, bar, st, 1, kVelNormal * mul, false); break;
        case 'A': put(c, r, bar, st, 0, kVelAccent * mul, true); break;
        case 'R': put(c, r, bar, st, 1, kVelAccent * mul, true); break;
        case 'F': put(c, r, bar, st, 0, kVelAccent * mul, true); put(c, r, bar, st, 1, kVelSoft * mul, false); break;
        case 'G': put(c, r, bar, st, 1, kVelAccent * mul, true); put(c, r, bar, st, 0, kVelSoft * mul, false); break;
        default: break;
    }
}

/// Theme step has a hit (any lane of role r), or the cell the stroke would be written to
/// (lane `lane`) is locked. Reads the theme (before DEVELOP / overlays), so the result does not
/// change with GHOST passes. 2026-12-01: the lock is checked per cell (only the written lane); a
/// lock on another lane of the step no longer makes the step busy.
bool themeBusy(const FillCtx& c, int r, int bar, int st, int lane) {
    if (!c.base || bar < 0 || bar >= UR_MAX_BARS || st < 0 || st >= UR_MAX_STEPS) return true;
    for (int v = 0; v < ur_role_voice_count(r); v++) {
        const int slot = ur_voice_slot(r, v);
        if (c.base->velocity[bar][slot][st] > 0.0f) return true;
        if (v == lane && c.locks && c.locks->locked[bar][slot][st]) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// 2026-11-29 16-step -> role-step conversion by pulse name (Cuba + Brazil only).
// Sources (two research files agree on 12 steps): Peñalosa, The Clave Matrix (2009/2010) via
// Wikipedia "Clave (rhythm)" / "Tresillo" (4/4 and 12/8 share pulse names: 1 e & a <-> 1 & a);
// Gómez et al. 2007, BRIDGES pp.99-108 (ternarization by counter-clockwise snapping = round
// down). 16-step d, beat b = d / 4, position s = d % 4:
//   12 steps: s 0 -> 3b, s 1 (e) -> 3b (merged into the beat head, Gómez round-down),
//             s 2 (&) -> 3b + 1, s 3 (a) -> 3b + 2. Checked: son clave 0,3,6,10,12 -> 0,2,4,7,9.
//   16 steps: unchanged.
//   Every other length (8, 6, 4, 5, 7, ...): no conversion, the role writes nothing (查無).
//   2026-11-29 integration: the 8-step rule (heads and & only) and the 6-step rule (12-step
//   result every other step) are removed. Gómez et al. 2007 only treat 16 <-> 12 / 8 <-> 6
//   ternarization starting from a 16- or 8-pulse source, the research note says "16->8：論文
//   未涵蓋", and 12 -> 6 every other step appears in no source. The old whole-pattern fit rule
//   for other lengths (with landing-only fallback) had no source either and is removed.
// Two hits merged on one step: the stronger one stays (accent > normal > soft). Source:
// Gillick et al. 2019, ICML, §3.2 p.3 ("if multiple hits on the same drum category map to the
// same timestep, we keep the loudest one").
// ---------------------------------------------------------------------------------------------
int map16(int d, int L) {
    if (d < 0 || d >= 16) return -1;
    switch (L) {
        case 16: return d;
        case 12: { const int b = d / 4, s = d % 4; return s <= 1 ? 3 * b : 3 * b + s - 1; }
        default: return -1;
    }
}

bool pulseMapped(int L) { return L == 16 || L == 12; }

int charStrength(char ch) {
    switch (ch) {
        case 'A': case 'R': case 'F': case 'G': case 'L': return 3;
        case 'b': return 2;
        case 'T': case 'S': case 'B': return 1;
        case 'r': return 0;
        default: return -1;
    }
}

/// Converts a 16-step pattern to `L` role steps (out = L chars + NUL). Returns false when the
/// pattern cannot be placed (no hit survives, or a length other than 16 / 12).
/// `clearFromG` -> `clearFrom` in role steps.
bool convert16(const char* p, int L, char* out, int clearFromG, int& clearFrom) {
    if (L <= 0 || L > UR_MAX_STEPS || (int)strlen(p) != 16) return false;
    for (int i = 0; i < L; i++) out[i] = '.';
    out[L] = 0;
    if (!pulseMapped(L)) return false;
    bool any = false;
    for (int g = 0; g < 16; g++) {
        if (p[g] == '.') continue;
        const int t = map16(g, L);
        if (t < 0) continue;
        if (charStrength(p[g]) > charStrength(out[t])) out[t] = p[g];
        any = true;
    }
    clearFrom = L;
    for (int g = clearFromG; g < 16; g++) {        // first role step a grid step >= clearFromG reaches
        const int t = map16(g, L);
        if (t >= 0 && t < clearFrom) clearFrom = t;
    }
    if (clearFrom == L) clearFrom = std::min(L, (clearFromG * L + 15) / 16);
    return any;
}

/// Pulse-name pattern write (Cuba / Brazil). `cropFrom` >= 0: role steps before
/// it are dropped from the pattern and the clear starts there (Brazil window). Returns false
/// (nothing cleared or written) when no note of the converted pattern can be written.
bool writeMapped(FillCtx& c, int r, int bar, const char* p, int clearFromG, int cropFrom = -1) {
    const int L = roleLen(c, r);
    char q[UR_MAX_STEPS + 1];
    int from = 0;
    if (!convert16(p, L, q, clearFromG, from)) return false;
    if (cropFrom >= 0) {
        for (int i = 0; i < std::min(cropFrom, L); i++) q[i] = '.';
        from = std::clamp(cropFrom, 0, L);
        bool any = false;
        for (int i = from; i < L; i++) if (q[i] != '.') any = true;
        if (!any) return false;
    }
    return writePattern(c, r, bar, q, from);
}

// ---------------------------------------------------------------------------------------------
// West Africa (djembe). Sources: Polak 2010 ¶61 (the break takes one whole bar); djembefoley
// community break collection, Paul Nas et al. (the variants below: 16 steps 5, 12 steps 4;
// their counts in the collection are used as pick weights).
// Light and heavy: LEAD replaces the whole bar with a break; échauffement in the bar before
// (2026-11-29: from any FILL > 0, start moving earlier with FILL, see below). No landing (the
// break itself ends the phrase). GROOVE, and FOUNDATION in the break bar, keep the theme
// (2026-11-29: sourced, Polak 2010 note 38).
// ---------------------------------------------------------------------------------------------
const char* const kWaBreak16[5] = {
    "F.TT.T.TT.T.T...", "F.TT.T.TT.SSS...", "G.TT.T.TT.T.T...",
    "F.TT.T.BS.S.SS.B", "S.S.SS.BS.S.SS..",
};
const int kWaBreak16W[5] = {13, 10, 3, 3, 3};
const char* const kWaBreak12[4] = {"FTTTT.TT.T..", "F.TT.TT.TT..", "SSTSSS......", "G.TT.TT.TT.."};
const int kWaBreak12W[4] = {7, 7, 7, 4};
// Dundun (dununba) during the échauffement, djembefoley community collection (Paul Nas et al.,
// BOX notation, djembefoley.ca african-rhythms.pdf; community transcriptions, not peer reviewed):
//   16 steps: the "Echauffement" dununba line of Adjos, Kassa and Lolo (same line in all three).
//   12 steps: the échauffement dununba line of Balan Sondé, Bandogialli, Dunumbè, G'Beredu, Kadan,
//     Könöwoulen I / II and Takonany; the collection's Dununba note: "switching to continuous
//     (.oo.oo.oo.oo) during the echauffement".
const char* const kWaHeatFd16 = ".B.B.B.BB.B.B.BB";
const char* const kWaHeatFd12 = ".BB.BB.BB.BB";

// 2026-11-29 rewrite (research file "fill_research_westafrica_2026-11-29"; user ruling "FILL
// 不能分段"). Before: the break was always one whole bar, the break form was a seed draw (and
// the seed is renewed whenever FILL moves > 0.04, so dragging FILL swapped forms at random),
// only LEAD velocity followed FILL, and the échauffement bar appeared only above 75%.
//   有來源:
//     - Order before the break: preparatory échauffement -> main échauffement -> break
//       (Polak 2010, MTO 16.4, ¶138, ¶62). 2026-11-29 third pass: the main échauffement is the
//       densest part; there is no separate "fastest subdivision" phase in Polak (the old third
//       phase is removed).
//     - Phase shares (2026-11-29 third pass): Polak 2010 ¶138, sumalen = pre-échauffement
//       5 cycles (43-47), main échauffement 4 cycles (48-51), final break 1 cycle (52), i.e.
//       5 : 4 : 1. The break keeps its own whole bar (¶61, the "1"); the FILL window before it
//       is split preparatory : main = 5 : 4 (main = round(4/9 of the window), at least one
//       step so a short window still reaches the main part next to the break; this rounding
//       is 推桿對應，非文獻).
//     - Preparatory: lead adds an extra stroke right after beats 2 and 4 (heard as a flam,
//       ¶140) and plays bass on the beats (¶144). Main: an extra stroke on every beat (¶141).
//       Step positions are the research file's conversion of the text (no score in Polak):
//       16 steps `B...F...B...F...` / `F...F...F...F...`, 12 steps `B..F..B..F..` / `F..F..F..F..`.
//     - The échauffement start moves earlier step by step as FILL rises (Pantaleoni 1972 p.72).
//     - Getting louder until the call (Kassa "All parts gradually louder until call is
//       sounded", Williams, Percussive Notes).
//     - FOUNDATION dundun changes together with the lead échauffement (2026-11-29 third pass):
//       djembefoley collection (Paul Nas et al.), G'Beredu: the dundun plays `.BB.BB.BB.BB`
//       when the djembe échauffement enters (or already before); Takonany: "Sangban / Dun Dun
//       echauffement" together; Djagbè: the "Dun Dun echauffement" line changes inside the bar
//       where the djembe enters. So the dundun line covers the whole window, not only the main
//       part.
//     - The break stays one whole bar (Polak 2010 ¶61). The accompaniment keeps playing during
//       the break (Polak 2010 note 38): GROOVE and FOUNDATION keep the theme.
//     - 12 and 16 steps each use their own native forms (Polak 2010 ¶146); no 16 -> 12
//       conversion.
//     - FOUNDATION dundun line during the échauffement (2026-11-29 second pass): djembefoley
//       collection, see kWaHeatFd16 / kWaHeatFd12 (16: Adjos, Kassa, Lolo; 12: Balan Sondé and
//       seven more, plus the Dununba note "continuous (.oo.oo.oo.oo) during the echauffement").
//   推桿對應，非文獻: FILL -> échauffement length (heavy: FILL x one bar; light: half of that);
//     crescendo amount 0.6 -> 1.0 across the window.
//   使用者 2026-11-30 裁示保留（原 #7）：選法無出處，只在有出處的幾種中挑一種 (2026-11-29 third pass): break form choice = weighted pick by
//     a hash of the theme pattern. Polak 2010 ¶61 names a generic final break shared by about
//     a third of the repertoire, but the research notes do not have its exact strokes, so it
//     cannot replace the hash pick yet.
//   No source: 8 / 6 / odd step lengths -> no fill at all (2026-11-29 third pass; before:
//     landing only, which also had no source). planWA sets the type to NONE so the generic
//     landing fallback does not fire either.
bool waNative(int L) { return L == 16 || L == 12; }

void planWA(FillCtx& c, FillEvent& e) {
    e.type = UR_FILL_TYPE_WA_BREAK;
    const bool any = (joins(c, kLD) && waNative(roleLen(c, kLD))) || (joins(c, kFD) && waNative(roleLen(c, kFD)));
    // 8 / 6 / odd steps: 查無 -> no fill (not even the landing fallback).
    if (!any) { e.type = UR_FILL_TYPE_NONE; return; }
    if (canClaim(c, e.bar - 1)) e.claimBar = e.bar - 1;
}

/// Weighted break pick from a hash of the theme (all roles, all bars): no FILL / fill seed
/// input, so moving FILL never swaps the form.
float waThemeDraw(const FillCtx& c) {
    uint64_t h = ur_splitmix64(0x5741425245414bull);   // "WABREAK"
    if (c.base) {
        for (int b = 0; b < UR_MAX_BARS; b++)
            for (int s = 0; s < UR_NUM_VOICE_SLOTS; s++)
                for (int st = 0; st < UR_MAX_STEPS; st++)
                    if (c.base->velocity[b][s][st] > 0.0f)
                        h = ur_splitmix64(h ^ (uint64_t)((b * UR_NUM_VOICE_SLOTS + s) * UR_MAX_STEPS + st + 1));
    }
    return (float)(h >> 40) / (float)(1ull << 24);
}

void runWA(FillCtx& c) {
    FillEvent& e = *c.ev;
    const float h = e.heavy ? c.fill : 0.5f * c.fill;
    if (e.claimBar >= 0) {
        for (int r : {kFD, kLD}) {
            if (!joins(c, r)) continue;
            const int L = roleLen(c, r);
            if (!waNative(L)) continue;
            const int E = std::clamp((int)lroundf(h * (float)L), 0, L);
            if (E <= 0) continue;
            // Preparatory : main = 5 : 4 (Polak 2010 ¶138; the break bar after it is the "1").
            // Main sits next to the break and gets at least one step (rounding = 推桿對應，非文獻).
            const int nMain = std::clamp(std::max(1, (int)lroundf((float)E * 4.0f / 9.0f)), 0, E);
            const int start = L - E, prepEnd = start + (E - nMain);
            // Crescendo amount 0.6 -> 1.0 = 推桿對應，非文獻 (crescendo itself: Kassa, Williams).
            auto mul = [&](int st) { return 0.6f + 0.4f * (float)(st - start + 1) / (float)E; };
            if (r == kLD) {
                const char* prep = L == 16 ? "B...F...B...F..." : "B..F..B..F..";
                const char* mainP = L == 16 ? "F...F...F...F..." : "F..F..F..F..";
                for (int st = start; st < L; st++) {
                    const char ch = st < prepEnd ? prep[st] : mainP[st];
                    if (ch != '.') putChar(c, r, e.claimBar, st, ch, mul(st));
                }
            } else {
                // Dundun changes with the lead échauffement start (djembefoley G'Beredu,
                // Takonany, Djagbè), i.e. over the whole window.
                const char* fd = L == 16 ? kWaHeatFd16 : kWaHeatFd12;
                // 2026-12-01 r9: no dundun note of the window can be written -> no clear.
                if (!patternWritable(c, r, e.claimBar, fd, start)) continue;
                clearRange(c, r, e.claimBar, start, L);
                for (int st = start; st < L; st++)
                    if (fd[st] != '.') putChar(c, r, e.claimBar, st, fd[st], mul(st));
            }
        }
    }
    if (joins(c, kLD)) {
        const int L = roleLen(c, kLD);
        const float u = waThemeDraw(c);
        if (L == 16) writePattern(c, kLD, e.bar, kWaBreak16[pickWeighted(u, kWaBreak16W, 5)], 0);
        else if (L == 12) writePattern(c, kLD, e.bar, kWaBreak12[pickWeighted(u, kWaBreak12W, 4)], 0);
        // Other LEAD lengths: 查無 -> no break and no landing (2026-11-29 third pass).
    }
}

// ---------------------------------------------------------------------------------------------
// Cuba. Sources: Rendón 1991 (abanico p.13, clave p.14); Rendón, Etudes for Latin Percussion
// Ensemble (Etudes) p.12 (Etude #1: break, abanico after the break, set-up fill before a break,
// quarter note = 110, open 9-stroke roll), p.13 (quarter note = 180: rim shot instead of the
// abanico); Bishop 2013 (rim shot at fast tempos); Moore 2012 p.93 (Efecto 15, 2-3 and 3-2
// charts: the 3-2 chart is the 2-3 chart read 8 steps later, i.e. the figure moves 8 steps
// earlier across the bar line; 3-2 row 1 = 2-3 row 1 second half + 2-3 row 2 first half, the
// 2-3 row 1 first half is not in the 3-2 chart, and the 3-2 landing is on row 2 step 8);
// Fernandez Denlinger 2016 p.10 (ponche, cierre).
// Grid: Rendón writes the clave over two 4/4 bars, so one Rendón quarter note = 2 of the 16
// steps (set-up 13 / 14, abanico roll 14-15, Etude #1 tutti all use this). The engine beat is
// 4 steps (beatsPerBar 4), so Rendón's quarter-note tempo = 2 x engine BPM.
// Clave direction: from TIMELINE bar 1 when it has 16 steps, matched against son / rumba clave;
// 3-2 = first half has three notes, second half two (Rendón 1991 p.14). Tie, or TIMELINE not
// 16 steps: unknown (no source for a default direction or for this tie rule: 使用者 2026-11-30 裁示保留（原 #21）：文獻沒有處理平手)
// -> only forms that do not depend on the direction (ponche, rim shot, cierre).
// Not used: quinto fills, Moore efecto 15.
// 2026-11-29: 12-step roles use the pulse-name conversion (map16). Other LEAD lengths (1-11,
// 13, 14, 15; 8 and 6 removed in the integration pass: 16 -> 8 and 12 -> 6 查無): no fill (no
// landing either); a role in the tutti with such a length is left out.
// ---------------------------------------------------------------------------------------------
const char* const kCuSetup       = ".............AT.";   // Etudes p.12: hits 13 (accent), 14
const char* const kCuAbanicoFast = "..............R.";   // Etudes p.13: rim shot on beat 4 = step 14 (0-based), lane 1 = voice 2
const char* const kCuTutti23a    = "T.T.T...T.T.T...";   // Rendón, Etudes p.12 (Etude #1), 2-3, bar 1
const char* const kCuTutti23b    = "T...T.T...T.T.A.";   // bar 2
// 3-2: 使用者 2026-11-30 裁示（原 #20）：照 Moore 2012 p.93 把 2-3 兩小節字串位移 8 步。
// Linear shift across the two bars (not a per-bar rotation), same direction as Moore's charts:
// 3-2 bar 1 = 2-3 bar 1 steps 8-15 + 2-3 bar 2 steps 0-7; 3-2 bar 2 = 2-3 bar 2 steps 8-15, then
// rest. 2-3 bar 1 steps 0-7 fall before the window and are dropped (Moore's 3-2 chart likewise
// does not contain the 2-3 row 1 first half). The LEAD endings (abanico / rim shot) shift with
// the figure. The landing stays the engine's next-bar step 0.
const char* const kCuTutti32a    = "T.T.T...T...T.T.";   // 3-2, bar 1
const char* const kCuTutti32b    = "..T.T.A.........";   // bar 2
const char* const kCuTutti23bLeadSlow = "T...T.T...T.T.Lb";
const char* const kCuTutti23bLeadFast = "T...T.T...T.T.R.";
const char* const kCuTutti32bLeadSlow = "..T.T.Lb........";
const char* const kCuTutti32bLeadFast = "..T.T.R.........";

/// +1 = 2-3, -1 = 3-2, 0 = unknown (tie or TIMELINE not 16 steps).
int detectClave(const URPatternSnapshot* base) {
    if (!base || base->roleLength[kTL] != 16) return 0;
    bool hit[16] = {};
    for (int v = 0; v < ur_role_voice_count(kTL); v++) {
        const int slot = ur_voice_slot(kTL, v);
        for (int st = 0; st < 16; st++) if (base->velocity[0][slot][st] > 0.0f) hit[st] = true;
    }
    static const int s32[2][5] = {{0, 3, 6, 10, 12}, {0, 3, 7, 10, 12}};
    static const int s23[2][5] = {{2, 4, 8, 11, 14}, {2, 4, 8, 11, 15}};
    int best32 = 0, best23 = 0;
    for (int k = 0; k < 2; k++) {
        int a = 0, b = 0;
        for (int i = 0; i < 5; i++) { a += hit[s32[k][i]]; b += hit[s23[k][i]]; }
        best32 = std::max(best32, a);
        best23 = std::max(best23, b);
    }
    return best23 > best32 ? 1 : (best32 > best23 ? -1 : 0);   // tie -> 0 = unknown: 使用者 2026-11-30 裁示保留（原 #21）：文獻沒有處理平手
}

// 2026-11-29 ladder, second pass (user rule "沒有文獻就不能加"; research note
// deepres_cuba_brazil A1-A5). FILL picks a stage; the order of the stages and the FILL ->
// stage mapping = 推桿對應, 非文獻. What each stage is and where it sits follows the sources:
//   ponche: one accent on beat 4 = step 14, then time (Fernandez Denlinger 2016 p.10; the
//     score shows no landing accent after it, so none is written).
//   abanico: Rendón 1991 p.13 `............A.rb` (3-2) / `...........A..rb` (2-3), a roll used
//     "to lead the band into the next section", tied to the accented downbeat (Etudes p.12).
//     The roll is always one Rendón quarter note = steps 14-15; it does not grow or shrink.
//     At quarter note = 110 Rendón plays it as an open 9-stroke roll (Etudes p.12). The roll is
//     written as roll steps (two lanes per step = 換算, 原 #6 (Digard et al. 2022: one drum, grace notes)); the number of strokes
//     inside the quarter note is not shown by it.
//   rim shot: at fast tempos the abanico is replaced by a rim shot on beat 4 (Etudes p.13;
//     Bishop 2013). Fast = Rendón quarter-note tempo (2 x engine BPM) >= 145: Rendón gives only
//     two tempos, 110 (abanico) and 180 (rim shot); 145 is a threshold setting, 非文獻. Etudes
//     p.13 also keeps a 5- or 7-stroke abanico at the fast tempo when the timbalero moves to the
//     mambo bell; the engine has no "mambo bell" state, so that case is not used.
//   cierre: one-bar `........T..T..rb` + landing (Fernandez Denlinger 2016 p.10).
//   tutti (break) + set-up: the two-bar Etude #1 break (Rendón, Etudes p.12; 3-2 shifted 8
//     steps, Moore 2012 p.93), its LEAD ends with the abanico (slow) or rim shot (fast) that
//     leads back into time (Etudes p.12, p.13). The set-up fill sits in the bar before the
//     break ("helps set up the upcoming breaks", Etudes p.12): steps 13 / 14 of that bar, 16
//     LEAD steps and slow tempo only, and only when that bar is free (else the break comes
//     without it). The set-up is no longer a stage of its own: without a following break the
//     source gives it no use.
// Light events stop at the first abanico / rim shot. A stage that gives the same steps as the
// one before it at the LEAD length is skipped.
// Direction-dependent forms (abanico, tutti) need a known clave direction.
enum : int { kCuStPonche = 0, kCuStAbanico, kCuStRim, kCuStCierre, kCuStTutti };
const char* const kCuPonche   = "..............A.";
const char* const kCuCierre   = "........T..T..rb";
const char* const kCuAbanico32 = "............A.rb";   // Rendón 1991 p.13, 3-2
const char* const kCuAbanico23 = "...........A..rb";   // Rendón 1991 p.13, 2-3

/// Rendón's quarter note is 2 of the 16 steps, the engine beat 4 -> Rendón tempo = 2 x BPM.
bool cuFast(const FillCtx& c) { return c.tempo * 2.0f >= UR_PHRASE_FAST_TEMPO; }

const char* cuAbanico(const FillCtx& c) {
    return c.clave > 0 ? kCuAbanico23 : (c.clave < 0 ? kCuAbanico32 : nullptr);
}

/// Writes a 16-step Cuba form to role r (pulse-name lengths only). Returns false (nothing
/// written, no landing) when the length has no source or no hit survives the conversion.
bool cuWrite(FillCtx& c, int r, int bar, const char* p, int clearFromG, bool landAfter) {
    if (!pulseMapped(roleLen(c, r))) return false;
    if (!writeMapped(c, r, bar, p, clearFromG)) return false;
    if (landAfter) land(c, r);
    return true;
}

int cubaLadder(const FillCtx& c, const FillEvent& e, int* out) {
    const int L = roleLen(c, kLD);
    if (!pulseMapped(L)) return 0;                   // 查無 for this LEAD length: no fill
    const bool fast = cuFast(c);
    int n = 0;
    char prev[UR_MAX_STEPS + 1] = "";
    auto add = [&](int kind, const char* p16) {
        char q[UR_MAX_STEPS + 1];
        int from = 0;
        if (p16) {
            if (!convert16(p16, L, q, 0, from)) return;
            if (strcmp(q, prev) == 0) return;   // same steps as the stage before: skip
            memcpy(prev, q, sizeof(prev));
        }
        out[n++] = kind;
    };
    add(kCuStPonche, kCuPonche);
    const int before = n;
    if (fast) add(kCuStRim, kCuAbanicoFast);
    else if (cuAbanico(c)) add(kCuStAbanico, cuAbanico(c));
    if (!e.heavy) {                                  // light: up to the first abanico / rim shot
        if (n > before) n = before + 1;
        return n;
    }
    add(kCuStCierre, kCuCierre);
    if (c.clave != 0 && canClaim(c, e.bar - 1)) add(kCuStTutti, nullptr);
    return n;
}

void planCuba(FillCtx& c, FillEvent& e) {
    int st[8];
    const int n = cubaLadder(c, e, st);
    if (n <= 0) { e.type = UR_FILL_TYPE_NONE; return; }
    // Stage i covers FILL in (i/n, (i+1)/n] (upper bound inclusive, same rule as
    // ur_phrase_fill_tier; 2026-11-30: FILL 0.75 used to jump to the top stage). 推桿對應，非文獻.
    const int i = std::clamp((int)ceilf(c.fill * (float)n) - 1, 0, n - 1);
    e.variant = st[i];
    e.param = 0;
    const bool fast = cuFast(c);
    if (e.variant == kCuStTutti) {
        e.claimBar = e.bar - 1;
        if (!fast && roleLen(c, kLD) == 16 && canClaim(c, e.bar - 2)) e.setupBar = e.bar - 2;
    }
    e.type = e.variant == kCuStTutti ? UR_FILL_TYPE_CU_BREAK
                                     : (fast ? UR_FILL_TYPE_CU_RIMSHOT : UR_FILL_TYPE_CU_ABANICO);
}

void runCuba(FillCtx& c) {
    FillEvent& e = *c.ev;
    const bool fast = cuFast(c);
    if (e.variant == kCuStTutti) {
        if (c.clave == 0) return;
        const bool c23 = c.clave > 0;
        for (int r = kFD; r <= kLD; r++) {
            if (!joins(c, r)) continue;
            const int L = roleLen(c, r);
            if (!pulseMapped(L)) continue;           // 查無 for this length: role left out
            const char* a = c23 ? kCuTutti23a : kCuTutti32a;
            const char* b = c23 ? kCuTutti23b : kCuTutti32b;
            if (r == kLD) b = c23 ? (fast ? kCuTutti23bLeadFast : kCuTutti23bLeadSlow)
                                  : (fast ? kCuTutti32bLeadFast : kCuTutti32bLeadSlow);
            char qa[UR_MAX_STEPS + 1], qb[UR_MAX_STEPS + 1];
            int fa = 0, fb = 0;
            if (convert16(a, L, qa, 0, fa) && convert16(b, L, qb, 0, fb)) {
                writePattern(c, r, e.claimBar, qa, 0);
                writePattern(c, r, e.bar, qb, 0);
                if (r != kLD || !fast) land(c, r);
                if (r == kLD && e.setupBar >= 0) cuWrite(c, kLD, e.setupBar, kCuSetup, 12, false);
            }
        }
        return;
    }
    if (!joins(c, kLD)) return;
    switch (e.variant) {
        case kCuStPonche: cuWrite(c, kLD, e.bar, kCuPonche, 14, false); break;
        case kCuStRim: cuWrite(c, kLD, e.bar, kCuAbanicoFast, 14, false); break;
        case kCuStAbanico: {
            const char* p = cuAbanico(c);
            if (p) cuWrite(c, kLD, e.bar, p, c.clave > 0 ? 11 : 12, true);
            break;
        }
        case kCuStCierre: cuWrite(c, kLD, e.bar, kCuCierre, 8, true); break;
        default: break;
    }
}

// ---------------------------------------------------------------------------------------------
// Brazil (samba batucada). Sources: De Assis 2003 (ending on the last beat: hits on 12 and 14,
// then the downbeat; two-bar entry p.24); Gonçalves e Costa 2000 p.25 via Marcelino 2010
// Figura 9 (repinique chamada); Paula 2003 p.20 (the whole bateria answers together).
// Not used: subida, maracatu, samba-reggae.
// ---------------------------------------------------------------------------------------------
enum : int { kBrEnding = 0, kBrExcerpt = 1, kBrChamada = 2, kBrFull = 3, kBrEntry = 4 };
const char* const kBrEnd        = "............A.A.";
const char* const kBrChamLead   = "AA.AA.AAA.A..A.A";   // 16-step reading of Figura 9: 使用者 2026-11-30 裁示保留（原 #16）：逐格位置無出處
const char* const kBrFullLead   = "TTTTTTTTTTTTA.A.";
const char* const kBrFullFd     = "T...T...T...A.A.";
const char* const kBrEntryLead1 = "....T.T.T.T.T.T.";
// Answer bar, LEAD: rests the whole bar. 使用者 2026-11-30 裁示（原 #17）：舊版 LEAD 在回答小節
// 第 0 步打一擊查無出處，已拿掉；De Assis 2003 p.24 的回答由其他樂器打、repique 不回答。
const char* const kBrEntryBand2 = "....T.T...T.T.T.";

// 2026-11-29 rewrite (research file "fill_research_brazil"):
//   - The ending / excerpt / full-bar figures are one figure cut at different starts
//     (kBrEnd = kBrFull* from step 12, kBrExc* = from step 8). The cut start now follows the
//     continuous window (ur_phrase_fill_beats), so FILL moves the start step by step: each
//     step earlier adds one note = Paula 2003 pp.21-22 (repeated answers add one note / enter
//     earlier). The per-step mapping is 推桿對應，非文獻. Shortest cut = one beat: Paula 2003
//     p.21 (phrase-end figure = two eighths on beat 2 of 2/4 + a quarter on the next downbeat;
//     the repinique chamada ends the same way) = De Assis 2003 ending steps 12 and 14 + landing
//     (2/4 beat = 4 steps, 研究判讀).
//   - Windows over 4 beats use the two-bar entry = De Assis 2003 p.24 (repique call of about
//     3 beats, everyone else silent; then cuíca, reco-reco, tamborim, agogô, caixa and the three
//     surdos answer together on beat 2 of bar 3 + bar 4 `....T.T...T.T.T.`; repique does not
//     answer); Paula 2003 note 8 p.13 gives 4 or 8 beats; Paula 2003 p.20 (whole bateria
//     answers). Cut the same way.
//   - Whole-bar forms from 3 beats up, chosen by FILL (2026-11-29 second pass; the old random
//     1/3 and 1/2 draw had no source - the literature has the mestre choosing the next
//     paradinha by gesture and whistle, Paula 2003 pp.18, 27-28 via Dantas 2000 p.44):
//     the 3-4 beat range is split in equal parts, lowest first: whole bar -> paradinha (only
//     when a taking-part FOUNDATION / GROOVE has 12 steps) -> chamada (only when LEAD takes
//     part); split and order = 推桿對應，非文獻. Windows over 4 beats that cannot claim the bar
//     before take the top form. The 3-beat threshold = 推桿對應，非文獻; in the literature the
//     chamada is played before the samba starts (Gonçalves e Costa 2000 p.25 via Marcelino
//     2010 Figura 9; De Assis 2003 p.16 / p.24; Paula 2003 p.17 "o solo inicial que dá a
//     cadência para a entrada de todos os instrumentos"), not chosen by window length.
//   - chamada: repinique solo (Gonçalves e Costa 2000 p.25 via Marcelino 2010 Figura 9; solo =
//     Paula 2003 p.17), the other roles rest in that bar and come back on the next bar. The
//     source of the answer figure for this call is not in hand, so no answer is written here
//     (the De Assis call + answer is the entry form above).
//   - paradinha `x..xxxx.....` (12 steps only; Paula 2003 Anexo 2 p.40, Império Serrano revised
//     ending bars 15-16): agogô, tamborim, caixa, surdos 1-3 play it, repinique and cuíca rest.
//     Role mapping (StyleProfiles BRAZILIAN: TIMELINE agogô, FOUNDATION surdo, GROOVE caixa /
//     tamborim, LEAD repinique): FOUNDATION / GROOVE play it, LEAD rests the bar. No role is
//     the cuíca. TIMELINE is never written.
//   - Source of the cut figures (2026-11-29 integration): De Assis 2003 p.50, batucada ending
//     (research file fills_research_brazil_2026-11-19.md §3.6): lead `xxxx xxxx xxxx X.X.`,
//     surdo `x... x... x... X.X.`, everyone else `.... .... .... X.X.`, then `X...` on the
//     next bar = kBrFullLead / kBrFullFd / kBrEnd + landing.
//   - 16-step figures reach 12 steps by the pulse-name conversion (map16). 8 / 6 steps were
//     removed in the integration pass (16 -> 8 and 12 -> 6 查無). Other role lengths have no
//     source: that role plays no fill (no landing either); an event with no such role is
//     dropped (2026-11-29 second pass).
//   Not used: subida, maracatu, samba-reggae.
const char* const kBrParadinha12 = "T..TTTT.....";

/// Role takes part in a Brazil form: joins and its length is one of the sourced 16 / 12.
bool brPlays(const FillCtx& c, int r) { return joins(c, r) && pulseMapped(roleLen(c, r)); }

/// Window in role steps for the cut figures, at most `maxSteps`. The shortest sourced cut is
/// one beat (Paula 2003 p.21; De Assis 2003 ending), so the window starts at one beat instead
/// of 0 (推桿對應，非文獻):
/// heavy 0-4 beats -> 1 beat ... one bar, heavy over 4 beats -> one bar ... two bars (entry),
/// light 0-2 beats -> 1-2 beats.
int brWindow(const FillCtx& c, int r, int maxSteps) {
    const int L = roleLen(c, r);
    if (L <= 0) return 0;
    const float beat = (float)L / 4.0f, b = c.ev->beats;
    float n;
    if (!c.ev->heavy) n = beat * (1.0f + 0.5f * std::min(b, 2.0f));
    else if (b <= 4.0f) n = beat + ((float)L - beat) * b / 4.0f;
    else n = (float)L * (1.0f + (b - 4.0f) / 4.0f);
    return std::clamp((int)lroundf(n), 1, maxSteps);
}

void planBrazil(FillCtx& c, FillEvent& e) {
    if (!brPlays(c, kFD) && !brPlays(c, kGR) && !brPlays(c, kLD)) { e.type = UR_FILL_TYPE_NONE; return; }
    int v = kBrFull;                                    // cut figure
    if (e.heavy && e.beats > 4.0f && canClaim(c, e.bar - 1)) {
        v = kBrEntry;
    } else if (e.heavy && e.beats >= 3.0f) {
        // FILL picks the form (推桿對應，非文獻): equal parts of 3-4 beats, whole bar first.
        int forms[3], n = 0;
        forms[n++] = kBrFull;
        if ((brPlays(c, kFD) && roleLen(c, kFD) == 12) || (brPlays(c, kGR) && roleLen(c, kGR) == 12))
            forms[n++] = kBrEnding;
        if (brPlays(c, kLD)) forms[n++] = kBrChamada;
        v = forms[std::clamp((int)((e.beats - 3.0f) * (float)n), 0, n - 1)];
    }
    e.variant = v;                                      // kBrEnding = paradinha here
    if (v == kBrEntry) e.claimBar = e.bar - 1;
    e.type = v == kBrChamada ? UR_FILL_TYPE_BR_CHAMADA : (v == kBrEntry ? UR_FILL_TYPE_BR_ENTRY : UR_FILL_TYPE_BR_ENDING);
}

void runBrazil(FillCtx& c) {
    FillEvent& e = *c.ev;
    // 2026-12-01 r9: the rests that belong to another role's figure are written only when that
    // figure has a note that can be written (same rule as the Gamelan angsel rest): the chamada
    // rest of the other roles needs a writable LEAD chamada note; the paradinha rest of LEAD needs
    // a writable paradinha note on a 12-step FOUNDATION / GROOVE. Before, every LEAD chamada cell
    // locked still silenced the other roles for the bar (and likewise LEAD for the paradinha).
    bool chamadaOk = false, paradinhaOk = false;
    if (e.variant == kBrChamada && brPlays(c, kLD)) {
        char q[UR_MAX_STEPS + 1];
        int f = 0;
        chamadaOk = convert16(kBrChamLead, roleLen(c, kLD), q, 0, f) && patternWritable(c, kLD, e.bar, q);
    }
    if (e.variant == kBrEnding)
        for (int r : {kFD, kGR})
            if (brPlays(c, r) && roleLen(c, r) == 12 && patternWritable(c, r, e.bar, kBrParadinha12)) paradinhaOk = true;
    for (int r = kFD; r <= kLD; r++) {
        if (!brPlays(c, r)) continue;                    // unsourced length: no fill
        const int L = roleLen(c, r);
        const char* full = r == kLD ? kBrFullLead : (r == kFD ? kBrFullFd : kBrEnd);
        switch (e.variant) {
            case kBrEnding:                              // paradinha (12-step roles)
                if (r == kLD) { if (paradinhaOk) clearRange(c, r, e.bar, 0, L); break; }   // repinique rests (Paula 2003 Anexo 2 p.40)
                if (L == 12) writePattern(c, r, e.bar, kBrParadinha12, 0);
                // 2026-11-29 integration: a FOUNDATION / GROOVE that is not 12 steps writes no
                // paradinha and keeps its theme in that bar (the old whole-bar cut figure + landing
                // mixed two forms in one bar; the paradinha is one figure for the whole bateria,
                // 查無 for a mix). 使用者 2026-11-30 裁示維持（原 #8）：only the 12-step score is
                // used, no conversion; not playing it adds no unsourced behaviour.
                break;
            case kBrChamada:
                // 使用者 2026-11-30 裁示（原 #24）：寫不進時不打落點（舊退路查無出處），LEAD 該小節
                // 照主題、不加任何過門音。brPlays 已限 16 / 12 步，convert16 在這兩種步數恆成功；
                // 2026-12-01 r9 起音型格全被鎖也算寫不進（LEAD 不清、其他角色不休止）。
                if (r == kLD) writeMapped(c, r, e.bar, kBrChamLead, 0);
                else if (chamadaOk) clearRange(c, r, e.bar, 0, L);
                break;
            case kBrFull: {
                const int n = brWindow(c, r, L);
                writeMapped(c, r, e.bar, full, 0, L - n);
                land(c, r);
                break;
            }
            case kBrEntry: {
                const int T = brWindow(c, r, 2 * L);
                const int s1 = std::clamp(2 * L - T, 0, L);
                char q1[UR_MAX_STEPS + 1], q2[UR_MAX_STEPS + 1];
                int f1 = 0, f2 = 0;
                if (r == kLD ? !convert16(kBrEntryLead1, L, q1, 0, f1)
                             : !convert16(kBrEntryBand2, L, q2, 0, f2)) break;
                // 使用者 2026-11-30 裁示（原 #24）：寫不進時不打落點（舊退路查無出處），該角色兩小節
                // 照主題、不加任何過門音。brPlays 已限 16 / 12 步，convert16 在這兩種步數恆成功；
                // 2026-12-01 r9 起「寫不進」也包括音型格全被鎖、或截取窗內沒有呼叫音（見下）。
                // 2026-12-01 r9: a role that cannot write one note of its part (LEAD call / band
                // answer) skips the whole entry, rests included: both bars keep the theme (before,
                // the rests were written even with every note cell locked). The same holds when
                // the cut window holds no call note at all (short window): before, LEAD then got
                // the rest from s1 plus the answer-bar rest with no call note, which contradicted
                // 原 #24 above (「該角色兩小節照主題」) and made FILL 0.770 -> 0.775 drop.
                if (r == kLD) {
                    if (!writeMapped(c, r, e.claimBar, kBrEntryLead1, 0, s1)) break;
                    clearRange(c, r, e.bar, 0, L);       // answer bar: LEAD rests (使用者 2026-11-30 裁示，原 #17)
                } else {
                    if (!patternWritable(c, r, e.bar, q2)) break;
                    clearRange(c, r, e.claimBar, s1, L);
                    writePattern(c, r, e.bar, q2, 0);
                }
                break;
            }
            default: break;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Balkan. Sources: Goldberg 2019 pp.74-75 (譜例為圖片，文字未核實) and Goldberg 2020 p.388 Ex.5a (last-step lead-in);
// Goldberg 2019 p.92 (drummer Dimov, Ex.7e, anacrusis at positions 13-14) and p.99 (14-step low
// upbeat); Kirilov 2021 p.59 (landing hyperbeat). GROOVE keeps the theme.
// ---------------------------------------------------------------------------------------------
// 2026-11-29 rewrite (research file "fill_research_balkan_2026-11-29"; user ruling "FILL 不能
// 分段"). Before: always the last 1-2 steps; the low pickup was a 50% draw above a tier.
// 2026-11-29 second pass (user rule "沒有文獻就不能加"; research notes deepres_balkan /
// nosrc_balkan_landing): removed the accent-on-group-start rule, the rŭchenitsa two-bar form
// used as a fill, and every fill at 16 / 12 / 8 steps (all 查無).
// Roles: LEAD = tapan switch (thin stick, high), FOUNDATION = tapan beater (low). Source:
// Goldberg 2019 p.96 (the beater keeps the basic measure, the switch "rhythm continuously");
// Kilroe-Smith 2010 pp.58-59, 未核實 (thick stick on the strong beats, thin stick on the weaker beats
// where the drummer expresses himself). Native grids: 14 steps (elenino 7/8 in sixteenths,
// Goldberg 2019) and 7 steps (rŭchenitsa 7/8 in eighths, Goldberg 2020); 7 <-> 14 = two steps
// per eighth pulse (both articles notate eighth = two sixteenths), so the forms are written on a
// 14-step grid and reach 7 steps on even positions only (the 7-step order taken from the
// 14-step chart: 使用者 2026-11-30 裁示保留（原 #19）：文獻只有 14 步 elenino 資料，分拍不同).
//   有來源:
//     - Lightest level: one switch stroke on the last step leading into the next bar (Goldberg
//       2019 pp.74-75, daichovo 9 steps, 譜例為圖片，文字未核實; Goldberg 2020 p.388 Ex.5a, rŭchenitsa 7 steps).
//     - Fill order in the phrase-end bar (7 / 14 steps): the per-step frequency of nine
//       drummers, 540 bars (Goldberg 2019 p.95 Fig.4a, read from the chart ±3%; 部分核實（n=540 已核）): 0 4 10 (100%)
//       8 (99) 6 (96) 2 (85) 12 (82) 13 (60) 3 (53) 7 (51) 9 (32) 5 (17) 11 (13) 1 (11).
//       Optional fill strokes (Kisslinger 2021).
//     - Low pickup on grid-14 step 12, leading into the next downbeat (Goldberg 2019 p.92,
//       drummer Dimov, Ex.7e, anacrusis at positions 13-14; p.99). Landing on the next downbeat
//       (Kirilov 2021 p.59 hyperbeat).
//     - FILL top: the bar-end switch-beater-beater-switch of drummer Ivan Nikolov in Goldberg
//       2019 Ex.7e-g (p.92), grid-14 steps 10-13, accent on 10. 14 steps only (11 and 13 have no
//       7-step position).
//     - Accents only on sourced positions: 7 steps (rŭchenitsa 2+2+3) = all three beats, step
//       0 / 2 / 4, moderate tempo; fast = upper grouping 4+3, step 0 / 4 (Kirilov 2021 pp.57-58
//       "emphasize all three beats ... As tempo increases" and p.60 Table 2). 14 steps (elenino)
//       = steps 4 / 7 / 10 (Goldberg 2019 p.92, Ex.7e-g accents on metric positions 5, 8, 11).
//   推桿對應 / 門檻設定，非文獻: FILL -> number of added strokes (heavy: ceil(FILL x free
//     steps), light: half); strokes on steps the theme already plays (or whose lane-0 cell is locked) are skipped so
//     every step of FILL adds one stroke; low pickup from intensity 0.4; Ivan Nikolov form from
//     FILL 90%; fast = tempo >= UR_PHRASE_FAST_TEMPO (145 BPM).
//   Only 7 / 14 steps play a Balkan fill. Every other length (16 / 12 / 8 and 9 / 11 / ...):
//     no fill at all, no lead-in, pickup or landing (查無; 2026-11-29 integration removed the
//     9 / 11 / ... lead-in + pickup + landing, which were applied by analogy).
//   Not used: even subdivision rolls, triplets, long rolls, the rŭchenitsa two-bar form
//     (Goldberg 2020 p.388 Ex.5b is the basic rhythm, not a fill).
// ---------------------------------------------------------------------------------------------
const int kBkOrder14[14] = {0, 4, 10, 8, 6, 2, 12, 13, 3, 7, 9, 5, 11, 1};   // Goldberg 2019 p.95

/// Only the native grids 7 / 14 have a sourced Balkan fill; every other length writes nothing
/// (2026-11-29 integration: 16 / 12 / 8 查無 (deepres_balkan item 6); 9 / 11 / ... lead-in,
/// pickup and landing were applied by analogy, also 查無 at those lengths).
bool bkNative(int L) { return L == 14 || L == 7; }

/// Grid-14 position -> role step (14: same; 7: even positions / 2; otherwise -1).
int bk14(int g, int L) {
    if (g < 0 || g >= 14) return -1;
    if (L == 14) return g;
    if (L == 7) return (g % 2) ? -1 : g / 2;
    return -1;
}

/// Sourced accent steps. 7 steps: rŭchenitsa grid-14 0 / 4 / 8, fast 0 / 8 (Kirilov 2021
/// pp.57-58, p.60 Table 2). 14 steps: elenino 4 / 7 / 10 (Goldberg 2019 p.92 Ex.7e-g).
bool bkAccentStep(const FillCtx& c, int st, int L) {
    if (L == 14) return st == 4 || st == 7 || st == 10;
    if (L != 7) return false;
    static const int kMid[3] = {0, 4, 8}, kFast[2] = {0, 8};
    const int* g = c.fast ? kFast : kMid;
    const int n = c.fast ? 2 : 3;
    for (int i = 0; i < n; i++) if (bk14(g[i], L) == st) return true;
    return false;
}

void planBalkan(FillCtx& c, FillEvent& e) {
    e.type = UR_FILL_TYPE_BK_LEADIN;
    // No taking-part LEAD / FOUNDATION with a sourced length -> no event (and so no fallback
    // landing either).
    const bool ld = joins(c, kLD) && bkNative(roleLen(c, kLD));
    const bool fd = joins(c, kFD) && bkNative(roleLen(c, kFD));
    if (!ld && !fd) e.type = UR_FILL_TYPE_NONE;
}

void runBalkan(FillCtx& c) {
    FillEvent& e = *c.ev;
    const float h = e.heavy ? c.fill : 0.5f * c.fill;
    if (joins(c, kLD) && bkNative(roleLen(c, kLD))) {
        const int L = roleLen(c, kLD);
        int order[UR_MAX_STEPS], n = 0;
        auto addPos = [&](int st) {
            if (st < 0 || st >= L) return;
            for (int i = 0; i < n; i++) if (order[i] == st) return;
            order[n++] = st;
        };
        addPos(L - 1);                                    // bar-end lead-in first
        for (int g : kBkOrder14) addPos(bk14(g, L));
        int freePos[UR_MAX_STEPS], nf = 0;
        for (int i = 0; i < n; i++) if (!themeBusy(c, kLD, e.bar, order[i], 0)) freePos[nf++] = order[i];
        const int add = nf > 0 ? std::clamp((int)ceilf(h * (float)nf - 1e-4f), 1, nf) : 0;
        for (int i = 0; i < add; i++) {
            const int st = freePos[i];
            const bool acc = bkAccentStep(c, st, L);
            put(c, kLD, e.bar, st, 0, acc ? kVelAccent : kVelNormal, acc);
        }
    }
    if (joins(c, kFD) && bkNative(roleLen(c, kFD))) {
        const int L = roleLen(c, kFD);
        if (h >= 0.4f) {
            const int st = bk14(12, L);
            if (st >= 0) put(c, kFD, e.bar, st, 0, kVelNormal, false);
        }
        land(c, kFD, kLandAlone);   // sourced landing, may stand alone (Kirilov 2021 p.59)
    }
    if (e.heavy && c.fill >= 0.9f) {
        // 2026-12-01 r9: the switch strokes of the form go to LEAD lane 0 steps 10 / 13; when
        // both cells are locked the form cannot be written and steps 10-13 are not cleared.
        if (joins(c, kLD) && roleLen(c, kLD) == 14
            && (cellFree(c, kLD, e.bar, 10, 0) || cellFree(c, kLD, e.bar, 13, 0))) {
            clearRange(c, kLD, e.bar, 10, 14);
            put(c, kLD, e.bar, 10, 0, kVelAccent, true);
            put(c, kLD, e.bar, 13, 0, kVelNormal, false);
        }
        if (joins(c, kFD) && roleLen(c, kFD) == 14) {
            put(c, kFD, e.bar, 11, 0, kVelNormal, false);
            put(c, kFD, e.bar, 12, 0, kVelNormal, false);
        }
    }
}

// ---------------------------------------------------------------------------------------------
// India (tihai). Source: DigiTabla (tihai = a phrase played three times, the last stroke on
// sam). FOUNDATION keeps the theme and lands on sam.
// ---------------------------------------------------------------------------------------------
// 2026-11-29 (research file "fill_research_india"):
//   - Window N may pass the bar line: a tihai can span cycles (DigiTabla Common Tihai Forms,
//     5 x 3 + 2 = 17). Heavy windows over 4 beats take the bar before (never bars 1 / 5), up to
//     8 beats = two bars. Before: capped at one bar, so FILL 75-100% did not change.
//   - N = 1: mukhra, one stroke leading to sam (Courtney 2003: mukhda = small flourish
//     culminating on sam, need not repeat three times). N = 3: mukhra 1 + tihai N = 2
//     (DigiTabla rupak page: mukhra + tihai forms).
//   - Rupak tihai start on matra 3 or 6 (Lipiczky 1985, Musical Quarterly 71(2) p.163, via
//     Wikipedia "Rupak tala"): N is the largest window <= the FILL window whose start falls on
//     matra 3 or 6 (N = 1 = mukhra).
// 2026-11-29 second pass (scratchpad research deepres_india; user ruling: no rule without a
// source): one step = one matra = 換算 (使用者 2026-11-30 裁示維持，原 #9; same kind of
// conversion as Cuba and Gamelan):
//   - Phrase / gap (Clayton 2000 §10.4.2 pp.176-177): "(total no. of pulses + 1) ÷ 3 = no. of
//     pulses in basic tihai element" -> bedam (no gap) first: P = (N + 1) / 3, G = 0. When N + 1
//     is not a multiple of 3: a familiar (stock) pattern stretched with rests between the
//     repetitions, Clayton p.177 "playing a familiar 5-matra pattern over 6 matras, using two
//     1/2 matra rests" = the bedam pattern of the nearest shorter span plus the smallest equal
//     rests (3P + 2G = N + 1). Before: "P >= 2 first, smallest G" (查無; the P >= 2 condition
//     never changed a result, so the output is the same).
//   - GROOVE plays the tihai with LEAD: South Indian korvai / mohra played by all percussionists
//     together (Narayanan, carnatica.in "Srutir Mata Layah Pita": "All the percussionists merge
//     during the mohra and play the korvai together"; Sadie (ed.) 2000 New Grove p.210 via Humble 2002 p.32:
//     korvai "played by all performers in unison"). Before: no source given.
//   - Step lengths with a tala (Clayton 2000 Ex.5.1 pp.58-59; Humble 2002 p.28): 5 khanda capu
//     2+1+2 (South, Humble p.28), 6 dadra 3+3, 7 rupak 3+2+2 (Clayton Ex.5.1 p.59), 8 kaharva
//     4+4, 9 matta 2+3+4, 10 jhaptal 2+3+2+3 (sultal 2+2+2+2+2 also 10: first in the table used),
//     11 savari 4+4+3, 12 ektal 2+2+2+2+2+2 (cautal same grouping), 15 pancam savari 4+4+4+3,
//     16 tintal 4+4+4+4. The tihai ends on sam = the next cycle's first step.
//     No fill (not even the landing fallback): 13 (查無); 14 (Clayton lists dhamar, jhumra,
//     dipcandi, ada cautal, brahma, no basis to pick one; the old "14 = two rupak cycles" was
//     查無 and is removed); 1-4 (no tala in the notes).
//   - Strength: simple mukhra first and chakradar-type forms at the end of a performance
//     (Varma p.13; Clayton 2000 pp.168, 172). The order mukhra -> tihai -> cross-cycle tihai by
//     FILL window length = 推桿對應，非文獻.
bool tihaiSolve(int N, int& P, int& G) {
    for (int g = 0; 2 * g <= N; g++) {                   // g = 0 = bedam (Clayton p.176)
        const int num = N + 1 - 2 * g;
        if (num < 3 || num % 3 != 0) continue;
        P = num / 3;
        G = g;
        return true;
    }
    return false;
}

/// Step lengths that match a tala (Clayton 2000 Ex.5.1; Humble 2002 p.28). 13 / 14 / 1-4: none.
bool indiaTala(int L) {
    switch (L) {
        case 5: case 6: case 7: case 8: case 9: case 10: case 11: case 12: case 15: case 16:
            return true;
        default:
            return false;
    }
}

/// Rupak start rule: does a window of N steps (ending on sam) start on matra 3 or 6?
bool rupakStartOk(int N, int L) {
    if (L != 7) return true;
    const int start = ((L - N % L) % L);                 // start step inside its cycle
    return start == 2 || start == 5;
}

void planIndia(FillCtx& c, FillEvent& e) {
    e.type = UR_FILL_TYPE_IN_TIHAI;
    bool any = false;
    for (int r : {kFD, kGR, kLD})
        if (joins(c, r) && indiaTala(roleLen(c, r))) any = true;
    // No role on a tala length: no fill (not even the landing fallback).
    if (!any) { e.type = UR_FILL_TYPE_NONE; return; }
    if (e.heavy && e.beats > 4.0f && canClaim(c, e.bar - 1)) e.claimBar = e.bar - 1;
}

void runIndia(FillCtx& c) {
    FillEvent& e = *c.ev;
    const int roles[2] = {kLD, kGR};
    for (int r : roles) {
        if (!joins(c, r)) continue;
        const int L = roleLen(c, r);
        if (!indiaTala(L)) continue;                     // no tala at this length: no fill
        int N = spanSteps(c, r);
        // Rupak: largest window <= N that starts on matra 3 / 6 (N = 1 mukhra always allowed).
        while (N > 1 && !rupakStartOk(N, L)) N--;
        int mukhra = 0, P = 0, G = 0;
        if (N == 1) mukhra = 1;
        else if (N == 3) { mukhra = 1; P = 1; G = 0; }
        else if (!tihaiSolve(N, P, G)) N = 0;
        // 2026-12-01 r9: no stroke of the mukhra / tihai (lane 0) can be written -> the window is
        // not cleared (the sam landing below is sourced on its own and stays).
        if (N > 0) {
            bool strokeOk = false;
            int bar = 0, st = 0;
            if (mukhra) { spanAt(e, L, N, 0, bar, st); strokeOk = cellFree(c, r, bar, st, 0); }
            for (int i = 0; i < 3 && P > 0 && !strokeOk; i++)
                for (int j = 0; j < P && !strokeOk; j++) {
                    const int p = mukhra + i * (P + G) + j;
                    if (p >= N) continue;
                    spanAt(e, L, N, p, bar, st);
                    if (cellFree(c, r, bar, st, 0)) strokeOk = true;
                }
            if (!strokeOk) N = 0;
        }
        if (N > 0) {
            int bar = 0, st = 0;
            for (int p = 0; p < N; p++) {                // clear the window (may span two bars)
                spanAt(e, L, N, p, bar, st);
                clearRange(c, r, bar, st, st + 1);
            }
            if (mukhra) {
                spanAt(e, L, N, 0, bar, st);
                put(c, r, bar, st, 0, kVelNormal, false);
            }
            if (P > 0) {
                for (int i = 0; i < 3; i++)
                    for (int j = 0; j < P; j++) {
                        const int p = mukhra + i * (P + G) + j;
                        if (p >= N) continue;            // the last stroke = sam (landing)
                        // 使用者 2026-11-30 裁示（原 #10）：前兩句末擊重音查無出處，已移除；
                        // 三句每擊都用一般力度，只有最後落點（sam）有重音。
                        spanAt(e, L, N, p, bar, st);
                        put(c, r, bar, st, 0, kVelNormal, false);
                    }
            }
        }
        // Landing on sam for LEAD and GROOVE (same land(): lane 0 = the role's first voice,
        // kVelAccent). 使用者 2026-11-30 裁示，分配無文獻（原 #18）: all three roles land.
        land(c, r, kLandAlone);
    }
    if (joins(c, kFD) && indiaTala(roleLen(c, kFD))) land(c, kFD, kLandAlone);   // FOUNDATION landing: 使用者 2026-11-30 裁示，分配無文獻（原 #18）
}

// ---------------------------------------------------------------------------------------------
// Gamelan (Balinese). Source: Yasa 2018, "Angsel-Angsel dalam Gong Kebyar", Mudra 33(1)
// pp.85-92 (kendang notation, read from the page images pp.87-91). Javanese suwuk is not used.
// 2026-11-29 third pass (scratchpad deepres_gamelan.md / nosrc_gamelan_short.md; user ruling:
// no rule without a source). Before: one fixed 4-beat Jauk figure for every FILL, and tier 4
// took the bar before with a boost credited to Hynson 2020 (Hynson 2020 has no such rule:
// removed).
//   Reading (Yasa p.90 key): one kajar beat = one role beat (4 per bar); two letters under one
//     line = half beats, under two lines = quarter beats; "." = no stroke; ( . ) = gong. The
//     angsel ends before the gong and the kendang does not play on the gong beat (the landing
//     step is left alone). Every kendang letter -> lane 0 'T' (same as before; no accent marks
//     in the examples). Lower-case letters (Kemong, one-birama example) are ensemble strokes
//     that include the kendang (Yasa p.90 key); written on LEAD only.
//   Length (Yasa pp.89-90: groups by kajar beats, shortest group 1 birama = 2-4 beats). Only
//     examples whose figure can be read cell by cell and that fit one bar are used:
//       2 beats, quarter-beat cells (grid 16, role length 16 only):
//         Angsel Kemong (p.88, Wiranata)  `.ici .ic.` + kemong beat not played;
//         one-birama example (p.90)       `.kck .t..` + gong beat not played.
//       4 beats, half-beat cells (grid 8, role length 8 / 16):
//         Angsel Bawak a. Jauk (p.88)     `Pu uu uP D.`  (no Seh / Selah);
//         Angsel Bawak b. Baris (p.88)    A `.P UU .K P.`, after the Seh N `.U PP` + `U` on
//                                         the gong one cycle earlier.
//     FILL window < 3 beats -> 2-beat example, otherwise 4-beat (推桿對應，非文獻); when the
//     2-beat figure does not fit the LEAD length the 4-beat one is used. Not used: Gong,
//     Margapati, Kempli, Tugak, Petegak, Bangun Anyar (cell alignment or gong stroke unclear in
//     the page image), Lantang and the 12-birama example (longer than the two-bar span),
//     Jayawarsa (16 beats = four bars), Jauk Keras (Pryatna & Santosa 2020, image too low to
//     read).
//   Light / heavy (Yasa p.88: bawak without Seh / Selah feels "kurang berat" next to one with
//     Seh or Selah): the no-Seh figures above are the light form; the heavy form = Baris Seh +
//     Baris angsel (Seh only, "hanya menggunakan Seh (tanpa Selah)"). Heavy form only on a
//     heavy event at tier 4 (推桿對應，非文獻) when both bars before can take it.
//     Seh placement: one gong cycle = 8 beats = 2 bars; the angsel bar = beats 4-7, so the Seh
//     (beats 6-7 of the cycle before) = second half of bar e.bar - 2, its gong stroke `U` =
//     step 0 of bar e.bar - 1; bar e.bar - 1 is otherwise left as the theme.
//     Seh strokes louder: kendang plays loud before the angsel (Pryatna & Santosa 2020 p.82);
//     the amount (boost) = 推桿對應，非文獻.
//   Angsel event, GROOVE (kotekan): Hynson 2020 pp.16-18 (Oyod-Oyod score pp.16-17, performance
//     note 3 p.18; the Gilacak notes on p.21 do not mention rests): at the angsel the pemade, reyong and kendang rest for a cycle and come back
//     on the next gong; the kantilan keeps playing. 使用者 2026-11-30 裁示（原 #26）：
//     follow Hynson p.18. In the score (p.16) the pemade / reyong / kendang angsel rows end
//     with rests before the gong, the kantilan has no angsel row, and jegogan, gong and
//     tawa-tawa have none either (they keep playing).
//       Resting voices: GROOVE voice 3 (synth label "Reyong", MinimalDrumSynth Gamelan preset)
//         and LEAD voice 1 = the kendang (synth label "Gender", no voice is labelled kendang;
//         every kendang stroke of the angsel figures above goes to this lane, so it is taken
//         as the kendang: 換算). Keeps playing: LEAD voice 2 (synth label "Large Gong"; the gong
//         has no angsel row in Hynson's score p.16: 換算), GROOVE voices 1-2 = the kotekan
//         polos / sangsih pair (KotekanEngine; voice 2 synth label "Kantil"; Hynson's kantilan
//         plays both polos and sangsih), FOUNDATION (gong / jegogan labels), TIMELINE. Voice 1
//         (label "Bonang") counted with the kantilan pair: 換算. The pemade has no voice here, so its
//         rest is not written.
//       Start: GROOVE voice 3 rests from after the kendang's last stroke (the angsel rows end
//         there); LEAD's own figure already ends with its rests.
//       Length: one gong cycle = 8 beats = 2 bars (the same 換算 as the Seh above), so the two
//         bars after the angsel bar rest (event on the last bar -> bars 1-2 of the loop) and the
//         voices come back on step 0 of the bar after them (the next gong). The cycle starts
//         on the gong right after the angsel; that gong stroke also rests (reading of "rest for
//         a cycle, and come back in on the next gong"). LEAD keeps a bar the event already
//         uses (BARS 4: the Baris Seh bar = bar 2). Locked cells kept (per cell).
//       Heavy event at tier >= 3 = 推桿對應，非文獻.
//   Other LEAD lengths (12 etc.): no example -> no fill at all (no landing either).
// ---------------------------------------------------------------------------------------------
enum : int { kGaVJauk = 0, kGaVBaris = 1, kGaVKemong = 2, kGaVBirama = 3 };
const char* const kGaJauk   = "TTTTTTT.";              // Yasa 2018 p.88 a. Jauk, beats 4-7 (grid 8)
const char* const kGaBarisA = ".TTT.TT.";              // Yasa 2018 p.88 b. Baris A, beats 4-7 (grid 8)
const char* const kGaBarisN = ".....TTT";              // Yasa 2018 p.88 b. Baris Seh N, beats 6-7 (grid 8)
const char* const kGaKemong = "........" ".TTT.TT.";   // Yasa 2018 p.88 Angsel Kemong, beats 6-7 (grid 16)
const char* const kGaBirama = "........" ".TTT.T..";   // Yasa 2018 p.90 one-birama example, beats 6-7 (grid 16)

const char* gaPattern(int v) {
    switch (v) {
        case kGaVBaris: return kGaBarisA;
        case kGaVKemong: return kGaKemong;
        case kGaVBirama: return kGaBirama;
        default: return kGaJauk;
    }
}

void planGamelan(FillCtx& c, FillEvent& e) {
    const bool angsel = e.heavy && e.tier >= 3;
    e.type = angsel ? UR_FILL_TYPE_GA_ANGSEL : UR_FILL_TYPE_GA_SHORT;
    const int LL = roleLen(c, kLD);
    if (e.beats < 3.0f && patternFits(kGaKemong, LL)) {   // 2-beat; which example = fixed draw: 使用者 2026-11-30 裁示保留（原 #11）：選法無出處
        e.variant = evRand(c, e.bar, -1, kRGaS) < 0.5f ? kGaVKemong : kGaVBirama;
        return;
    }
    e.variant = kGaVJauk;
    if (e.heavy && e.tier == 4 && joins(c, kLD) && patternFits(kGaBarisN, LL)
        && canClaim(c, e.bar - 2) && canClaim(c, e.bar - 1)) {
        e.variant = kGaVBaris;
        e.claimBar = e.bar - 2;   // Seh
        e.setupBar = e.bar - 1;   // gong stroke of the Seh; reserved so no other event uses it
    }
}

/// Silence [from, to) of one lane of role r (angsel rest of one instrument). Pass 1 only;
/// locked cells kept. 2026-11-30 round 5: the lock is checked per cell (this lane only); a lock
/// on another voice of the same role no longer keeps this lane's step (before: roleLanes'
/// whole-step lock, so unlocked strokes were left inside the rest). 2026-12-01: roleLanes itself
/// is per cell now (same rule for every writer).
void gaRestLane(FillCtx& c, int r, int lane, int bar, int from, int to) {
    if (c.pass != 1 || r == kTL || bar < 0 || bar >= c.bars) return;
    RoleLanes L;
    if (!roleLanes(c.out, c.locks, r, bar, L) || lane < 0 || lane >= L.n) return;
    from = std::max(from, 0);
    to = std::min(to, L.len);
    for (int st = from; st < to; st++) {
        if (L.lk(lane, st)) continue;
        L.ln[lane].vel[st] = 0.0f;
        L.ln[lane].acc[st] = 0;
        touch(c, r, bar, st);
    }
}

void runGamelan(FillCtx& c) {
    FillEvent& e = *c.ev;
    const char* p = gaPattern(e.variant);
    const bool two = e.variant == kGaVKemong || e.variant == kGaVBirama;
    if (joins(c, kLD) && patternFits(p, roleLen(c, kLD)))
        writePattern(c, kLD, e.bar, p, two ? 8 : 0);
    // The angsel figure was written (at least one LEAD note in the event bar). Checked before the
    // Baris Seh bars below so only the angsel bar counts.
    const bool angselWritten = (e.noteRoles & (1u << kLD)) != 0;
    // 2026-12-01 r9: writePattern no longer clears when no angsel note can be written (every
    // kendang cell of the figure locked), so the gong (LEAD voice 2) is no longer silenced alone
    // (論文 6.6.7 limit removed). The Seh is the loud lead-in to the angsel (Yasa 2018 p.88;
    // Pryatna & Santosa 2020 p.82), so it is written only with the angsel (angselWritten, as the
    // angsel rest below); its Seh-bar boost only when a Seh note can be written; the gong `U`
    // only when its cell (lane 0 step 0) is free (before, the clear silenced the other voices of
    // that step with nothing written).
    if (angselWritten && e.variant == kGaVBaris && e.claimBar >= 0 && e.setupBar >= 0 && joins(c, kLD)) {
        const int L = roleLen(c, kLD);
        if (writePattern(c, kLD, e.claimBar, kGaBarisN, 4)) boost(c, kLD, e.claimBar, L / 2, L);
        if (cellFree(c, kLD, e.setupBar, 0, 0)) {
            clearRange(c, kLD, e.setupBar, 0, 1);
            put(c, kLD, e.setupBar, 0, 0, kVelNormal, false);   // `U` on the gong
            boost(c, kLD, e.setupBar, 0, 1);
        }
    }
    if (e.type == UR_FILL_TYPE_GA_SHORT) return;
    // Angsel rest (Hynson 2020 p.18 note 3; see the block comment): reyong (GROOVE voice 3) and
    // kendang (LEAD voice 1) rest one gong cycle (2 bars, 換算); the kantilan pair (GROOVE voices
    // 1-2) and the gong (LEAD voice 2) keep playing.
    // 2026-11-30 round 5: the rest belongs to the angsel (Hynson 2020 p.16 score: the rests end
    // the angsel rows; p.18 note 3: the voices rest at the angsel), so it is written only when the
    // angsel figure was written. "Written" = at least one LEAD note (velocity > 0) put in the
    // event bar (noteRoles); clearing cells alone does not count, and a note equal to the theme
    // still counts. LEAD not taking part, a LEAD length with no score (12 etc.), or every angsel
    // note cell locked: no rest for GROOVE voice 3 or LEAD voice 1. Reporting still follows the
    // common rule (output changed -> reported): writePattern clears the whole LEAD from the
    // pattern start in the angsel bar (and the Baris claimed bar from its half), gong (LEAD
    // voice 2) included. Until 2026-12-01 (r9) this clear also ran with every kendang (voice 1)
    // cell locked, so the event could be reported as ANGSEL with only the gong silenced (the
    // limit stated in 論文 6.6.7); writePattern now skips the clear when no angsel note can be
    // written, so that case gives no fill. With some kendang cell free the gong in the cleared
    // span is still silenced (the figure's own rests). Before round 5: GROOVE voice 3 rested two
    // bars whenever GROOVE took part, with no angsel heard.
    if (!angselWritten) return;
    const int restBars[2] = {(e.bar + 1) % c.bars, (e.bar + 2) % c.bars};
    if (joins(c, kGR) && ur_role_voice_count(kGR) >= 3) {
        const int L = roleLen(c, kGR);
        if (patternFits(p, L)) {   // from after the kendang's last stroke
            const int G = (int)strlen(p);
            int last = G - 1;
            while (last >= 0 && p[last] == '.') last--;
            gaRestLane(c, kGR, 2, e.bar, (last + 1) * L / G, L);
        }
        for (int b : restBars)
            if (b != e.bar) gaRestLane(c, kGR, 2, b, 0, L);
    }
    if (joins(c, kLD) && patternFits(p, roleLen(c, kLD))) {
        for (int b : restBars)
            if (b != e.bar && b != e.claimBar && b != e.setupBar) gaRestLane(c, kLD, 0, b, 0, roleLen(c, kLD));
    }
}

// ---------------------------------------------------------------------------------------------
// Electronic. Source: Solberg 2014 pp.67-74, 未核實 (build-up: the snare divides from quarters toward
// a roll while getting louder, the bass drum is removed and returns on the drop); Smith 2025
// (kick removed or withheld before the drop).
// 2026-11-29 second round (research notes deepres_electronic item 5):
//   - Section lengths: Smith 2021 MTO 27.2 ¶4.6 (Be Strong, 16-bar build-up): half notes 8 bars,
//     quarters 4, eighths 2, 16ths 7 beats, then a 1-beat break = each denser value takes half
//     the length of the one before. Here the window is split 8:4:2:1 (換算; half : quarter : eighth :
//     16th) on the longest build (7 beats), measured back from the build end; a shorter FILL
//     window keeps the dense end and drops the front (2026-11-30, so a higher FILL never gives
//     fewer notes). Replaces the old three equal parts (查無).
//   - Divisions on steps: half / quarter / eighth / 16th all fall on steps only when the GROOVE
//     length is a multiple of 16; other lengths: no build in GROOVE (non-16th grids: 查無).
//   - Break before the drop = 1 beat (Smith 2021 ¶4.6, ¶4.9; Computer Music 2017 "delete the
//     final four snare hits"; Iler 2011 p.30, 未核實). Replaces the old random 1-4 steps (查無).
//     GROOVE and LEAD are silent in that beat; FOUNDATION is already out for the whole window.
//   - The old LEAD accent on the first break step is removed: the cue is a short anacrustic
//     motive inside the break leading to the drop (Smith 2021 ¶3.11), but no source gives its
//     step inside the beat.
//   - Velocity ramp 0.5 -> 1.0 straight line: 推桿對應，非文獻 (the 0.5 / 1.0 ends come from
//     different sources). Event tiers for the break (heavy, tier >= 3) and the claimed bar:
//     推桿對應，非文獻.
// ---------------------------------------------------------------------------------------------
void planElectronic(FillCtx& c, FillEvent& e) {
    e.type = e.heavy ? UR_FILL_TYPE_EL_BUILD : UR_FILL_TYPE_EL_HINT;
    if (e.heavy && e.tier == 4 && canClaim(c, e.bar - 1)) e.claimBar = e.bar - 1;
    e.param = (e.heavy && e.tier >= 3) ? 1 : 0;   // 1 = 1-beat break before the drop
}

void runElectronic(FillCtx& c) {
    FillEvent& e = *c.ev;
    const bool twoBars = e.heavy && e.claimBar >= 0;
    if (e.heavy && joins(c, kFD)) {
        const int L = roleLen(c, kFD);
        // 2026-11-30: no 1-step floor (at length 1 the floor cleared the whole bar at FILL 1%);
        // a window shorter than half a step leaves FOUNDATION alone.
        const int maxT = twoBars ? 2 * L : L;
        const int T = L > 0 ? std::clamp((int)lroundf(e.beats * (float)L / 4.0f), 0, maxT) : 0;
        if (T > 0) {
            if (twoBars && T > L) { clearRange(c, kFD, e.claimBar, 2 * L - T, L); clearRange(c, kFD, e.bar, 0, L); }
            else clearRange(c, kFD, e.bar, L - T, L);
            land(c, kFD, kLandAlone);   // 使用者 2026-11-30 裁示（總表 28）: the landing alone counts
        }
    }
    if (joins(c, kGR)) {
        const int L = roleLen(c, kGR);
        if (L > 0 && L % 16 == 0) {
            // Window follows FILL (推桿對應，非文獻). 2026-11-30: the one-beat floor is removed
            // (it made FILL 40 -> 41 drop from 3 hits to 1).
            const int beat = L / 4;
            const int maxT = twoBars ? 2 * L : L;
            const int T = std::clamp((int)lroundf(e.beats * (float)L / 4.0f), 0, maxT);
            // 1-beat break at the end (Smith 2021 ¶4.6 / ¶4.9; Computer Music 2017; Iler 2011
            // p.30, 未核實). With the current FILL -> window mapping a break event (heavy, tier >= 3)
            // always has a window longer than 2 beats, so the build part B is never empty.
            const int g = e.param > 0 ? beat : 0;
            const int B = std::max(0, T - g);
            // Smith 2021 ¶4.6: half, quarter, eighth, 16th; each section half as long as the
            // one before (8:4:2:1, 換算). Sparsest sections that cannot hold one of their own notes
            // are left out (taken from the dense end backwards).
            // 2026-11-30: the sections are measured back from the build end on the longest
            // build (7 beats = the 8-beat window minus the break): 16ths = the last 7/15 beat,
            // eighths the 14/15 before, quarters the 28/15 before, halves the rest. A longer
            // FILL adds sparser notes at the front and never moves the dense end, so the build
            // only grows (before: the split was relative to the window, so the section edges
            // moved with FILL and the hit count could fall; the role-intensity density factor
            // is removed for the same reason). Section anchor = 推桿對應，非文獻.
            const int nv[4] = {2 * beat, beat, beat / 2, beat / 4};
            const float bt = (float)beat;
            const float edge16 = 7.0f * bt / 15.0f, edge8 = 21.0f * bt / 15.0f, edge4 = 49.0f * bt / 15.0f;
            auto buildNote = [&](int p, int st) {
                const float d = (float)(B - p) - 0.5f;              // distance from the build end
                const int k = d < edge16 ? 3 : (d < edge8 ? 2 : (d < edge4 ? 1 : 0));
                return st % nv[k] == 0;
            };
            // 2026-12-01 r9: the build part is cleared only when one of its notes (lane 0) can be
            // written; the 1-beat break is a sourced rest on its own and is always cleared.
            bool buildOk = false;
            for (int p = 0; p < B && !buildOk; p++) {
                int bar = 0, st = 0;
                spanAt(e, L, T, p, bar, st);
                if (buildNote(p, st) && cellFree(c, kGR, bar, st, 0)) buildOk = true;
            }
            for (int p = 0; p < T; p++) {
                int bar = 0, st = 0;
                spanAt(e, L, T, p, bar, st);
                if (p < B && !buildOk) continue;
                clearRange(c, kGR, bar, st, st + 1);
                if (p >= B) continue;                               // final 1-beat break
                if (!buildNote(p, st)) continue;
                // Velocity ramp 0.5 -> 1.0 straight line: 推桿對應，非文獻.
                const float v = B > 1 ? 0.5f + 0.5f * (float)p / (float)(B - 1) : 1.0f;
                put(c, kGR, bar, st, 0, v, false);
            }
        }
    }
    if (e.param > 0 && joins(c, kLD)) {
        const int L = roleLen(c, kLD);
        // 1-beat break: LEAD silent in the last beat. No cue accent: no source gives the cue's
        // step inside the beat.
        // 使用者 2026-11-30 裁示（原 #22）：所有步數都休止最後一拍（以前只在 4 的倍數）。
        // One beat in steps = round(L / 4), the same beats -> steps conversion as the FOUNDATION
        // window above (換算; a bar = 4 beats). L = 1 rounds to 0 steps (no rest); L = 2 -> 1,
        // 6 -> 2, 10 -> 3 (lroundf rounds halves up).
        const int beatSteps = L > 0 ? std::clamp((int)lroundf((float)L / 4.0f), 0, L) : 0;
        if (beatSteps > 0) clearRange(c, kLD, e.bar, L - beatSteps, L);
    }
}

// ---------------------------------------------------------------------------------------------
// Techno. Sources: Smith 2025 p.427 (techno: subtler, less obvious build-ups); Butler 2001
// [17] (drum pattern altered only very slightly before a change); Solberg 2014 / Smith 2025
// (kick removal; snare densifying). One small change per event.
// ---------------------------------------------------------------------------------------------
// 2026-11-29 rewrite (research file "fill_research_techno"). Kick drop = an intensity ladder;
// FILL picks the stage (FILL -> stage mapping and the stage order inside a drop length =
// 推桿對應，非文獻):
//   1. kick kept, velocity lowered over the whole event bar (Solberg 2014 pp.70-71, 未核實: in Build-up 2
//      of "Body" the bass drum is "mixed quite lower" through the section; Smith 2025 p.424:
//      kick "EQ'ed a little lighter" through the breakdown). Every unlocked kick in the event
//      bar is lowered (2026-11-29 second pass; the old "last beat that holds a kick" window had
//      no source). The amount x 0.9 -> x 0.5 across the stage = 推桿對應，非文獻 (how much in
//      practice: 查無).
//   2. drop 1 beat -> 2 beats -> the whole bar (Smith 2021 ¶3.11: breaks of 1 beat, 2 beats or a
//      whole bar, 3 beats rare, in which the whole texture thins down to cue sounds; the program
//      only drops the kick, so ¶3.11 gives the break lengths and does not directly support a
//      kick-only drop; Iler 2011 pp.25-35, 未核實, rest measure; Computer Music 2012 end-bar
//      cuts). Every drop adds one sourced device at the same time, never deletion alone (Iler
//      2011 p.13 note 22, 未核實: tension comes from what is added):
//        - (removed 2026-11-29 integration) single snare cue hit: Smith 2021 ¶3.11 / ¶3.16 /
//          ¶4.9 place a cue inside the break but give no step for a single hit (查無), so the
//          cue is not written.
//        - 16th pickups before beats 2 and 4, GROOVE, 16-step GROOVE only (Stroh 1997, Univ.
//          Oldenburg handout Blatt 3c)
//        - one kick on the last beat of the dropped span, FOUNDATION (Iler 2011 p.51, 未核實, bass drum
//          lead)
//      Not used: "only the off-beat hat left" (Smith 2021 ¶3.15) - the hat is TIMELINE, which
//      the fill engine never writes.
//   Stages with a 16-step GROOVE taking part: lower, 1 beat + pickup before beat 4, 2 beats +
//   both pickups, bar + both pickups, bar + pickups + last-beat kick. Otherwise (no GROOVE, or
//   a GROOVE that is not 16 steps, so no pickup): lower, 2 beats + last-beat kick, bar +
//   last-beat kick (a 1-beat drop has no device left there). Light events use the first three
//   stages.
// Densify (GROOVE): stronger = longer + reaches the finest division earlier + steeper
// velocity ramp (Iler 2011 pp.11-13, 未核實):
//   - length 1 beat -> one bar (heavy) / 1 -> 2 beats (light) with FILL; one-bar 16th roll
//     at the top = Native Instruments 2024 (Tim Cant: 909 roll, one bar of 16ths, density
//     constant, only velocity rising); the continuous FILL -> length mapping = 推桿對應，非文獻.
//   - divisions quarter -> eighth -> 16th, each twice as fast. Section split at FILL 0 = Attack
//     Magazine Roll 9 (4 quarters + 4 eighths + 8 sixteenths: halves / quarters of the span);
//     at FILL 1 = all 16ths (NI 2024). Linear in between = 推桿對應，非文獻.
//   - velocity ramp start 0.6 -> 0.13 and end 0.75 -> 1.0 with FILL (top = Computer Music 2017:
//     16 -> 127 straight line; MusicRadar 2019: rolls start around 60-70); endpoints below the
//     top = 推桿對應，非文獻.
// Step counts (2026-11-29 second pass): every source (Solberg 2014, Smith 2021, Iler 2011 (未核實),
// Attack Magazine 2020, Computer Music 2017, NI 2024) works in 4/4 quarters / eighths / 16ths;
// none covers a grid that is not a multiple of 4. A role whose length is not a multiple of 4
// takes no part in a Techno fill (the old "roll on every step" had no source and is removed);
// when neither form can be written for that reason, the event gives no fill and no landing.
enum : int { kTeLower = 0, kTeD1Pick, kTeD2Pick, kTeBarPick, kTeBarPickKick, kTeD2Kick, kTeBarKick };

/// The role's length is a 4/4 grid (multiple of 4); only such lengths have Techno sources.
bool technoGrid(const FillCtx& c, int r) {
    const int L = roleLen(c, r);
    return L > 0 && L % 4 == 0;
}

/// The role takes part in a Techno fill: joins and has a sourced (multiple-of-4) length.
bool technoJoins(const FillCtx& c, int r) { return joins(c, r) && technoGrid(c, r); }

/// Kick drop is audible only when FOUNDATION joins and has an unlocked hit in the event bar.
bool technoKickDropAudible(const FillCtx& c) {
    if (!joins(c, kFD)) return false;
    const int L = roleLen(c, kFD);
    RoleLanes ln;
    if (!roleLanes(c.out, c.locks, kFD, c.ev->bar, ln)) return false;
    for (int st = 0; st < L && st < ln.len; st++)   // per cell: an unlocked cell with a hit
        for (int i = 0; i < ln.n; i++) if (!ln.lk(i, st) && ln.ln[i].vel[st] > 0.0f) return true;
    return false;
}

int technoKickLadder(const FillCtx& c, bool heavy, int* out) {
    int n = 0;
    out[n++] = kTeLower;
    // 2026-11-29 integration: the cue stages are removed (exact step of a single-hit cue 查無).
    // Pickups exist only on a 16-step GROOVE; any other GROOVE uses the kick-device ladder.
    if (technoJoins(c, kGR) && roleLen(c, kGR) == 16) {
        out[n++] = kTeD1Pick;
        out[n++] = kTeD2Pick;
        out[n++] = kTeBarPick;
        out[n++] = kTeBarPickKick;
    } else {
        out[n++] = kTeD2Kick;
        out[n++] = kTeBarKick;
    }
    return heavy ? n : std::min(n, 3);
}

void planTechno(FillCtx& c, FillEvent& e) {
    // Kick drop / densify by a fixed 50 / 50 draw: 使用者 2026-11-30 裁示保留（原 #12）：比例無出處
    e.type = evRand(c, e.bar, -1, kRTeKind) < 0.5f ? UR_FILL_TYPE_TE_KICKDROP : UR_FILL_TYPE_TE_DENSIFY;
    // 2026-11-29 fix (FILL 100 without a fill): the drawn form falls back to the other form when
    // it cannot be heard (kick drop with nothing to drop / FOUNDATION not taking part; densify
    // with GROOVE not taking part). Both forms are the sourced pair (Solberg 2014 / Smith 2025).
    // 2026-11-29 second pass: a form whose role length is not a multiple of 4 has no source
    // (every Techno source is 4/4); it is not available. When a form is missing only for that
    // reason and the other form is not available either, the event gives no fill at all
    // (type NONE: no window, no landing fallback).
    const bool kickHeard = technoKickDropAudible(c);
    const bool densJoin = joins(c, kGR);
    const bool kickOk = kickHeard && technoGrid(c, kFD);
    const bool densOk = densJoin && technoGrid(c, kGR);
    if (e.type == UR_FILL_TYPE_TE_KICKDROP && !kickOk && densOk) e.type = UR_FILL_TYPE_TE_DENSIFY;
    else if (e.type == UR_FILL_TYPE_TE_DENSIFY && !densOk && kickOk) e.type = UR_FILL_TYPE_TE_KICKDROP;
    const bool gridBlocked = (kickHeard && !kickOk) || (densJoin && !densOk);
    if (!kickOk && !densOk && gridBlocked) e.type = UR_FILL_TYPE_NONE;
}

/// Lower every unlocked kick in the event bar (Solberg 2014 pp.70-71, 未核實; Smith 2025 p.424: the lighter
/// kick lasts through the section). Pass 1; locked cells kept per cell.
void technoLower(FillCtx& c, float factor) {
    if (c.pass != 1) return;
    const int L = roleLen(c, kFD);
    RoleLanes ln;
    if (L <= 0 || !roleLanes(c.out, c.locks, kFD, c.ev->bar, ln)) return;
    for (int st = 0; st < L && st < ln.len; st++) {
        for (int i = 0; i < ln.n; i++) {
            if (ln.lk(i, st) || !(ln.ln[i].vel[st] > 0.0f)) continue;
            ln.ln[i].vel[st] = storeVelocity(ln.ln[i].vel[st] * factor);
            touch(c, kFD, c.ev->bar, st);
        }
    }
}

void runTechno(FillCtx& c) {
    FillEvent& e = *c.ev;
    if (e.type == UR_FILL_TYPE_TE_KICKDROP) {
        if (!technoJoins(c, kFD)) return;
        int ladder[10];
        const int n = technoKickLadder(c, e.heavy, ladder);
        // Stage i covers FILL in (i/n, (i+1)/n] (upper bound inclusive, same rule as
        // ur_phrase_fill_tier); t in (0, 1] inside the stage. 推桿對應，非文獻.
        const float x = c.fill * (float)n;
        const int i = std::clamp((int)ceilf(x) - 1, 0, n - 1);
        const float t = clamp01(x - (float)i);
        const int stage = ladder[i];
        const int L = roleLen(c, kFD);
        if (stage == kTeLower) { technoLower(c, 0.9f - 0.4f * t); return; }
        // 2026-11-30: later stages keep the stage-1 lowering (x 0.5, the value stage 1 ends on)
        // on the kicks that are not dropped: the lighter kick lasts through the section
        // (Solberg 2014 pp.70-71, 未核實; Smith 2025 p.424). Before, the lowering vanished when the drop
        // started, so pushing FILL made the fill shorter.
        technoLower(c, 0.5f);
        int beats = 4;
        if (stage == kTeD1Pick) beats = 1;
        else if (stage == kTeD2Pick || stage == kTeD2Kick) beats = 2;
        const int nDrop = std::clamp((int)lroundf((float)beats * (float)L / 4.0f), 1, L);
        clearRange(c, kFD, e.bar, L - nDrop, L);
        const bool pick4 = stage == kTeD1Pick || stage == kTeD2Pick || stage == kTeBarPick || stage == kTeBarPickKick;
        const bool pick2 = pick4 && stage != kTeD1Pick;
        const bool kick = stage == kTeBarPickKick || stage == kTeD2Kick || stage == kTeBarKick;
        if (technoJoins(c, kGR)) {
            const int LG = roleLen(c, kGR);
            if (pick2 && LG == 16) put(c, kGR, e.bar, 3, 0, kVelNormal, false);
            if (pick4 && LG == 16) put(c, kGR, e.bar, 11, 0, kVelNormal, false);
        }
        if (kick) put(c, kFD, e.bar, std::min(L - 1, (int)lroundf(3.0f * (float)L / 4.0f)), 0, kVelNormal, false);
        return;
    }
    // Densify only on a 4/4 GROOVE grid (2026-11-29 second pass: the every-step roll for other
    // lengths had no source and is removed; planTechno never picks densify for them).
    if (!technoJoins(c, kGR)) return;
    const int L = roleLen(c, kGR);
    const float x = c.fill;
    const float beatsLen = e.heavy ? 1.0f + 3.0f * x : std::min(2.0f, 1.0f + x);
    const int T = std::clamp((int)lroundf(beatsLen * (float)L / 4.0f), 1, L);
    // 2026-11-30 round 2: the window is cleared up to the second-last step only. The last-step
    // rule means "no new hit on the last step"; the theme's own last-step hit stays (before,
    // the clear removed it and a 1-step window was a pure deletion). Clearing the window's
    // theme GROOVE hits before the roll: 使用者 2026-11-30 裁示保留（原 #25）：清空無出處
    const int beat = L / 4;
    const float q1 = 0.5f * (1.0f - x), q2 = 0.75f * (1.0f - x);
    const float v0 = 0.6f - 0.47f * x, v1 = 0.75f + 0.25f * x;
    auto rollNote = [&](int p, int st) {
        // 2026-11-30: the last step is left empty (the old last-step snare had no source; the
        // Techno plays no landing: the next bar simply starts with its theme downbeat).
        if (st == L - 1) return false;
        int sp = 1;
        const float u = (float)p / (float)T;
        if (u < q1) sp = beat;
        else if (u < q2) sp = (beat % 2 == 0) ? beat / 2 : beat;
        return st % sp == 0;
    };
    // 2026-12-01 r9: no roll note (lane 0) can be written -> no clear, no fill.
    bool rollOk = false;
    for (int p = 0; p < T && !rollOk; p++)
        if (rollNote(p, L - T + p) && cellFree(c, kGR, e.bar, L - T + p, 0)) rollOk = true;
    if (!rollOk) return;
    clearRange(c, kGR, e.bar, L - T, L - 1);
    for (int p = 0; p < T; p++) {
        const int st = L - T + p;
        if (!rollNote(p, st)) continue;
        const float v = T > 1 ? v0 + (v1 - v0) * (float)p / (float)(T - 1) : v1;
        put(c, kGR, e.bar, st, 0, v, false);
    }
}

// ---------------------------------------------------------------------------------------------
// Breakbeat. Sources: Amen break four-bar transcription (Elephant Drums; Hein, Building the
// Amen break; Hein 2025), research file
// fills_research_breakbeat_electronic_2026-11-19.md A.1, read as changes from bars 1-2:
//   bar 3: snare `....x..x.x....x.` (beat-4 snare held back half a beat 12 -> 14, the step-15
//          pickup gone; also Computer Music 2016 "the snares on the fourth beat of each bar are
//          held back for half a beat"); kick `x.x.......x.....` (the step-11 kick of
//          {0,2,10,11} gone, steps 12-15 unchanged).
//   bar 4: snare `.x..x..x.x....x.` (bar-3 change + step-1 pickup); kick `..xx......x.....`
//          (no kick on beat 1, kick on steps 2 and 3; no step-11 kick). The step-10 crash /
//          open hi-hat is TIMELINE and not written (fills never change TIMELINE).
// Hockman 2014 (edits at the bar end; 16th snare rolls with velocity control; rolls before the
// drop).
// 2026-11-29 second pass (使用者裁示「沒有文獻就不能加」): the old 2- and 3-step end edits
// (no Amen bar has that shape, edit length found in no source) are removed; the bar-3 kick
// change now follows the transcription (was: clear the last 4 kick steps). Every source is a
// 16-step four-bar transcription / tutorial and none covers other step counts, so the
// breakbeat fill only touches 16-step roles; a style event with no 16-step role taking part
// gives no fill (no landing either). Which bar form for light / heavy = 推桿對應，非文獻.
// ---------------------------------------------------------------------------------------------
void planBreakbeat(FillCtx& c, FillEvent& e) {
    const bool gr16 = joins(c, kGR) && roleLen(c, kGR) == 16;
    const bool fd16 = joins(c, kFD) && roleLen(c, kFD) == 16;
    // 2026-11-30: the heavy form is one draw for the whole heavy FILL range (before, the draw
    // only ran at tier 4, so FILL 75 -> 76 could swap the roll for the Amen form). The 50%
    // draw itself: 使用者 2026-11-30 裁示保留（原 #13）：比例無出處.
    bool amen = !e.heavy || evRand(c, e.bar, -1, kRBbPick) < 0.5f;
    // The roll is a GROOVE form (Hockman 2014). 2026-11-29 integration: when the roll is the
    // form for this FILL but GROOVE is not a 16-step role, no fill (the old switch to the Amen
    // form had no source: swapping forms by role length is found nowhere).
    if (!amen && !gr16) { e.type = UR_FILL_TYPE_NONE; return; }
    if (!gr16 && !fd16) { e.type = UR_FILL_TYPE_NONE; return; }
    e.type = amen ? UR_FILL_TYPE_BB_AMEN : UR_FILL_TYPE_BB_ROLL;
    // Amen: 0 = bar-3 form (light), 1 = bar-4 form (heavy). Roll: 1 = whole-bar roll.
    e.variant = amen ? (e.heavy ? 1 : 0) : (e.tier == 4 ? 1 : 0);
    e.param = 0;
}

void runBreakbeat(FillCtx& c) {
    FillEvent& e = *c.ev;
    const bool gr16 = joins(c, kGR) && roleLen(c, kGR) == 16;
    const bool fd16 = joins(c, kFD) && roleLen(c, kFD) == 16;
    if (e.type == UR_FILL_TYPE_BB_AMEN) {
        const bool bar4 = e.variant == 1;
        if (gr16) {
            clearRange(c, kGR, e.bar, 12, 16);              // bars 3-4: no snare on 12, 13, 15
            put(c, kGR, e.bar, 14, 0, kVelNormal, false);   // beat-4 snare held back to 14
            if (bar4) put(c, kGR, e.bar, 1, 0, kVelNormal, false);   // bar 4 step-1 pickup
        }
        if (fd16) {
            clearRange(c, kFD, e.bar, 11, 12);              // bars 3-4: step-11 kick gone
            if (bar4) {
                clearRange(c, kFD, e.bar, 0, 4);            // bar 4: no kick on beat 1 ...
                put(c, kFD, e.bar, 2, 0, kVelNormal, false);   // ... kick on steps 2, 3
                put(c, kFD, e.bar, 3, 0, kVelNormal, false);
            }
        }
        return;
    }
    if (gr16) {
        const int L = 16;
        const int n = e.variant == 1 ? L : windowSteps(c, kGR);
        // 2026-12-01 r9: every roll cell (lane 0) locked -> no clear, no roll (the FOUNDATION
        // landing below is then taken back by undoLonelyLandings).
        bool rollOk = false;
        for (int p = 0; p < n && !rollOk; p++) if (cellFree(c, kGR, e.bar, L - n + p, 0)) rollOk = true;
        if (rollOk) {
            clearRange(c, kGR, e.bar, L - n, L);
            for (int p = 0; p < n; p++)
                put(c, kGR, e.bar, L - n + p, 0, n > 1 ? 0.5f + 0.5f * (float)p / (float)(n - 1) : 1.0f, false);
        }
    }
    if (fd16) land(c, kFD, kGR);   // landing after the GROOVE roll (Hockman 2014)
}

void planEvent(FillCtx& c, FillEvent& e) {
    switch (c.style) {
        case kStWA: planWA(c, e); break;
        case kStCuba: planCuba(c, e); break;
        case kStBrazil: planBrazil(c, e); break;
        case kStBalkan: planBalkan(c, e); break;
        case kStIndia: planIndia(c, e); break;
        case kStGamelan: planGamelan(c, e); break;
        case kStElectronic: planElectronic(c, e); break;
        case kStBreakbeat: planBreakbeat(c, e); break;
        case kStTechno: planTechno(c, e); break;
        default: e.type = UR_FILL_TYPE_NONE; break;   // Jazz: not reachable, no fill
    }
}

void runEvent(FillCtx& c) {
    switch (c.style) {
        case kStWA: runWA(c); break;
        case kStCuba: runCuba(c); break;
        case kStBrazil: runBrazil(c); break;
        case kStBalkan: runBalkan(c); break;
        case kStIndia: runIndia(c); break;
        case kStGamelan: runGamelan(c); break;
        case kStElectronic: runElectronic(c); break;
        case kStBreakbeat: runBreakbeat(c); break;
        case kStTechno: runTechno(c); break;
        default: break;
    }
}

// =============================================================================
// Phrase development (DEVELOP), rewritten 2026-11-29.
//
// User ruling 2026-11-29: DEVELOP is part of deciding the original pattern; it must be able
// to add AND remove hits, and the changes must follow each style's own rhythm algorithm (not a
// free hash draw). Every rule names its source; 推桿對應，非文獻 = fader mapping; 換算 = source beats / notation / cycles converted to steps; 使用者 2026-11-30 裁示保留（原 #n）= no source, kept by the user's ruling.
//
// Per role (TIMELINE never) and bar; amount a = ur_phrase_develop_amount (bars 1 / 5 = 0):
//   - Unit = one voice. Gamelan GROOVE / LEAD voices 1 + 2 are one kotekan unit
//     (RhythmEngine::regenerateRole -> KotekanEngine::splitIntoKotekan).
//   - Changes per unit = a x (unit hits in the bar); the fractional part is a fixed draw
//     (推桿對應，非文獻). 0 hits -> no change (DENSITY 0 stays silent, as in the generators).
//   - Each change: add or remove by a fixed 50 / 50 draw (推桿對應，非文獻; the literature only
//     shows roles leaning one way - Polak 2010 ¶53 dunun omits a stroke, Goldberg 2019 p.90 adds
//     ornamentation - with no ratio); falls back to the other operation when the first has no
//     candidate.
//   - Add = the generator call that made this voice, rebuilt on the current bar
//     (RhythmEngine::vcvPrimary / regenerateRole / applyBreakbeat):
//       FOUNDATION voice 1: the extra-hit rule of the generator the style uses (2026-12-01):
//         avoidFoundationOnTimeline -> generateFoundationWithInterlock (style weight,
//         x(1 - avoidance) on a TIMELINE hit, best wins if > 0.1); else (Brazil, Balkan, India,
//         Electronic, Techno) -> generateFoundation (style weight + density > 0.5 expansion
//         0.3 / 0.08, best wins if > 0.05). Both: x0.3 after a hit, x(0.7..1.3) draw.
//       GROOVE voice 1 / 3: generateGrooveWithComplement (x avoidance on FOUNDATION hits,
//         x complementBoost next to them, x0.7 on TIMELINE hits) when the style's interlock
//         config says so, else generate() (style weights + density > 0.5 expansion).
//       LEAD voice 1: generateWithInterlock against GROOVE voice 1 when leadAvoidsGroove,
//         else generate().
//       Voice 2 (non-kotekan, non-Amen): generateWithInterlock against voice 1 of the role,
//         variation 0 as the generator (使用者 2026-12-01 裁示：第 2 聲部產生時不打散（移除 VCV 的
//         variation+0.2，無文獻）).
//       Weighted choice proportional to the weight (weightedSelect).
//       Gamelan kotekan unit: weights of voice 1's generator, the step must be empty in both
//         voices, lane = splitIntoKotekan KOTEKAN_EMPAT rule (sangsih if draw < 0.5, +0.2 on
//         odd steps); polos and sangsih never overlap.
//       Breakbeat FOUNDATION / GROOVE / LEAD: AmenBreakEngine (AMEN_ORIGINAL is the only break
//         the engine uses): only a missing original hit (originals = Amen transcription). Which
//         missing original first: 2026-11-29 the old (0.5 + 0.5 x velocity) x draw ordering had
//         no source and is removed; every missing original now has the same chance (one draw).
//         使用者 2026-11-30 裁示（原 #23）：AmenBreakEngine 的額外權重表（phase 2）查無出處，
//         已移除。Amen 缺音補完後不再加音；該次改動改走減音（下方 Remove 規則）。
//   - Remove = PatternGenerator::applyRest factors (strong beat x0.3, accent x0.5) as the
//     selection weight, times max(0.05, 1 - style weight) (推桿對應，非文獻). Removals per unit
//     <= round(roleMax x hits) with applyRest roleMax (FOUNDATION 0.4, GROOVE / LEAD 1.0;
//     number and rounding = 推桿對應，非文獻). 2026-11-29: the old "a unit keeps at least one
//     hit" rule had no source and is removed (protected steps below still stay).
//   - Never removed: steps with style weight 1.0 (the core strokes that appear in every version
//     of a pattern, Pantaleoni 1972 p.75, p.84; the profile maximum is read as that core, e.g.
//     four-on-the-floor, backbeat); FOUNDATION skeleton steps 0 and beat 3 of the style's
//     generator (generateFoundationWithInterlock len / 2; generateFoundation step 8); GROOVE 3:2 cross-rhythm steps for West Africa / Cuba /
//     Brazil (applyStyleOverlays -> CrossRhythmEngine CR_3_2, always written); Breakbeat Amen
//     original hits.
//   - Added hit velocity: the generator's own formula; Balkan / India then the
//     AsymmetricGroupingEngine::applyToPattern boost (SEVEN_223 / SEVEN_232, voice 1 0.8 / 0.6,
//     voice 2 0.6 / 0.45, as applyStyleOverlays); then generateAccents (FOUNDATION always,
//     GROOVE draw < style weight, LEAD draw < 0.3; +0.2 / -0.05). smoothVelocities is not run
//     so existing hits keep their values (使用者 2026-11-30 裁示維持，原 #14: not smoothing
//     adds no behaviour).
//   - Roles run FOUNDATION, GROOVE, LEAD. 2026-11-30 round 2: interlock references (other
//     roles, voice 1 of the role, TIMELINE) read the theme bar before DEVELOP - the pattern the
//     generator interlocked against - so one unit's changes do not move another unit's picks.
//     The own voice's neighbour rules (x0.3 after a hit, Amen neighbours) read the unit itself.
//   - Draws: ur_overlay_unit with kTagDevelop per (role, unit, bar, change index); each change
//     takes a step the unit has not changed yet (2026-11-30 round 2): a higher DEVELOP only
//     appends changes and never undoes or rewrites an earlier one. Same project -> same
//     result. No saved state.
//   - Locked cells are never written (per cell: role, voice, step; 2026-12-01).
// =============================================================================

using WorldRhythm::StyleProfile;
using DevPG = WorldRhythm::PatternGenerator;

enum : uint64_t { kDevOp = 1, kDevCount, kDevScore, kDevVel, kDevAcc, kDevLane };
enum : int { kKPlain = 0, kKInterlock, kKFoundation, kKGrooveComp, kKAmenKick, kKAmenSnare,
             kKAmenHat, kKAmenCombined };

// 使用者 2026-11-30 裁示（原 #23）：AmenBreakEngine 額外權重表查無出處，DEVELOP 不再使用
// （表已自本段刪除；AmenBreakEngine.hpp 本身未動）。碎拍 DEVELOP 只補 Amen 缺音，其餘只減音。
// AMEN_ORIGINAL original hits (16-step positions) and velocities (AmenBreakEngine.hpp).
constexpr int   kAmenKickPos[2]  = {0, 10};
constexpr float kAmenKickVel[2]  = {1.0f, 0.85f};
constexpr int   kAmenSnarePos[4] = {4, 7, 12, 15};
constexpr float kAmenSnareVel[4] = {1.0f, 0.5f, 1.0f, 0.5f};

inline int devMap(int i, int len) { return (int)lroundf((float)i * 16.0f / (float)len) % 16; }  // PatternGenerator
inline int amenMap(int i, int len) { return ((i * 16) / len) % 16; }                              // AmenBreakEngine
inline bool devStrong(int pos, int len) { int q = len / 4; if (q <= 0) q = 1; return pos % q == 0; }  // isStrongBeat

const float* devRoleWeights(const StyleProfile& s, int role) {
    switch (role) {
        case kTL: return s.timeline;
        case kFD: return s.foundation;
        case kGR: return s.groove;
        default:  return s.lead;
    }
}

struct DevCtx {
    URPatternSnapshot* s = nullptr;
    const URPatternSnapshot* theme = nullptr;   // 2026-11-30 round 2: pre-DEVELOP references
    const bool* touched = nullptr;              // 2026-11-30 round 2: steps this unit already changed
    const URLockMap* locks = nullptr;
    int bar = 0, role = 0, style = 0, len = 0, unit = 0;
};

float devRand(const DevCtx& c, uint64_t kind, int k, int st) {
    return ur_overlay_unit(4 + c.role, c.unit, st, kTagDevelop ^ (kind << 40) ^ ((uint64_t)(uint32_t)k << 8), c.bar);
}

bool devHit(const URPatternSnapshot* s, int bar, int role, int v, int st) {
    const int slot = ur_voice_slot(role, v);
    if (slot < 0 || st < 0 || st >= std::min((int)s->roleLength[role], UR_MAX_STEPS)) return false;
    return s->velocity[bar][slot][st] > 0.0f;
}

bool devLocked(const URLockMap* l, int bar, int role, int v, int st) {
    const int slot = ur_voice_slot(role, v);
    return l && slot >= 0 && l->locked[bar][slot][st];
}

struct DevGen { int kind; int refRole; int refVoice; };

/// The generator call that made (style, role, voice) - RhythmEngine::regenerateRole.
DevGen devGenFor(int style, int role, int v) {
    const DevPG::InterlockConfig cfg = DevPG::getStyleInterlockConfig(style);
    if (style == kStBreakbeat) {   // applyBreakbeat
        if (role == kFD) return {kKAmenKick, -1, -1};
        if (role == kGR && v < 2) return {kKAmenSnare, -1, -1};
        if (role == kLD) return {v == 0 ? kKAmenCombined : kKAmenHat, -1, -1};
    }
    const bool kotekan = style == kStGamelan && (role == kGR || role == kLD) && v < 2;
    const bool primary = v == 0 || (role == kGR && v == 2) || kotekan;   // vcvPrimary / voice 3
    if (!primary) return {kKInterlock, role, 0};                       // voice 2 vs voice 1
    if (role == kFD) return {kKFoundation, -1, -1};
    if (role == kGR) return {cfg.grooveComplementsFoundation ? kKGrooveComp : kKPlain, -1, -1};
    if (cfg.leadAvoidsGroove) return {kKInterlock, kGR, 0};
    return {kKPlain, -1, -1};
}

bool devAmen(int kind) { return kind >= kKAmenKick; }

/// Original Amen hit at step st (mapped (pos * len) / 16); returns its velocity or 0.
float amenOriginal(int kind, int st, int len) {
    float v = 0.0f;
    const bool kick = kind == kKAmenKick || kind == kKAmenCombined;
    const bool snare = kind == kKAmenSnare || kind == kKAmenCombined;
    const bool hat = kind == kKAmenHat || kind == kKAmenCombined;
    if (kick) for (int i = 0; i < 2; i++) if ((kAmenKickPos[i] * len) / 16 == st) v = std::max(v, kAmenKickVel[i]);
    if (snare) for (int i = 0; i < 4; i++) if ((kAmenSnarePos[i] * len) / 16 == st) v = std::max(v, kAmenSnareVel[i]);
    if (hat) for (int i = 0; i < 8; i++) if ((2 * i * len) / 16 == st) v = std::max(v, (i % 2 == 0) ? 0.7f : 0.5f);
    return v;
}

/// Style weight used for removal / protection of this voice.
/// Amen voices: 2026-11-30 the extra-weight table is removed (原 #23), so the style weight is 0
/// and removal uses the applyRest factors only (Amen originals stay protected).
float devStyleWeight(const DevCtx& c, const DevGen& g, int st) {
    if (devAmen(g.kind)) return 0.0f;
    return devRoleWeights(*WorldRhythm::STYLES[c.style], c.role)[devMap(st, c.len)];
}

bool devProtected(const DevCtx& c, const DevGen& g, int st) {
    if (devAmen(g.kind)) return amenOriginal(g.kind, st, c.len) > 0.0f;
    if (devRoleWeights(*WorldRhythm::STYLES[c.style], c.role)[devMap(st, c.len)] >= 0.999f) return true;
    if (c.role == kFD) {
        // Skeleton steps of the generator that made FOUNDATION voice 1 (2026-12-01):
        // generateFoundationWithInterlock beat 3 = len / 2 (PatternGenerator.hpp 397);
        // generateFoundation beat 3 = step 8 when 8 < len (161, 167).
        const bool plain = !DevPG::getStyleInterlockConfig(c.style).avoidFoundationOnTimeline;
        if (st == 0 || st == (plain ? 8 : c.len / 2)) return true;
    }
    if (c.role == kGR && (c.style == kStWA || c.style == kStCuba || c.style == kStBrazil)) {
        static const float kCr32[3] = {0.0f, 0.333f, 0.667f};   // CrossRhythmEngine CR_3_2
        for (float p : kCr32) {
            int cs = (int)(p * (float)c.len);
            if (cs >= c.len) cs = c.len - 1;
            if (cs == st) return true;
        }
    }
    return false;
}

/// weightedSelect weights of generate / generateWithInterlock / generateGrooveWithComplement
/// on the current bar (kGenerationVariation = 0, so no uniform blend; voice 2 too since
/// 使用者 2026-12-01 裁示：第 2 聲部產生時不打散（移除 VCV 的 variation+0.2，無文獻）).
void devWeights(const DevCtx& c, const DevGen& g, int unitHits, float* w) {
    const int L = c.len;
    const float* sw = devRoleWeights(*WorldRhythm::STYLES[c.style], c.role);
    const DevPG::InterlockConfig cfg = DevPG::getStyleInterlockConfig(c.style);
    auto ref = [&](int i) { return g.refRole >= 0 && devHit(c.theme, c.bar, g.refRole, g.refVoice, i); };
    for (int i = 0; i < L; i++) w[i] = sw[devMap(i, L)];
    if (g.kind == kKGrooveComp) {
        for (int i = 0; i < L; i++) {
            const int prev = (i - 1 + L) % L, next = (i + 1) % L;
            if (devHit(c.theme, c.bar, kFD, 0, i)) w[i] *= cfg.avoidanceStrength;
            if (devHit(c.theme, c.bar, kFD, 0, prev) || devHit(c.theme, c.bar, kFD, 0, next)) w[i] *= cfg.complementBoost;
            if (devHit(c.theme, c.bar, kTL, 0, i)) w[i] *= 0.7f;
        }
        return;   // generateGrooveWithComplement has no density expansion
    }
    if (g.kind == kKInterlock) {
        for (int i = 0; i < L; i++) {
            const int prev = (i - 1 + L) % L, next = (i + 1) % L;
            if (ref(i)) w[i] *= 0.2f;
            if (ref(prev) || ref(next)) w[i] *= 1.3f;
        }
    }
    const float d = (float)unitHits / (float)L;   // generator density = onsets / length
    if (d > 0.5f) {
        const float e = (d - 0.5f) * 2.0f;
        float src[UR_MAX_STEPS];
        for (int i = 0; i < L; i++) src[i] = w[i];
        for (int i = 0; i < L; i++) {
            if (!(src[i] < 0.01f)) continue;
            const int prev = (i - 1 + L) % L, next = (i + 1) % L;
            const float nb = std::max(src[prev], src[next]);
            if (g.kind == kKInterlock) {
                if (ref(i)) continue;
                if (nb > 0.1f) w[i] = nb * 0.4f * e;
                else if (!ref(prev) && !ref(next)) w[i] = 0.1f * e;
            } else {
                w[i] = nb > 0.1f ? nb * 0.4f * e : 0.1f * e;
            }
        }
    }
}

/// AsymmetricGroupingEngine::generateAccentPattern for the style default grouping.
float devGroupAccent(int style, int st) {
    const int cyc = st % 14;   // 7 small beats x stepsPerSmallBeat 2
    if (style == kStBalkan) {  // SEVEN_223 {1.0, 0.7, 0.85}
        if (cyc == 0) return 1.0f;
        if (cyc == 4) return 0.7f;
        if (cyc == 8) return 0.85f;
    } else {                   // India SEVEN_232 {1.0, 0.85, 0.7}
        if (cyc == 0) return 1.0f;
        if (cyc == 4) return 0.85f;
        if (cyc == 10) return 0.7f;
    }
    return 0.0f;
}

/// Write an added hit: style overlay (applyStyleOverlays), then generateAccents.
void devWriteAdd(const DevCtx& c, int voice, int st, float vel, int k) {
    if ((c.style == kStBalkan || c.style == kStIndia) && voice < 2) {
        const float intensity = c.style == kStBalkan ? (voice == 0 ? 0.8f : 0.6f) : (voice == 0 ? 0.6f : 0.45f);
        const float accent = devGroupAccent(c.style, st);
        if (accent > 0.0f) vel = std::clamp(vel * (1.0f + (accent - 0.5f) * intensity * 0.4f), 0.0f, 1.0f);
        else vel = std::clamp(vel * (1.0f - intensity * 0.15f), 0.0f, 1.0f);
    }
    const float* sw = devRoleWeights(*WorldRhythm::STYLES[c.style], c.role);
    const float u = devRand(c, kDevAcc, k, st);
    bool acc = false;
    if (c.role == kFD) acc = true;
    else if (c.role == kGR) acc = u < sw[devMap(st, c.len)];
    else if (c.role == kLD) acc = u < 0.3f;
    vel = acc ? std::min(1.0f, vel + 0.2f) : std::max(0.15f, vel - 0.05f);
    const int slot = ur_voice_slot(c.role, voice);
    c.s->velocity[c.bar][slot][st] = storeVelocity(vel);
    c.s->accent[c.bar][slot][st] = acc ? 1 : 0;
}

struct DevUnit { int n = 0; int voice[2] = {0, 0}; bool kotekan = false; };

int devUnitHits(const DevCtx& c, const DevUnit& u) {
    int h = 0;
    for (int st = 0; st < c.len; st++)
        for (int i = 0; i < u.n; i++)
            if (devHit(c.s, c.bar, c.role, u.voice[i], st)) { h++; break; }
    return h;
}

/// Add candidate: every voice of the unit is empty at st (kotekan: polos and sangsih never
/// overlap) and at least one voice's cell is unlocked. 2026-12-01 per-cell lock: before, a lock
/// on either kotekan voice removed the step; now only the locked cell is kept and the add goes
/// to the unlocked voice (devAddVoice). Single-voice units: same as before (the cell itself).
bool devUnitEmptyAt(const DevCtx& c, const DevUnit& u, int st) {
    if (c.touched && c.touched[st]) return false;   // a removed step is not re-added
    bool anyFree = false;
    for (int i = 0; i < u.n; i++) {
        if (devHit(c.s, c.bar, c.role, u.voice[i], st)) return false;
        if (!devLocked(c.locks, c.bar, c.role, u.voice[i], st)) anyFree = true;
    }
    return anyFree;
}

/// One add on the unit (change index k). Returns the step, or -1 when there is no candidate.
int devAdd(const DevCtx& c, const DevUnit& u, int unitHits, int k) {
    const int L = c.len;
    const DevGen g = devGenFor(c.style, c.role, u.voice[0]);
    const float velDraw = devRand(c, kDevVel, k, 0) - 0.5f;   // velVar
    int pick = -1;
    float vel = 0.0f;

    if (g.kind == kKFoundation) {
        // 2026-12-01 (paper 6.4 "each role's generator rule"): the extra-hit rule of the
        // generator that actually made FOUNDATION voice 1 for this style (RhythmEngine::vcvPrimary):
        //   avoidFoundationOnTimeline -> generateFoundationWithInterlock (PatternGenerator.hpp
        //     370-457): style weight, x(1 - avoidance) on a TIMELINE hit, no expansion, > 0.1,
        //     velocity 0.55 + best score x 0.25.
        //   else (Brazil, Balkan, India, Electronic, Techno) -> generateFoundation (138-237):
        //     style weight with the density > 0.5 expansion (0.3 / 0.08), > 0.05, velocity
        //     0.55 + expanded weight x 0.25.
        //   Both: x0.3 after a hit, x(0.7 + draw x 0.6).
        const DevPG::InterlockConfig cfg = DevPG::getStyleInterlockConfig(c.style);
        const bool plain = !cfg.avoidFoundationOnTimeline;
        const float* sw = devRoleWeights(*WorldRhythm::STYLES[c.style], c.role);
        float fw[UR_MAX_STEPS];
        for (int i = 0; i < L; i++) fw[i] = sw[devMap(i, L)];
        const float d = (float)unitHits / (float)L;   // generator density = onsets / length (as devWeights)
        if (plain && d > 0.5f) {   // generateFoundation expansion (in place, as the generator)
            const float e = (d - 0.5f) * 2.0f;
            for (int i = 0; i < L; i++) {
                if (!(fw[i] < 0.01f)) continue;
                const int prev = (i - 1 + L) % L, next = (i + 1) % L;
                const float nb = std::max(fw[prev], fw[next]);
                fw[i] = nb > 0.1f ? nb * 0.3f * e : 0.08f * e;
            }
        }
        float best = 0.0f;
        for (int i = 0; i < L; i++) {
            if (!devUnitEmptyAt(c, u, i)) continue;
            float w = fw[i];
            if (!plain && devHit(c.theme, c.bar, kTL, 0, i)) w *= (1.0f - cfg.avoidanceStrength);
            if (devHit(c.s, c.bar, c.role, u.voice[0], (i - 1 + L) % L)) w *= 0.3f;
            w *= 0.7f + devRand(c, kDevScore, k, i) * 0.6f;
            if (w > best) { best = w; pick = i; }
        }
        if (pick < 0 || !(best > (plain ? 0.05f : 0.1f))) return -1;
        vel = std::clamp(0.55f + (plain ? fw[pick] : best) * 0.25f + velDraw * 0.2f, 0.45f, 0.8f);
    } else if (devAmen(g.kind)) {
        // Phase 1: a missing original hit (AmenBreakEngine phase order). 2026-11-29: no
        // ordering among missing originals (old velocity-weighted order had no source) - one
        // draw, every missing original equally likely.
        int nMiss = 0;
        for (int i = 0; i < L; i++)
            if (amenOriginal(g.kind, i, L) > 0.0f && devUnitEmptyAt(c, u, i)) nMiss++;
        if (nMiss > 0) {
            int j = std::min(nMiss - 1, (int)(devRand(c, kDevScore, k, 0) * (float)nMiss));
            for (int i = 0; i < L; i++) {
                const float ov = amenOriginal(g.kind, i, L);
                if (!(ov > 0.0f) || !devUnitEmptyAt(c, u, i)) continue;
                if (j-- == 0) { pick = i; vel = ov; break; }
            }
        }
        // 使用者 2026-11-30 裁示（原 #23）：額外權重表（舊 phase 2）已移除。沒有缺音 = 不加音，
        // 呼叫端改走減音。
        if (pick < 0) return -1;
    } else {
        // weightedSelect: probability proportional to weight.
        float w[UR_MAX_STEPS];
        devWeights(c, g, unitHits, w);
        float sum = 0.0f;
        for (int i = 0; i < L; i++) if (devUnitEmptyAt(c, u, i) && w[i] > 0.0f) sum += w[i];
        if (!(sum > 0.0f)) return -1;
        float x = devRand(c, kDevScore, k, 0) * sum;
        for (int i = 0; i < L; i++) {
            if (!devUnitEmptyAt(c, u, i) || !(w[i] > 0.0f)) continue;
            pick = i;
            if (x <= w[i]) break;
            x -= w[i];
        }
        if (pick < 0) return -1;
        float bv = 0.25f + w[pick] * 0.5f;
        if (devStrong(pick, L)) bv += 0.2f;
        vel = std::clamp(bv + velDraw * 0.24f, 0.2f, 1.0f);
    }

    int voice = u.voice[0];
    if (u.kotekan) {   // splitIntoKotekan, KOTEKAN_EMPAT (KotekanEngine::getRecommendedType(5))
        const float ratio = 0.5f + ((pick % 2 == 1) ? 0.2f : 0.0f);
        voice = devRand(c, kDevLane, k, pick) < ratio ? u.voice[1] : u.voice[0];
        // Per-cell lock (2026-12-01): the drawn voice's cell is locked -> the other voice, whose
        // cell devUnitEmptyAt found unlocked. The locked cell is never written.
        if (devLocked(c.locks, c.bar, c.role, voice, pick)) voice = voice == u.voice[0] ? u.voice[1] : u.voice[0];
    }
    if (devLocked(c.locks, c.bar, c.role, voice, pick)) return -1;   // guard: never write a locked cell
    devWriteAdd(c, voice, pick, vel, k);
    return pick;
}

/// One removal on the unit (change index k). Returns the step, or -1 when there is no candidate.
/// 2026-11-30 round 2: a step this unit already changed (an added hit) is not a candidate.
int devRemove(const DevCtx& c, const DevUnit& u, int k) {
    float wsum = 0.0f;
    float w[2][UR_MAX_STEPS] = {};
    for (int li = 0; li < u.n; li++) {
        const int v = u.voice[li];
        const DevGen g = devGenFor(c.style, c.role, v);
        const int slot = ur_voice_slot(c.role, v);
        for (int st = 0; st < c.len; st++) {
            if (!devHit(c.s, c.bar, c.role, v, st) || devLocked(c.locks, c.bar, c.role, v, st)) continue;
            if (c.touched && c.touched[st]) continue;
            if (devProtected(c, g, st)) continue;
            float x = 1.0f;
            if (devStrong(st, c.len)) x *= 0.3f;                  // applyRest
            if (c.s->accent[c.bar][slot][st]) x *= 0.5f;          // applyRest
            x *= std::max(0.05f, 1.0f - devStyleWeight(c, g, st));   // 推桿對應，非文獻
            w[li][st] = x;
            wsum += x;
        }
    }
    if (!(wsum > 0.0f)) return -1;
    float x = devRand(c, kDevScore, k, 1) * wsum;
    int pl = -1, ps = -1;
    for (int li = 0; li < u.n && pl < 0; li++)
        for (int st = 0; st < c.len; st++) {
            if (!(w[li][st] > 0.0f)) continue;
            pl = li; ps = st;
            if (x <= w[li][st]) break;
            x -= w[li][st];
            pl = -1;
        }
    if (pl < 0) {   // float rounding: take the last candidate
        for (int li = 0; li < u.n; li++)
            for (int st = 0; st < c.len; st++)
                if (w[li][st] > 0.0f) { pl = li; ps = st; }
    }
    if (pl < 0) return -1;
    const int slot = ur_voice_slot(c.role, u.voice[pl]);
    c.s->velocity[c.bar][slot][ps] = 0.0f;
    c.s->accent[c.bar][slot][ps] = 0;
    return ps;
}

/// DEVELOP on the whole phrase (in place). See the section header.
void developPhrase(URPatternSnapshot* s, const URPatternSnapshot* theme, const URLockMap* locks,
                   const URPhraseParams* phrase, float develop, int bars) {
    if (!(develop > 0.0f)) return;
    for (int r = kFD; r <= kLD; r++) {
        DevCtx c;
        c.s = s;
        c.theme = theme;
        c.locks = locks;
        c.role = r;
        c.style = phrase ? std::clamp((int)phrase->internalStyle[r], 0, 9) : 0;
        c.len = std::clamp((int)s->roleLength[r], 0, UR_MAX_STEPS);
        if (c.len <= 0) continue;
        DevUnit units[3];
        int nu = 0;
        if (c.style == kStGamelan && (r == kGR || r == kLD)) {
            units[nu].n = 2; units[nu].voice[0] = 0; units[nu].voice[1] = 1; units[nu].kotekan = true; nu++;
            if (r == kGR) { units[nu].n = 1; units[nu].voice[0] = 2; nu++; }
        } else {
            for (int v = 0; v < ur_role_voice_count(r); v++) { units[nu].n = 1; units[nu].voice[0] = v; nu++; }
        }
        const float roleMax = r == kFD ? 0.4f : 1.0f;   // applyRest; 推桿對應，非文獻
        for (int b = 0; b < bars; b++) {
            const float a = ur_phrase_develop_amount(develop, b, r);
            if (!(a > 0.0f)) continue;
            c.bar = b;
            for (int ui = 0; ui < nu; ui++) {
                c.unit = ui;
                const DevUnit& u = units[ui];
                const int hits = devUnitHits(c, u);
                if (hits <= 0) continue;
                const float x = a * (float)hits;
                const int m = (int)x + (devRand(c, kDevCount, 0, 0) < (x - (float)(int)x) ? 1 : 0);
                const int cap = (int)lroundf(roleMax * (float)hits);
                int removed = 0;
                // 2026-11-30 round 2 (paper 6.4 "a higher DEVELOP only appends"): every change
                // touches a step this unit has not changed yet, so a later change never undoes or
                // rewrites an earlier one.
                bool touched[UR_MAX_STEPS] = {};
                c.touched = touched;
                for (int k = 0; k < m; k++) {
                    const bool wantRemove = devRand(c, kDevOp, k, 0) < 0.5f;
                    // 2026-11-29: "keep at least one hit per unit" removed (no source).
                    const bool canRemove = removed < cap;
                    int st = -1;
                    if (wantRemove && canRemove) st = devRemove(c, u, k);
                    if (st >= 0) { removed++; touched[st] = true; continue; }
                    // Add uses hit count of the theme bar for its density (generator density).
                    st = devAdd(c, u, hits, k);
                    if (st >= 0) { touched[st] = true; continue; }
                    if (!wantRemove && canRemove) {
                        st = devRemove(c, u, k);
                        if (st >= 0) { removed++; touched[st] = true; }
                    }
                }
                c.touched = nullptr;
            }
        }
    }
}

} // namespace

inline void ur_compose_phrase(const URPatternSnapshot* base, const URRoleOverlay* overlay,
                       const URLockMap* locks, const URPhraseParams* phrase,
                       URPatternSnapshot* out, URPhraseInfo* info) {
    if (!base || !out) return;
    // Keep the theme facts the fill engine reads before `out` (which may alias base) changes.
    const URPatternSnapshot* theme = base;
    URPatternSnapshot themeCopy;
    if (out == base) { themeCopy = *base; theme = &themeCopy; }
    if (out != base) *out = *base;
    if (info) memset(info, 0, sizeof(*info));
    const int bars = std::clamp((int)out->numBars, 0, UR_MAX_BARS);
    const float develop = phrase ? clamp01(phrase->develop) : 0.0f;
    const float fill = phrase ? clamp01(phrase->fill) : 0.0f;
    // 2026-11-28 GHOST is re-drawn on every loop pass (user ruling); 0 = first pass.
    const int ghostCycle = phrase ? (int)phrase->ghostCycle : 0;

    // 1. Development (2026-11-29: style-rule add / remove; part of the original pattern).
    developPhrase(out, theme, locks, phrase, develop, bars);
    if (info) info->developed = *out;

    // 2. The four bar-independent overlay knobs (FILL handled below), compared against base +
    //    DEVELOP.
    for (int r = 0; r < UR_NUM_ROLES; r++) {
        URRoleOverlay k = {0, 0, 0, 0, 0};
        if (overlay) k = overlay[r];
        k.fill = 0.0f;
        if (ur_overlay_is_neutral(&k)) continue;
        for (int b = 0; b < bars; b++) ur_compose_role_bar_cycle(out, &k, locks, r, b, ghostCycle);
    }

    // 3. Fills (event-based, see the section header).
    const int tier = ur_phrase_fill_tier(fill);
    if (tier == 0 || bars < 2) return;
    // 2026-11-30 round 2: the fill info must match what is heard. The output before the fill
    // is kept, and a bar / role whose cells did not change reports no fill (before, a window
    // that only cleared empty steps reported a fill with the output equal to FILL 0).
    URPatternSnapshot preFill;
    if (info) preFill = *out;

    FillCtx c;
    c.base = theme;
    c.out = out;
    c.locks = locks;
    c.bars = bars;
    c.style = phrase ? std::clamp((int)phrase->internalStyle[kLD], 0, 9) : 0;   // event style = LEAD's style
    if (c.style == kStJazz) return;
    c.fill = fill;
    c.fillSeed = phrase ? phrase->fillSeed : 0u;
    for (int r = 0; r < UR_NUM_ROLES; r++) {
        c.roleSeed[r] = phrase ? phrase->roleFillSeed[r] : 0u;
        c.part[r] = overlay ? clamp01(overlay[r].fill) : 0.0f;
        const int len = std::clamp((int)theme->roleLength[r], 0, UR_MAX_STEPS);
        for (int b = 0; b < bars && !c.hasHits[r]; b++)
            for (int v = 0; v < ur_role_voice_count(r) && !c.hasHits[r]; v++)
                for (int st = 0; st < len; st++)
                    if (theme->velocity[b][ur_voice_slot(r, v)][st] > 0.0f) { c.hasHits[r] = true; break; }
    }
    c.fast = phrase && phrase->tempo >= UR_PHRASE_FAST_TEMPO;
    c.tempo = phrase ? phrase->tempo : 0.0f;
    c.clave = detectClave(theme);
    for (int b = 0; b < UR_MAX_BARS; b++)
        for (int r = 0; r < UR_NUM_ROLES; r++) c.minStep[b][r] = UR_MAX_STEPS;

    // Bar plan: one event on the last bar of the phrase (Habersat n.d.; Maurisson n.d.; Iler
    // 2011 p.7 note 17, p.11, 未核實; see the section header). BARS 1 none (bars < 2 returned above).
    // BARS 2-3 light, BARS >= 4 heavy (推桿對應, 非文獻). 2026-11-29: the light event on bar 4
    // of BARS >= 5 is removed (查無; Maurisson: an eight-bar phrase keeps its first seven bars).
    FillEvent ev[2];
    int heavyIdx = -1, lightIdx = -1, nev = 0;
    if (bars <= 3) { lightIdx = nev; ev[nev].bar = bars - 1; ev[nev].heavy = false; nev++; }
    else { heavyIdx = nev; ev[nev].bar = bars - 1; ev[nev].heavy = true; nev++; }
    for (int i = 0; i < nev; i++) {
        ev[i].tier = tier;
        ev[i].beats = ur_phrase_fill_beats(fill, ev[i].heavy ? 1 : 0);
    }
    // Plan the heavy event first: its claims win; a light event on a claimed bar is dropped.
    bool active[2] = {false, false};
    const int order[2] = {heavyIdx, lightIdx};
    for (int idx : order) {
        if (idx < 0) continue;
        FillEvent& e = ev[idx];
        if (c.used[e.bar]) continue;
        c.used[e.bar] = true;
        c.ev = &e;
        planEvent(c, e);
        if (e.claimBar >= 0) c.used[e.claimBar] = true;
        if (e.setupBar >= 0) c.used[e.setupBar] = true;
        active[idx] = e.type != UR_FILL_TYPE_NONE;
    }

    for (int pass = 0; pass < 2; pass++) {
        c.pass = pass;
        for (int i = 0; i < nev; i++) {
            if (!active[i]) continue;
            c.ev = &ev[i];
            runEvent(c);
        }
    }
    // 2026-11-30 round 5: a landing that follows fill notes is taken back when the role it
    // follows wrote none (論文 6.5「落點與退路」: landings follow fill notes; Balkan, India sam
    // and Electronic build landings may stand alone). See land().
    for (int i = 0; i < nev; i++) {
        if (!active[i]) continue;
        c.ev = &ev[i];
        undoLonelyLandings(c);
    }
    // 2026-11-29 fix (FILL > 0 without any fill): an event whose sourced form gives no part to
    // any taking-part role (e.g. West Africa break = LEAD only, LEAD FILL 0) writes nothing.
    // Before 2026-11-29 it then took a conservative fallback: the taking-part roles played the landing.
    // 2026-11-29 (common rules, user ruling "沒有文獻就不能加"): a landing-only fallback has a
    // source for Balkan only (below), so every other style plays no fill in that case (a style
    // with its own sourced landing calls land() inside its own block).
    // 2026-11-30 round 5: land() no longer sets `written`; the fallback still runs only when the
    // event neither touched a window cell nor left a landing (same trigger as before). "Touched"
    // = touch() ran: an unlocked cell was cleared or written; a clear alone counts, so an event
    // that only cleared cells takes no fallback (論文 6.5).
    c.pass = 0;
    for (int i = 0; i < nev; i++) {
        if (!active[i] || ev[i].written || ev[i].landedAny) continue;
        if (c.style != kStBalkan) continue;
        c.ev = &ev[i];
        for (int r = kFD; r <= kLD; r++) {
            // Balkan: every taking-part role on the downbeat: Kirilov 2021 pp.57-59
            // (accompanists and drummers emphasize the first beat; the first beat is always a
            // hyperbeat), Goldberg 2019 pp.95-96 (position 1: beater and switch together in over
            // 50% of bars).
            if (joins(c, r)) land(c, r, kLandAlone);
        }
    }

    if (!info) return;
    bool roleChanged[UR_MAX_BARS][UR_NUM_ROLES] = {};
    bool anyChanged = false;
    for (int b = 0; b < bars; b++)
        for (int r = 0; r < UR_NUM_ROLES; r++) {
            const int len = std::clamp((int)out->roleLength[r], 0, UR_MAX_STEPS);
            for (int v = 0; v < ur_role_voice_count(r) && !roleChanged[b][r]; v++) {
                const int s = ur_voice_slot(r, v);
                for (int st = 0; st < len; st++)
                    if (out->velocity[b][s][st] != preFill.velocity[b][s][st] ||
                        out->accent[b][s][st] != preFill.accent[b][s][st]) { roleChanged[b][r] = true; break; }
            }
            anyChanged = anyChanged || roleChanged[b][r];
        }
    if (!anyChanged) return;
    // Reporting rule (2026-11-30 round 5): report only when the output changed, and always
    // report when it changed. There is one event per phrase (on the last bar), so every cell the
    // fill engine changed belongs to it: the event bar, a claimed or set-up bar, the landing on
    // step 0 of the next bar (Balkan, India, a landing after notes, Electronic build), and the
    // Gamelan angsel rest in the two bars after the event. Before (round 3), only the event's own
    // bars counted, plus the Balkan fallback landing and the Electronic build landing, so a
    // Balkan or India landing alone and the Gamelan rest bars changed the output with no fillBar.
    // Info only; the output is unchanged.
    // 使用者 2026-11-30 裁示（總表 28）：電子 build 的 FOUNDATION 視窗本來就沒有音、
    // 只有小節末落點力度改變時，算過門：力度照改，並回報過門（fillBar 標在事件小節；FOUNDATION
    // 在它視窗所在的事件小節回報 fillType / fillSteps）。只在落點力度或重音真的有改變時才回報；
    // 落點與主題相同時（沒有可聽見的改變）仍不回報（第三輪的修法保留）。
    bool landType[UR_MAX_BARS][UR_NUM_ROLES] = {};   // role reported by the 總表 28 landing rule
    for (int i = 0; i < nev; i++) {
        if (!active[i]) continue;
        const int evBars[3] = {ev[i].bar, ev[i].claimBar, ev[i].setupBar};
        bool ownBars = false;
        for (int k = 0; k < 3 && !ownBars; k++) {
            const int b = evBars[k];
            if (b < 0 || b >= bars) continue;
            for (int r = 0; r < UR_NUM_ROLES; r++) if (roleChanged[b][r]) { ownBars = true; break; }
        }
        const int nb = (ev[i].bar + 1) % bars;
        if (!ownBars && c.style == kStElectronic && ev[i].type == UR_FILL_TYPE_EL_BUILD &&
            roleChanged[nb][kFD]) {
            for (int k = 0; k < 2; k++) {   // event bar and claimed bar (FOUNDATION window bars)
                const int b = evBars[k];
                if (b >= 0 && b < bars && c.type[b][kFD]) landType[b][kFD] = true;
            }
        }
        info->fillBar[ev[i].bar] = ev[i].heavy ? UR_FILL_BAR_BIG : UR_FILL_BAR_SHORT;
    }
    for (int b = 0; b < bars; b++)
        for (int r = 0; r < UR_NUM_ROLES; r++) {
            if (!c.type[b][r] || !(roleChanged[b][r] || landType[b][r])) continue;
            info->fillType[b][r] = c.type[b][r];
            info->fillSteps[b][r] = (int8_t)std::max(0, roleLen(c, r) - c.minStep[b][r]);
        }
}

} // namespace urvcv
