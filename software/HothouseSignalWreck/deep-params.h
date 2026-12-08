#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hhsignalwreck {

static constexpr int kEnvTargets = 18;
static constexpr int kDeepParamCount = 88; // 70 engine params + 18 bipolar envelope targets

enum EnvTarget : int {
    ENV_LADDER_FREQ = 0,
    ENV_MAIN_LFO_RATE,
    ENV_MAIN_LFO_DEPTH,
    ENV_TIME_LFO_RATE,
    ENV_TIME_LFO_DEPTH,
    ENV_DELAY_TIME,
    ENV_DELAY_FEEDBACK,
    ENV_DELAY_MIX,
    ENV_DELAY_SATURATION,
    ENV_GLITCH_MIX,
    ENV_SAMPLE_RATE_HZ,
    ENV_SAMPLE_RATE_LVL,
    ENV_QUANTIZER_LVL,
    ENV_RING_PITCH,
    ENV_RING_LVL,
    ENV_DIST_DRIVE,
    ENV_DIST_LVL,
    ENV_NOISE_LVL
};

enum EngineMode : int {
    MODE_RADIO = 0,
    MODE_TAPE,
    MODE_UVERB,
    MODE_CRUSH,
    MODE_LADDER,
    MODE_VINYL,
    MODE_GLITCH,
    MODE_STORYBOOK,  // 7: Meris Ottobit X "Storybook" (VHS tape reverb + rain/leaves crackle + warm LPF)
    MODE_METEORE,    // 8: Caroline Meteore (Belton pre-gain overdrive + slapback pre-delay + HAVOC)
    MODE_RANDOMATIC, // 9: Alexander Super Neo-Matic / Slow Loris / Ezhi & Aka Tape T
    MODE_FALMA,      // 10: Pladask Elektrisk Falma (+ GFI Gramophone / Mobius Destroyer)
    MODE_BITRMAN     // 11: Alesis Bitrman (Audio-Rate FM / Resonant Comb / Dual Phaser / Decimator)
};

// Complete flat, pointer-free Source Audio Artifakt preset snapshot (~360 bytes).
// Every single one of the 88 parameters is editable live from the browser Neuro-style Deep Editor
// and compiled straight into presets.h for Daisy Seed firmware flashing.
struct DeepPreset {
    // 0: Core Engine Mode (0=Radio, 1=Tape, 2=uVerb, 3=Crush, 4=Ladder, 5=Vinyl, 6=Glitch)
    int   engineMode;

    // 1..5: Routing & Compressor
    int   compLocation;      // 0=Pre, 1=Post
    float compAmount;        // 0..1
    float compSpeed;         // 0..1
    float compMakeup;        // 0..1
    int   delayInRouting;    // 0=Post-Ladder, 1=Stereo Input

    // 6..15: 2-State Glitch Engine
    int   glitchEnabled;     // 0=Off, 1=On
    int   glitchRateMode;    // 0=3kHz/2.4s, 1=6kHz/1.2s, 2=12kHz/600ms, 3=24kHz/300ms
    int   glitchShiftMode;   // 0=Static, 1=RandStep, 2=LFO->Pat, 3=LFO->Cont, 4=Env->Pat, 5=Env->Cont
    int   glitchPattern;     // 0=Oct, 1=Oct+5th, 2=MajTriad, 3=MinTriad, 4=Maj, 5=Minb7, 6=Chrom, 7=Pent
    int   glitchHoldMode;    // 0=Manual, 1=AutoLFO, 2=AutoEnv1, 3=AutoEnv2
    float glitchThreshUp;    // 0.02..0.60
    float glitchThreshDn;    // 0.01..0.40
    float glitchPitchMin;    // -24..+12 semitones
    float glitchPitchMax;    // -12..+24 semitones
    float glitchMix;         // 0..1

    // 16..19: Old Gear EQ & Voicing (13 curves)
    int   oldGearCurve;      // 0..12
    float oldGearLowCut;     // 10..1000 Hz
    float oldGearHighCut;    // 500..20000 Hz
    float oldGearGainDb;     // -12..+12 dB

    // 20..35: 2x Oversampled Destruction Mixer
    int   destParallel;      // 0=Series, 1=Parallel
    float destCleanLvl;      // 0..1
    float destWetMix;        // 0..1
    float destOutLvl;        // 0..1.5
    int   ringMode;          // 0=RingMod, 1=ShiftUp, 2=ShiftDown
    float ringFreq;          // 20..4000 Hz
    float ringMix;           // 0..1
    int   distType;          // 0..15 (16 clipping/folding/octave/gate curves)
    int   distGermanium;     // 0=Silicon, 1=Germanium slew
    float distDrive;         // 0..1
    float distMix;           // 0..1
    int   quantMode;         // 0=HalfBits, 1=MissingHigh, 2=MissingLow, 3=SingleBit
    int   quantIntensity;    // 0..10
    float quantMix;          // 0..1
    float sampleRateHz;      // 600..48000 Hz
    float sampleRateMix;     // 0..1

    // 36..45: Signal Failure & Vinyl/Noise Generators
    int   failSource;        // 0=Random, 1=MainLFO
    float failDropouts;      // 0..1
    float failBounce;        // 0..1
    float failStaticLvl;     // 0..1
    float failCorrosionLvl;  // 0..1
    int   vinylRpm;          // 0=16, 1=33, 2=45, 3=78
    float vinylCrackle;      // 0..1
    float vinylRumble;       // 0..1
    int   noiseType;         // 0=USA60Hz, 1=UK50Hz, 2=White, 3=Pink, 4=Red
    float noiseLevel;        // 0..1

    // 46..50: Tremolo & 24dB Ladder Filter
    float tremoloDepth;      // 0..1
    float ladderFreq;        // 50..18000 Hz
    float ladderQ;           // 0..0.95
    float ladderLfoDepth;    // -1..+1
    float ladderSelfMod;     // 0..1

    // 51..60: Time-Based Engine (9 topologies + 6-shape Time LFO)
    int   timeType;          // 0=PingPong,1=Dual,2=ChorusI,3=Flanger,4=VinylWarp,5=ChorusII,6=uVerb,7=Slapback,8=ThruZero
    float timeMs;            // 0.5..600 ms
    float timeFeedback;      // 0..0.96
    float timeDiffusion;     // 0..1
    float timeSaturation;    // 0..1
    float timeCrinkle;       // 0..1
    float timeMix;           // 0..1
    int   timeLfoShape;      // 0=Sine,1=Tri,2=Random,3=Wow&Flut,4=Warp,5=S&H
    float timeLfoRate;       // 0.05..10 Hz
    float timeLfoDepth;      // 0..1

    // 61..62: 11-Shape Main LFO
    int   mainLfoShape;      // 0..10
    float mainLfoRate;       // 0.05..25 Hz

    // 63..65: Envelope Follower Globals
    float envSensitivity;    // 0..1
    float envSpeed;          // 0..1
    int   envCurve;          // 0=Compress, 1=Linear, 2=Expand

    // 66..69: Master 3-Band EQ & Master Mix / Output
    float eqBassDb;          // -12..+12 dB
    float eqMidDb;           // -12..+12 dB
    float eqTrebleDb;        // -12..+12 dB
    float masterMix;         // 0..1

    // 70..87: 18 Bipolar Envelope Follower Targets (-1.0 .. +1.0)
    float envDest[kEnvTargets];

    float getDeep(int id) const {
        if (id >= 70 && id < 88) return envDest[id - 70];
        switch (id) {
            case 0:  return float(engineMode);
            case 1:  return float(compLocation);
            case 2:  return compAmount;
            case 3:  return compSpeed;
            case 4:  return compMakeup;
            case 5:  return float(delayInRouting);
            case 6:  return float(glitchEnabled);
            case 7:  return float(glitchRateMode);
            case 8:  return float(glitchShiftMode);
            case 9:  return float(glitchPattern);
            case 10: return float(glitchHoldMode);
            case 11: return glitchThreshUp;
            case 12: return glitchThreshDn;
            case 13: return glitchPitchMin;
            case 14: return glitchPitchMax;
            case 15: return glitchMix;
            case 16: return float(oldGearCurve);
            case 17: return oldGearLowCut;
            case 18: return oldGearHighCut;
            case 19: return oldGearGainDb;
            case 20: return float(destParallel);
            case 21: return destCleanLvl;
            case 22: return destWetMix;
            case 23: return destOutLvl;
            case 24: return float(ringMode);
            case 25: return ringFreq;
            case 26: return ringMix;
            case 27: return float(distType);
            case 28: return float(distGermanium);
            case 29: return distDrive;
            case 30: return distMix;
            case 31: return float(quantMode);
            case 32: return float(quantIntensity);
            case 33: return quantMix;
            case 34: return sampleRateHz;
            case 35: return sampleRateMix;
            case 36: return float(failSource);
            case 37: return failDropouts;
            case 38: return failBounce;
            case 39: return failStaticLvl;
            case 40: return failCorrosionLvl;
            case 41: return float(vinylRpm);
            case 42: return vinylCrackle;
            case 43: return vinylRumble;
            case 44: return float(noiseType);
            case 45: return noiseLevel;
            case 46: return tremoloDepth;
            case 47: return ladderFreq;
            case 48: return ladderQ;
            case 49: return ladderLfoDepth;
            case 50: return ladderSelfMod;
            case 51: return float(timeType);
            case 52: return timeMs;
            case 53: return timeFeedback;
            case 54: return timeDiffusion;
            case 55: return timeSaturation;
            case 56: return timeCrinkle;
            case 57: return timeMix;
            case 58: return float(timeLfoShape);
            case 59: return timeLfoRate;
            case 60: return timeLfoDepth;
            case 61: return float(mainLfoShape);
            case 62: return mainLfoRate;
            case 63: return envSensitivity;
            case 64: return envSpeed;
            case 65: return float(envCurve);
            case 66: return eqBassDb;
            case 67: return eqMidDb;
            case 68: return eqTrebleDb;
            case 69: return masterMix;
            default: return 0.0f;
        }
    }

    void setDeep(int id, float v) {
        if (!std::isfinite(v)) return;
        auto clampF = [](float x, float lo, float hi) { return std::max(lo, std::min(hi, x)); };
        auto clampI = [](float x, int lo, int hi) { return std::max(lo, std::min(hi, int(std::round(x)))); };
        if (id >= 70 && id < 88) { envDest[id - 70] = clampF(v, -1.0f, 1.0f); return; }
        switch (id) {
            case 0:  engineMode       = clampI(v, 0, 11); break;
            case 1:  compLocation     = clampI(v, 0, 1); break;
            case 2:  compAmount       = clampF(v, 0.0f, 1.0f); break;
            case 3:  compSpeed        = clampF(v, 0.0f, 1.0f); break;
            case 4:  compMakeup       = clampF(v, 0.0f, 1.0f); break;
            case 5:  delayInRouting   = clampI(v, 0, 1); break;
            case 6:  glitchEnabled    = clampI(v, 0, 1); break;
            case 7:  glitchRateMode   = clampI(v, 0, 3); break;
            case 8:  glitchShiftMode  = clampI(v, 0, 5); break;
            case 9:  glitchPattern    = clampI(v, 0, 7); break;
            case 10: glitchHoldMode   = clampI(v, 0, 3); break;
            case 11: glitchThreshUp   = clampF(v, 0.02f, 0.60f); break;
            case 12: glitchThreshDn   = clampF(v, 0.01f, 0.40f); break;
            case 13: glitchPitchMin   = clampF(v, -24.0f, 12.0f); break;
            case 14: glitchPitchMax   = clampF(v, -12.0f, 24.0f); break;
            case 15: glitchMix        = clampF(v, 0.0f, 1.0f); break;
            case 16: oldGearCurve     = clampI(v, 0, 12); break;
            case 17: oldGearLowCut    = clampF(v, 10.0f, 1000.0f); break;
            case 18: oldGearHighCut   = clampF(v, 500.0f, 20000.0f); break;
            case 19: oldGearGainDb    = clampF(v, -12.0f, 12.0f); break;
            case 20: destParallel     = clampI(v, 0, 1); break;
            case 21: destCleanLvl     = clampF(v, 0.0f, 1.0f); break;
            case 22: destWetMix       = clampF(v, 0.0f, 1.0f); break;
            case 23: destOutLvl       = clampF(v, 0.0f, 1.5f); break;
            case 24: ringMode         = clampI(v, 0, 4); break;
            case 25: ringFreq         = clampF(v, 20.0f, 4000.0f); break;
            case 26: ringMix          = clampF(v, 0.0f, 1.0f); break;
            case 27: distType         = clampI(v, 0, 15); break;
            case 28: distGermanium    = clampI(v, 0, 1); break;
            case 29: distDrive        = clampF(v, 0.0f, 1.0f); break;
            case 30: distMix          = clampF(v, 0.0f, 1.0f); break;
            case 31: quantMode        = clampI(v, 0, 3); break;
            case 32: quantIntensity   = clampI(v, 0, 10); break;
            case 33: quantMix         = clampF(v, 0.0f, 1.0f); break;
            case 34: sampleRateHz     = clampF(v, 600.0f, 48000.0f); break;
            case 35: sampleRateMix    = clampF(v, 0.0f, 1.0f); break;
            case 36: failSource       = clampI(v, 0, 1); break;
            case 37: failDropouts     = clampF(v, 0.0f, 1.0f); break;
            case 38: failBounce       = clampF(v, 0.0f, 1.0f); break;
            case 39: failStaticLvl    = clampF(v, 0.0f, 1.0f); break;
            case 40: failCorrosionLvl = clampF(v, 0.0f, 1.0f); break;
            case 41: vinylRpm         = clampI(v, 0, 3); break;
            case 42: vinylCrackle     = clampF(v, 0.0f, 1.0f); break;
            case 43: vinylRumble      = clampF(v, 0.0f, 1.0f); break;
            case 44: noiseType        = clampI(v, 0, 4); break;
            case 45: noiseLevel       = clampF(v, 0.0f, 1.0f); break;
            case 46: tremoloDepth     = clampF(v, 0.0f, 1.0f); break;
            case 47: ladderFreq       = clampF(v, 50.0f, 18000.0f); break;
            case 48: ladderQ          = clampF(v, 0.0f, 0.95f); break;
            case 49: ladderLfoDepth   = clampF(v, -1.0f, 1.0f); break;
            case 50: ladderSelfMod    = clampF(v, 0.0f, 1.0f); break;
            case 51: timeType         = clampI(v, 0, 11); break;
            case 52: timeMs           = clampF(v, 0.5f, 600.0f); break;
            case 53: timeFeedback     = clampF(v, 0.0f, 0.96f); break;
            case 54: timeDiffusion    = clampF(v, 0.0f, 1.0f); break;
            case 55: timeSaturation   = clampF(v, 0.0f, 1.0f); break;
            case 56: timeCrinkle      = clampF(v, 0.0f, 1.0f); break;
            case 57: timeMix          = clampF(v, 0.0f, 1.0f); break;
            case 58: timeLfoShape     = clampI(v, 0, 5); break;
            case 59: timeLfoRate      = clampF(v, 0.05f, 10.0f); break;
            case 60: timeLfoDepth     = clampF(v, 0.0f, 1.0f); break;
            case 61: mainLfoShape     = clampI(v, 0, 10); break;
            case 62: mainLfoRate      = clampF(v, 0.05f, 25.0f); break;
            case 63: envSensitivity   = clampF(v, 0.0f, 1.0f); break;
            case 64: envSpeed         = clampF(v, 0.0f, 1.0f); break;
            case 65: envCurve         = clampI(v, 0, 2); break;
            case 66: eqBassDb         = clampF(v, -12.0f, 12.0f); break;
            case 67: eqMidDb          = clampF(v, -12.0f, 12.0f); break;
            case 68: eqTrebleDb       = clampF(v, -12.0f, 12.0f); break;
            case 69: masterMix        = clampF(v, 0.0f, 1.0f); break;
            default: break;
        }
    }
};

struct RuntimeActions {
    bool  engaged          = true;
    bool  optionHold       = false; // Page 0 Hold: per-engine momentary perform (Tape osc, uVerb freeze, Vinyl/Glitch brake, Radio storm, Crush slam, Ladder self-osc)
    bool  page2Freeze      = false; // Page 1 Hold: universal Freeze / Brake across ALL engines
    bool  optionToggle     = false; // Page 0 Tap: Radio noise toggle, Crush chorus, Ladder delay, uVerb grit, Storybook crackle, Meteore bright, Randomatic LFO park, Falma phono horn
    int   optionStep       = 0;     // Page 0 Tap cycle on Bitrman (0=preset, 1=FM, 2=Comb, 3=Decimator, 4=Ring)
    bool  needleSkip       = false; // Page 0 Tap on Vinyl: immediate stylus thump & jump
    bool  glitchRearmPulse = false; // Page 0 Tap on Glitch: clear & re-arm
    bool  hasTapTempo      = false;
    float tapSeconds       = 0.5f;
    int   clockSubdiv      = 0;     // 0=Quarter, 1=Dotted8th, 2=Eighth/Triplet
    float outputLevel      = 0.55f; // Knob 6 Master Level (0.5 = unity)
    int   bandwidth        = 1;     // Page 0 Mid toggle (0=Low, 1=Mid, 2=High)
};

} // namespace hhsignalwreck
