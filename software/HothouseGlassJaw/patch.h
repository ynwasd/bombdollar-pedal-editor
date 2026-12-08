#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>

// Independent patch for a Hothouse tracking synth.
// Parameter order matches the on-screen editor. Nothing here is copied from
// Bananana's firmware. The published 1.1 update file is scrambled (entropy 8.0)
// and was not used as source.

namespace glassjaw {

enum Param : int {
    OscAWave, OscAPitch, OscAVol, OscASync, OscAMorph, OscAPlay,
    OscBWave, OscBPitch, OscBTune, OscBVol,
    Sens, Comp, Dry, Wet, Route,
    Oct, Chrom, Hnx, Glide, Track,
    FiltType, FiltFreq, FiltRes, FiltAdsr,
    Clip, Drive, KeyTrk, FiltMix,
    AmpA, AmpD, AmpS, AmpR,
    FltA, FltD, FltS, FltR,
    ModA, ModD, ModS, ModR,
    DistType, DistGain, DistTone, DistMix,
    FxType, FxRate, FxDepth, FxMix,
    DelType, DelTime, DelFb, DelMix,
    RevType, RevTime, RevDamp, RevMix,
    Lfo1Wave, Lfo1Rate, Lfo2Wave, Lfo2Rate,
    EnvSens, EnvAtk, EnvRls,
    TuneA4, Jitter, ScaleKey, Temper,
    Mod0,
    ParamCount = Mod0 + 28
};

struct Bound { float min, max; bool integer; };

inline Bound bound(int id) {
    if (id < 0 || id >= ParamCount) return {0.f, 1.f, false};
    if (id >= Mod0) {
        const int src = (id - Mod0) % 4;
        return (src == 0 || src == 3) ? Bound{-1.f, 1.f, false} : Bound{0.f, 1.f, false};
    }
    static constexpr Bound table[] = {
        {0, 99, true}, {-24, 24, true}, {0, 1, false}, {1, 4, true}, {0, 63, true}, {0, 9, true},
        {0, 19, true}, {-24, 24, true}, {-50, 50, true}, {0, 1, false},
        {0, 1, false}, {0, 1, false}, {0, 1, false}, {0, 1, false}, {0, 3, true},
        {-2, 2, true}, {0, 1, false}, {0, 1, false}, {0, 1, false}, {0, 4, true},
        {0, 10, true}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 1, true}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 1, false}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 1, false}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 1, false}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 2, true}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 2, true}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 2, true}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 4, true}, {0, 1, false}, {0, 1, false}, {0, 1, false},
        {0, 6, true}, {0, 1, false}, {0, 6, true}, {0, 1, false},
        {0, 1, false}, {0, 1, false}, {0, 1, false},
        {415, 466, true}, {0, 1, false}, {0, 11, true}, {0, 8, true},
    };
    static_assert(sizeof(table) / sizeof(table[0]) == Mod0, "patch table must match Param");
    return table[id];
}

struct Patch {
    float v[ParamCount]{};
    float get(int id) const { return (id >= 0 && id < ParamCount) ? v[id] : 0.f; }
    void set(int id, float x) {
        if (id < 0 || id >= ParamCount) return;
        if (id == Chrom) {
            static const float steps[] = {0.f, .25f, .5f, .75f, 1.f};
            float best = 0.f, dist = 10.f;
            for (float s : steps) if (std::fabs(x - s) < dist) { dist = std::fabs(x - s); best = s; }
            v[id] = best;
            return;
        }
        const Bound b = bound(id);
        x = std::isfinite(x) ? std::max(b.min, std::min(b.max, x)) : b.min;
        if (b.integer) x = std::round(x);
        v[id] = x;
    }
};

inline void setDefault(Patch& p) {
    p = {};
    p.set(OscAWave, 0); p.set(OscAPitch, 0); p.set(OscAVol, .85f);
    p.set(OscASync, 1); p.set(OscAMorph, 0); p.set(OscAPlay, 0);
    p.set(OscBWave, 1); p.set(OscBPitch, 0); p.set(OscBTune, 7); p.set(OscBVol, .35f);
    p.set(Sens, .55f); p.set(Comp, .35f); p.set(Dry, 0.f); p.set(Wet, .8f); p.set(Route, 0);
    p.set(Oct, 0); p.set(Chrom, 1.f); p.set(Hnx, .15f); p.set(Glide, .08f); p.set(Track, 1);
    p.set(FiltType, 2); p.set(FiltFreq, .72f); p.set(FiltRes, .22f); p.set(FiltAdsr, .4f);
    p.set(Clip, 0); p.set(Drive, .12f); p.set(KeyTrk, .3f); p.set(FiltMix, 1.f);
    p.set(AmpA, .18f); p.set(AmpD, .35f); p.set(AmpS, .75f); p.set(AmpR, .4f);
    p.set(FltA, .22f); p.set(FltD, .45f); p.set(FltS, .4f); p.set(FltR, .45f);
    p.set(ModA, .3f); p.set(ModD, .4f); p.set(ModS, .2f); p.set(ModR, .5f);
    p.set(DistType, 0); p.set(DistGain, .2f); p.set(DistTone, .6f); p.set(DistMix, 0.f);
    p.set(FxType, 1); p.set(FxRate, .28f); p.set(FxDepth, .3f); p.set(FxMix, .18f);
    p.set(DelType, 0); p.set(DelTime, .42f); p.set(DelFb, .28f); p.set(DelMix, .16f);
    p.set(RevType, 0); p.set(RevTime, .4f); p.set(RevDamp, .45f); p.set(RevMix, .2f);
    p.set(Lfo1Wave, 0); p.set(Lfo1Rate, .32f); p.set(Lfo2Wave, 3); p.set(Lfo2Rate, .18f);
    p.set(EnvSens, .5f); p.set(EnvAtk, .15f); p.set(EnvRls, .4f);
    p.set(TuneA4, 440); p.set(Jitter, 0.f); p.set(ScaleKey, 0); p.set(Temper, 0);
    p.set(Mod0 + 6 * 4 + 1, .18f); // filter frequency, LFO 1
    p.set(Mod0 + 0 * 4 + 2, .03f); // osc A pitch, LFO 2, a little vibrato
}

inline int presetCount() { return 46; }

struct PresetKick { int id; float value; };
struct PresetSpec { const char* name; PresetKick kick[16]; };

inline const PresetSpec& presetSpec(int index) {
    static const PresetSpec table[] = {
        {"Saw lead", {{-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Detuned organ", {{0, 11.f}, {6, 12.f}, {9, 0.55f}, {8, 3.f}, {21, 0.84f}, {22, 0.08f}, {47, 0.4f}, {55, 0.28f}, {43, 0.f}, {51, 0.08f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Sync bite", {{0, 0.f}, {3, 3.f}, {9, 0.7f}, {6, 0.f}, {21, 0.48f}, {22, 0.55f}, {25, 0.35f}, {43, 0.25f}, {47, 0.f}, {55, 0.12f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Morph pad", {{0, 24.f}, {4, 28.f}, {2, 0.8f}, {9, 0.2f}, {21, 0.55f}, {20, 6.f}, {18, 0.35f}, {55, 0.45f}, {51, 0.22f}, {47, 0.25f}, {28, 0.45f}, {30, 0.85f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Bell loop", {{0, 55.f}, {5, 0.f}, {9, 0.f}, {21, 0.8f}, {20, 2.f}, {55, 0.4f}, {51, 0.1f}, {47, 0.15f}, {28, 0.01f}, {29, 0.55f}, {30, 0.2f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Mono bass", {{19, 2.f}, {15, -1.f}, {0, 0.f}, {6, 1.f}, {7, -12.f}, {9, 0.45f}, {21, 0.28f}, {20, 7.f}, {22, 0.4f}, {43, 0.2f}, {55, 0.05f}, {51, 0.f}, {16, 1.f}, {17, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Game bounce", {{0, 7.f}, {6, 6.f}, {9, 0.4f}, {1, 12.f}, {21, 0.62f}, {40, 2.f}, {43, 0.35f}, {44, 0.f}, {47, 0.2f}, {55, 0.08f}, {28, 0.05f}, {30, 0.6f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Slow strings", {{0, 16.f}, {6, 3.f}, {9, 0.5f}, {8, -5.f}, {18, 0.55f}, {28, 0.62f}, {21, 0.4f}, {55, 0.55f}, {52, 1.f}, {51, 0.3f}, {47, 0.35f}, {17, 0.4f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Floor", {{19, 2.f}, {15, -1.f}, {0, 3.f}, {6, 3.f}, {7, -12.f}, {9, 0.55f}, {20, 7.f}, {21, 0.18f}, {22, 0.16f}, {17, 0.f}, {51, 0.f}, {55, 0.04f}, {25, 0.08f}, {18, 0.12f}, {-1, 0.f}, {-1, 0.f}}},
        {"Round bass", {{19, 2.f}, {15, -1.f}, {0, 2.f}, {9, 0.3f}, {8, -8.f}, {20, 2.f}, {21, 0.32f}, {22, 0.1f}, {18, 0.22f}, {28, 0.16f}, {43, 0.f}, {55, 0.08f}, {51, 0.05f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Growl", {{19, 2.f}, {15, -1.f}, {0, 0.f}, {6, 1.f}, {9, 0.4f}, {20, 6.f}, {21, 0.3f}, {22, 0.62f}, {25, 0.55f}, {40, 1.f}, {43, 0.42f}, {24, 1.f}, {55, 0.06f}, {51, 0.f}, {17, 0.1f}, {-1, 0.f}}},
        {"Thumb", {{19, 1.f}, {0, 15.f}, {9, 0.2f}, {20, 2.f}, {21, 0.4f}, {22, 0.14f}, {28, 0.02f}, {29, 0.22f}, {30, 0.42f}, {17, 0.08f}, {55, 0.12f}, {51, 0.06f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Fifth bass", {{19, 2.f}, {15, -1.f}, {1, -12.f}, {7, -7.f}, {9, 0.62f}, {6, 0.f}, {20, 7.f}, {21, 0.26f}, {22, 0.28f}, {17, 0.f}, {43, 0.12f}, {55, 0.05f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Glass lead", {{0, 3.f}, {6, 3.f}, {8, 4.f}, {9, 0.25f}, {20, 4.f}, {21, 0.38f}, {22, 0.22f}, {13, 0.9f}, {55, 0.16f}, {51, 0.08f}, {47, 0.1f}, {17, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Stacked fifth", {{0, 0.f}, {7, 7.f}, {9, 0.58f}, {6, 0.f}, {20, 2.f}, {21, 0.66f}, {22, 0.32f}, {17, 0.38f}, {25, 0.18f}, {55, 0.14f}, {47, 0.12f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Sync scream", {{0, 0.f}, {3, 4.f}, {6, 1.f}, {9, 0.85f}, {20, 5.f}, {21, 0.42f}, {22, 0.72f}, {25, 0.45f}, {43, 0.3f}, {47, 0.f}, {55, 0.1f}, {23, 0.65f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Slow cry", {{0, 0.f}, {18, 0.72f}, {20, 2.f}, {21, 0.5f}, {22, 0.48f}, {23, 0.75f}, {28, 0.28f}, {30, 0.8f}, {55, 0.22f}, {69, 0.08f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"High pass lead", {{0, 1.f}, {1, 12.f}, {20, 4.f}, {21, 0.58f}, {22, 0.18f}, {9, 0.3f}, {7, 7.f}, {13, 0.88f}, {55, 0.1f}, {51, 0.12f}, {17, 0.05f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Choir", {{0, 16.f}, {6, 17.f}, {9, 0.62f}, {8, -4.f}, {20, 2.f}, {21, 0.6f}, {22, 0.12f}, {47, 0.48f}, {46, 0.45f}, {52, 1.f}, {55, 0.5f}, {28, 0.5f}, {18, 0.28f}, {17, 0.25f}, {-1, 0.f}, {-1, 0.f}}},
        {"Night swell", {{0, 24.f}, {4, 40.f}, {9, 0.25f}, {20, 6.f}, {21, 0.38f}, {22, 0.24f}, {52, 1.f}, {53, 0.72f}, {55, 0.58f}, {51, 0.22f}, {28, 0.7f}, {30, 0.9f}, {18, 0.4f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Air pad", {{0, 3.f}, {9, 0.32f}, {6, 3.f}, {20, 1.f}, {21, 0.82f}, {44, 1.f}, {47, 0.52f}, {45, 0.18f}, {55, 0.42f}, {17, 0.5f}, {28, 0.55f}, {18, 0.35f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Cloud", {{0, 2.f}, {6, 2.f}, {8, 5.f}, {9, 0.4f}, {18, 0.8f}, {28, 0.78f}, {20, 2.f}, {21, 0.44f}, {22, 0.1f}, {52, 0.f}, {55, 0.62f}, {53, 0.7f}, {51, 0.24f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Shimmer", {{0, 11.f}, {7, 12.f}, {9, 0.42f}, {6, 3.f}, {20, 5.f}, {21, 0.7f}, {22, 0.35f}, {52, 3.f}, {55, 0.48f}, {47, 0.32f}, {51, 0.18f}, {17, 0.3f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Chapel", {{0, 12.f}, {6, 13.f}, {9, 0.7f}, {8, 0.f}, {20, 2.f}, {21, 0.78f}, {22, 0.05f}, {55, 0.38f}, {52, 0.f}, {43, 0.f}, {47, 0.22f}, {17, 0.2f}, {25, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Soft keys", {{0, 14.f}, {9, 0.16f}, {6, 3.f}, {20, 2.f}, {21, 0.7f}, {22, 0.08f}, {28, 0.02f}, {29, 0.42f}, {30, 0.32f}, {55, 0.28f}, {51, 0.08f}, {47, 0.08f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Glass bell", {{0, 3.f}, {7, 12.f}, {9, 0.28f}, {8, 2.f}, {6, 3.f}, {20, 5.f}, {21, 0.76f}, {22, 0.4f}, {28, 0.01f}, {29, 0.48f}, {30, 0.12f}, {55, 0.38f}, {51, 0.12f}, {17, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Low vowel", {{0, 0.f}, {9, 0.2f}, {20, 8.f}, {21, 0.4f}, {22, 0.38f}, {57, 0.18f}, {92, 0.45f}, {55, 0.22f}, {25, 0.15f}, {17, 0.12f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Mid vowel", {{0, 16.f}, {6, 17.f}, {9, 0.35f}, {20, 9.f}, {21, 0.55f}, {22, 0.42f}, {92, 0.3f}, {57, 0.24f}, {55, 0.26f}, {47, 0.18f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"High vowel", {{0, 17.f}, {9, 0.4f}, {7, 7.f}, {20, 10.f}, {21, 0.64f}, {22, 0.36f}, {47, 0.22f}, {55, 0.2f}, {28, 0.12f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Chip pulse", {{0, 4.f}, {6, 5.f}, {9, 0.48f}, {1, 12.f}, {20, 2.f}, {21, 0.72f}, {22, 0.2f}, {40, 2.f}, {43, 0.28f}, {55, 0.05f}, {51, 0.1f}, {28, 0.04f}, {30, 0.55f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Arcade", {{0, 8.f}, {1, 12.f}, {6, 9.f}, {9, 0.5f}, {20, 5.f}, {21, 0.6f}, {22, 0.3f}, {28, 0.01f}, {30, 0.5f}, {48, 0.f}, {51, 0.22f}, {49, 0.3f}, {55, 0.06f}, {47, 0.05f}, {-1, 0.f}, {-1, 0.f}}},
        {"Crushed lead", {{0, 7.f}, {9, 0.35f}, {40, 2.f}, {43, 0.55f}, {42, 0.4f}, {20, 2.f}, {21, 0.5f}, {22, 0.32f}, {44, 0.f}, {47, 0.16f}, {55, 0.08f}, {25, 0.3f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Reverse echo", {{0, 0.f}, {9, 0.25f}, {48, 2.f}, {49, 0.58f}, {50, 0.42f}, {51, 0.48f}, {55, 0.28f}, {52, 2.f}, {20, 2.f}, {21, 0.6f}, {22, 0.2f}, {18, 0.15f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Big hall", {{0, 2.f}, {6, 3.f}, {9, 0.4f}, {8, -3.f}, {52, 1.f}, {53, 0.85f}, {54, 0.28f}, {55, 0.62f}, {51, 0.16f}, {28, 0.42f}, {18, 0.28f}, {21, 0.48f}, {47, 0.2f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Tiny room", {{0, 1.f}, {9, 0.3f}, {52, 4.f}, {53, 0.28f}, {55, 0.36f}, {20, 2.f}, {21, 0.66f}, {22, 0.18f}, {47, 0.1f}, {51, 0.f}, {28, 0.08f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Analog slap", {{0, 0.f}, {9, 0.22f}, {48, 1.f}, {49, 0.26f}, {50, 0.38f}, {51, 0.42f}, {20, 2.f}, {21, 0.58f}, {22, 0.24f}, {55, 0.08f}, {25, 0.16f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Wide chorus", {{0, 11.f}, {6, 12.f}, {8, 8.f}, {9, 0.45f}, {44, 1.f}, {45, 0.2f}, {46, 0.65f}, {47, 0.58f}, {55, 0.24f}, {21, 0.7f}, {22, 0.1f}, {17, 0.22f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Just intonation", {{66, 1.f}, {65, 0.f}, {0, 3.f}, {7, 4.f}, {9, 0.48f}, {6, 3.f}, {20, 2.f}, {21, 0.7f}, {22, 0.12f}, {16, 1.f}, {55, 0.22f}, {17, 0.1f}, {69, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Pythagorean", {{66, 3.f}, {65, 0.f}, {0, 12.f}, {7, 7.f}, {9, 0.52f}, {6, 13.f}, {20, 2.f}, {21, 0.74f}, {22, 0.08f}, {55, 0.3f}, {47, 0.2f}, {16, 1.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Meantone", {{66, 7.f}, {65, 9.f}, {19, 2.f}, {15, -1.f}, {0, 0.f}, {9, 0.4f}, {7, -12.f}, {20, 7.f}, {21, 0.3f}, {22, 0.3f}, {64, 0.25f}, {55, 0.1f}, {51, 0.05f}, {17, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Moth stutter", {{0, 4.f}, {9, 0.45f}, {20, 5.f}, {21, 0.55f}, {22, 0.45f}, {56, 4.f}, {57, 0.72f}, {71, 0.9f}, {30, 0.7f}, {40, 2.f}, {43, 0.22f}, {55, 0.12f}, {69, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Held sparks", {{0, 3.f}, {6, 6.f}, {9, 0.35f}, {20, 5.f}, {21, 0.62f}, {22, 0.5f}, {58, 5.f}, {59, 0.62f}, {69, 0.28f}, {51, 0.2f}, {49, 0.35f}, {55, 0.15f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Sync shatter", {{0, 0.f}, {3, 4.f}, {9, 0.8f}, {6, 0.f}, {20, 5.f}, {21, 0.4f}, {22, 0.7f}, {56, 1.f}, {57, 0.48f}, {75, 0.8f}, {25, 0.35f}, {43, 0.15f}, {55, 0.1f}, {-1, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Reverse hymn", {{0, 12.f}, {6, 13.f}, {9, 0.55f}, {8, -2.f}, {21, 0.7f}, {22, 0.08f}, {48, 2.f}, {49, 0.5f}, {50, 0.35f}, {51, 0.4f}, {55, 0.45f}, {40, 2.f}, {43, 0.18f}, {18, 0.2f}, {28, 0.35f}, {-1, 0.f}}},
        {"Choir crack", {{19, 3.f}, {0, 16.f}, {6, 17.f}, {9, 0.5f}, {20, 9.f}, {21, 0.5f}, {22, 0.4f}, {56, 6.f}, {57, 0.5f}, {92, 0.55f}, {64, 0.45f}, {52, 1.f}, {55, 0.4f}, {17, 0.f}, {-1, 0.f}, {-1, 0.f}}},
        {"Fifth faults", {{19, 3.f}, {0, 0.f}, {7, 7.f}, {9, 0.5f}, {20, 6.f}, {21, 0.48f}, {22, 0.55f}, {56, 5.f}, {57, 0.66f}, {92, 0.6f}, {40, 2.f}, {43, 0.32f}, {48, 1.f}, {51, 0.28f}, {55, 0.12f}, {-1, 0.f}}},
    };
    if (index < 0 || index >= presetCount()) index = 0;
    return table[index];
}

inline const char* presetName(int index) { return presetSpec(index).name; }

inline void loadPreset(Patch& p, int index) {
    setDefault(p);
    const PresetSpec& spec = presetSpec(index);
    for (const PresetKick& kick : spec.kick) if (kick.id >= 0) p.set(kick.id, kick.value);
}

inline int modIndex(int dest, int src) { return Mod0 + dest * 4 + src; }

} // namespace glassjaw
