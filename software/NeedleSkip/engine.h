#pragma once
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace needleskip {

inline float clamp(float x, float lo = 0.f, float hi = 1.f) {
  return std::max(lo, std::min(hi, x));
}

inline float hermite(float xm1, float x0, float x1, float x2, float t) {
  float c = (x1 - xm1) * 0.5f;
  float v = x0 - x1;
  float w = c + v;
  float a = w + v + (x2 - x0) * 0.5f;
  float b_neg = w + a;
  return ((((a * t) - b_neg) * t + c) * t + x0);
}

struct Parameters {
  float depth   = 0.50f; // 0.0 - 1.0 (Scatter depth threshold & intensity)
  float type    = 0.10f; // 0.0 - 1.0 (Maps to Types 1 - 10)
  union {
    float bloom = 0.35f; // 0.0 - 1.0 (Clean Lo-Fi Glitch Bloom amount)
    float pitch;         // Backward-compatible alias
  };
  float filter  = 0.50f; // 0.0 - 1.0 (0.0 = dark LP, 0.5 = bypass open, 1.0 = bright HP)
  float mix     = 0.65f; // 0.0 - 1.0 (dry/wet balance)
  float tempo   = 0.33f; // 0.0 - 1.0 (60 to 240 BPM or loop length / decay)

  int mode      = 0;     // 0: 1-Bar Loop, 1: 2-Bar Loop, 2: Continuous Rolling Buffer
  int grid      = 0;     // 0: 16th notes (normal), 1: 8th notes (half), 2: 32nd notes (double)
  int auxMode   = 0;     // 0: Momentary Scatter, 1: Latching Scatter, 2: Sync Trig

  bool scatterActive = true;  // true when Scatter is engaged
  bool recActive     = false; // true when recording discrete loop
  bool isPlaying     = true;  // true when playing loop
  bool syncTrig      = false; // pulsed to restart phase to step 0
  bool clearTrigger  = false; // pulsed to clear discrete loop and return to rolling mode
};

// Chewy, meaty vintage analog synth filter (Resonant OTA State-Variable Filter with parameter smoothing & soft saturation)
// Unconditionally stable, zero aliasing, click-free analog sweeps
struct BipolarFilter {
  float s1 = 0.f, s2 = 0.f;
  float smoothedControl = 0.5f;

  void reset() {
    s1 = s2 = 0.f;
    smoothedControl = 0.5f;
  }

  static inline float sat(float x) {
    // Smooth rational saturation curve (fast, zero denormals, bounded [-1, 1])
    return x / (1.0f + 0.5f * std::fabs(x));
  }

  float process(float in, float control, float sampleRate) {
    // 1. Parameter smoothing: 20ms continuous analog glide (eliminates clicks & zipper noise when moving the knob)
    smoothedControl += 0.003f * (control - smoothedControl);

    float c = smoothedControl;
    float cutoff, k;
    bool isLowPass = (c <= 0.5f);

    if (isLowPass) {
      // LOW PASS: Sweeps 60 Hz to 18 kHz with chewy vintage synth resonance & low-end meat
      float norm = c * 2.0f; // 0.0 at 7 o'clock to 1.0 at noon
      cutoff = 60.0f * std::pow(300.0f, norm);
      // Chewy resonance: Q ~ 4.0 in the meat of the sweep, opening smoothly near noon
      k = 0.25f + 0.90f * norm;
    } else {
      // HIGH PASS: Sweeps 20 Hz to 9 kHz with biting vintage resonant sizzle
      float norm = (c - 0.5f) * 2.0f; // 0.0 at noon to 1.0 at 5 o'clock
      cutoff = 20.0f * std::pow(450.0f, norm);
      k = 0.35f + 0.85f * (1.0f - norm);
    }

    cutoff = std::min(cutoff, sampleRate * 0.44f);
    float g = std::tan(3.14159265f * cutoff / sampleRate);
    float h = 1.0f / (1.0f + k * g + g * g);

    // Warm analog saturation on the input and resonance feedback (classic OTA synth chew)
    float driveIn = in * 1.35f;
    float hp = (driveIn - (k + g) * s1 - s2) * h;
    float v1 = g * hp;
    float bp = v1 + s1;
    s1 = v1 + bp;

    float v2 = g * bp;
    float lp = v2 + s2;
    s2 = v2 + lp;

    // Soft saturation on the integrator states:
    // Models OTA differential pair saturation, limits resonance peak, adds vintage analog warmth
    s1 = std::tanh(s1 * 1.2f) * (1.0f / 1.2f);
    s2 = std::tanh(s2 * 1.2f) * (1.0f / 1.2f);

    // Prevent denormals
    if (std::fabs(s1) < 1e-15f) s1 = 0.f;
    if (std::fabs(s2) < 1e-15f) s2 = 0.f;

    // Smooth continuous crossfade through 12 o'clock (0.50):
    // Zero clicks when sweeping across noon!
    float dist = std::fabs(c - 0.5f);
    float blend = std::max(0.0f, std::min(1.0f, (dist - 0.01f) * 25.0f));
    float filtered = isLowPass ? lp : hp;
    return (1.0f - blend) * in + blend * filtered;
  }
};

struct StepTransform {
  int sourceStep   = 0;   // k in [0, 15]
  int direction    = 1;   // +1 forward, -1 reverse
  int retrigCount  = 1;   // R in {1, 2, 3, 4, 6, 8}
  float gateLength = 1.0f;// G in [0.0, 1.0]
  float pitchMult  = 1.0f;// Rate multiplier / pitch slew
};

// Smooth, Pitchy & Degraded Lo-Fi Bloom (Zero clicks, pitchy tape warble, high-frequency tape loss)
struct LoFiGlitchBloom {
  static constexpr int maxDelaySamples = 48000; // 1 second at 48kHz
  float buffer[maxDelaySamples] = {};
  int writePos = 0;
  float sampleRate = 48000.f;
  int channel = 0;

  // Smooth tape modulation states
  float smoothedDelay = 18000.f;
  float lfoSlow = 0.f;
  float lfoFast = 0.f;
  float driftPhase = 0.f;

  // Tape degradation filters (loss of highs and subs, zero distortion)
  float filterLp = 0.f;
  float filterHp = 0.f;

  // Clean tape compression
  float compEnv = 0.f;

  void init(float sr, int chan) {
    sampleRate = sr > 0.f ? sr : 48000.f;
    channel = chan;
    reset();
    lfoSlow = chan * 0.33f;
    lfoFast = chan * 0.57f;
  }

  void reset() {
    std::fill_n(buffer, maxDelaySamples, 0.f);
    writePos = 0;
    smoothedDelay = 18000.f;
    filterLp = 0.f;
    filterHp = 0.f;
    compEnv = 0.f;
  }

  float process(float in, float bloomKnob, float bpm) {
    if (bloomKnob < 0.01f) {
      return 0.f;
    }

    // 1. Tempo-locked base delay time (dotted 8th note, 3/16 of a bar)
    float safeBpm = std::max(50.f, std::min(260.f, bpm));
    float beatSec = 60.f / safeBpm;
    float baseDelaySec = beatSec * 0.75f;
    if (channel == 1) baseDelaySec *= 1.015f; // subtle stereo delay spread
    float targetBaseSamples = baseDelaySec * sampleRate;

    // 2. Smooth pitchy tape warble (wow, flutter, and pitch drift)
    // Slow tape wow (~0.65 Hz)
    lfoSlow += 0.65f / sampleRate;
    if (lfoSlow >= 1.0f) lfoSlow -= 1.0f;
    float wow = std::sin(lfoSlow * 6.2831853f) * (6.0f + bloomKnob * 24.0f);

    // Tape flutter (~4.1 Hz)
    lfoFast += 4.1f / sampleRate;
    if (lfoFast >= 1.0f) lfoFast -= 1.0f;
    float flutter = std::sin(lfoFast * 6.2831853f) * (1.5f + bloomKnob * 6.0f);

    // Uneven tape drift
    driftPhase += 0.12f / sampleRate;
    if (driftPhase >= 1.0f) driftPhase -= 1.0f;
    float drift = std::sin(driftPhase * 6.2831853f) * (4.0f + bloomKnob * 14.0f);

    float rawTarget = targetBaseSamples + wow + flutter + drift;

    // Smooth delay slewing: continuous lowpass filtering eliminates any clicks or pops
    float slewRate = 18.0f / sampleRate;
    smoothedDelay += slewRate * (rawTarget - smoothedDelay);
    float readDelay = std::max(120.f, std::min(float(maxDelaySamples - 500), smoothedDelay));

    // 3. Hermite 4-point continuous interpolation (mathematically continuous, zero clicks)
    float readPos = float(writePos) - readDelay;
    while (readPos < 0.f) readPos += float(maxDelaySamples);
    while (readPos >= float(maxDelaySamples)) readPos -= float(maxDelaySamples);

    int i0 = int(readPos);
    float frac = readPos - float(i0);
    int im1 = (i0 - 1 + maxDelaySamples) % maxDelaySamples;
    int i1 = (i0 + 1) % maxDelaySamples;
    int i2 = (i0 + 2) % maxDelaySamples;
    float delayed = hermite(buffer[im1], buffer[i0], buffer[i1], buffer[i2], frac);

    // 4. Tape Loss of Highs & Fidelity (cascaded warm rolloff on every repeat)
    float lpCutoff = 0.28f - bloomKnob * 0.08f; // ~2.5kHz to 3.5kHz warm tape rolloff
    filterLp += lpCutoff * (delayed - filterLp);

    // Sub-bass rumble filter
    float hpCutoff = 0.02f; // ~150Hz
    filterHp += hpCutoff * (filterLp - filterHp);
    float degraded = filterLp - filterHp;

    // 5. Clean Tape Compression & Swell (smooth peak detector, no sudden steps or clicks)
    float envTarget = std::fabs(degraded);
    float attackCoeff = 0.04f;    // ~12ms smooth attack
    float releaseCoeff = 0.0003f; // ~140ms musical release
    compEnv += (envTarget > compEnv ? attackCoeff : releaseCoeff) * (envTarget - compEnv);

    float compressed = degraded;
    float threshold = 0.18f;
    if (compEnv > threshold) {
      float over = compEnv - threshold;
      float gain = 1.0f / (1.0f + over * (2.0f + bloomKnob * 3.5f));
      compressed *= gain;
    }

    // 6. Clean Feedback Injection (Linear headroom, zero overdrive)
    float feedback = std::min(0.92f, bloomKnob * 0.94f);
    buffer[writePos] = in + compressed * feedback;
    writePos = (writePos + 1) % maxDelaySamples;

    return compressed * (0.25f + bloomKnob * 0.75f);
  }
};

class Engine {
public:
  static constexpr int memorySamples = 480000; // 10 seconds at 48kHz
  float* memory = nullptr;
  float sampleRate = 48000.f;
  int channel = 0;

  int loopLength = 48000 * 2; // Default 2 seconds (~120 BPM 1 bar)
  int recordPos = 0;
  int recordedLength = 0;
  bool isRecording = false;
  bool hasRecorded = false;
  bool isDiscrete = false;

  double masterPhase = 0.0; // [0.0, 16.0)
  BipolarFilter filter;
  LoFiGlitchBloom bloom;

  void init(float* mem, float sr, int chan = 0) {
    memory = mem;
    sampleRate = sr > 0.f ? sr : 48000.f;
    channel = chan;
    bloom.init(sampleRate, chan);
    reset();
  }

  void reset() {
    if (memory) {
      std::fill_n(memory, memorySamples, 0.f);
    }
    loopLength = int(sampleRate * 2.0f); // 2.0s loop default (120 BPM)
    recordPos = 0;
    recordedLength = 0;
    isRecording = false;
    hasRecorded = false;
    isDiscrete = false;
    masterPhase = 0.0;
    filter.reset();
    bloom.reset();
  }

  // Pre-load default guitar phrase / synthesized material into buffer for instant testing
  void preloadDefault(const float* sampleData, int count) {
    if (!memory || count <= 0) return;
    int n = std::min(count, memorySamples);
    std::copy_n(sampleData, n, memory);
    loopLength = n;
    hasRecorded = true;
    isDiscrete = true;
  }

  // Calculate the 16-step Scatter transformation for the active Type and Depth
  static StepTransform evaluateScatter(int step, int typeIndex, float depth) {
    StepTransform t;
    t.sourceStep = step;
    t.direction = 1;
    t.retrigCount = 1;
    t.gateLength = 1.0f;
    t.pitchMult = 1.0f;

    if (depth <= 0.01f) {
      return t;
    }

    switch (typeIndex) {
      case 1: {
        // Type 1: Subtle Off-Beat Swap & Reverse
        // Downbeats 0, 4, 8, 12 preserved
        if (depth > 0.20f && (step == 2 || step == 3)) {
          t.sourceStep = (step == 2) ? 3 : 2;
        } else if (depth > 0.50f && (step == 10 || step == 11)) {
          t.sourceStep = (step == 10) ? 11 : 10;
        } else if (depth > 0.70f && (step == 14 || step == 15)) {
          t.sourceStep = (step == 14) ? 15 : 14;
        }
        if (step == 7 || step == 15 || (depth > 0.65f && (step == 3 || step == 11))) {
          t.direction = -1;
          if (depth > 0.70f) t.gateLength = 0.75f;
        }
        break;
      }

      case 2: {
        // Type 2: Quarter-Note Tail Flip (steps 3, 7, 11, 15 repeat & reverse)
        if (step == 3 || step == 7 || step == 11 || step == 15) {
          t.sourceStep = step - 1; // Repeat previous slice
          t.direction = -1;
          t.gateLength = 0.85f;
          if (depth > 0.60f && (step == 7 || step == 15)) {
            t.retrigCount = 2;
          }
        }
        break;
      }

      case 3: {
        // Type 3: Half-Bar Mirror & Upbeat Gate
        if (step >= 4 && step <= 7) {
          t.sourceStep = 7 - (step - 4);
          t.direction = -1;
        } else if (step >= 12 && step <= 15) {
          t.sourceStep = 15 - (step - 12);
          t.direction = -1;
        }
        if (step == 2 || step == 6 || step == 10 || step == 14) {
          t.gateLength = 0.40f - depth * 0.25f; // 0.40 down to 0.15
        }
        break;
      }

      case 4: {
        // Type 4: Off-Beat 32nd-Note Stutter
        if (depth > 0.75f && (step == 14 || step == 15)) {
          t.sourceStep = 12;
        }
        if (step == 2 || step == 6 || step == 10 || step == 14 ||
            (depth > 0.50f && (step == 3 || step == 7 || step == 11 || step == 15))) {
          t.retrigCount = 2;
          t.gateLength = 0.70f;
        }
        if (depth > 0.80f && step == 15) {
          t.direction = -1;
        }
        break;
      }

      case 5: {
        // Type 5: Accelerating End-of-Bar Ratchet (Snare / Fill Roll)
        if (depth > 0.35f && (step == 6 || step == 7)) {
          t.sourceStep = (step == 6) ? 7 : 6;
        }
        if (step >= 12) {
          t.sourceStep = (step == 15 && depth > 0.6f) ? 14 : 12;
          if (step == 12) t.retrigCount = 2;
          else if (step == 13) t.retrigCount = 3;
          else if (step == 14) t.retrigCount = 4;
          else if (step == 15) {
            t.retrigCount = (depth > 0.80f) ? 8 : 6;
            if (depth > 0.70f) t.pitchMult = 1.189f; // +3 semitones pitch step
          }
          if (depth > 0.75f && (step % 2 == 1)) {
            t.direction = -1;
          }
        }
        break;
      }

      case 6: {
        // Type 6: 3-Step Polyrhythmic Shuffle (dotted-8th cells)
        static const int map6[16] = {0,1,2, 0,1,2, 3,4,5, 3,4,5, 6,7,8, 15};
        t.sourceStep = map6[step];
        if (step == 2 || step == 5 || step == 8 || step == 11 || step == 14) {
          t.direction = -1;
          t.gateLength = 0.75f;
        }
        if (depth > 0.50f && (step == 5 || step == 11)) {
          t.retrigCount = 2;
        }
        break;
      }

      case 7: {
        // Type 7: Chopped Staccato Gate (Trance Slicer)
        t.sourceStep = (step / 2) * 2; // [0,0, 2,2, 4,4, 6,6, 8,8...]
        if (step % 2 == 1) {
          t.direction = -1;
          t.gateLength = std::max(0.12f, 0.50f - depth * 0.40f); // tight staccato gate
          if (depth > 0.65f) t.retrigCount = 2;
        }
        break;
      }

      case 8: {
        // Type 8: Turntable Brake / Pitch Dive
        if (step >= 4 && step <= 7) {
          t.sourceStep = 4;
          float progress = (step - 4) / 4.0f;
          t.pitchMult = std::max(0.20f, 1.0f - progress * depth * 0.80f);
        } else if (step >= 12 && step <= 15) {
          t.sourceStep = 12;
          float progress = (step - 12) / 4.0f;
          t.pitchMult = std::max(0.20f, 1.0f - progress * depth * 0.80f);
        }
        if (step == 2 || step == 3 || step == 10 || step == 11) {
          t.direction = -1;
        }
        break;
      }

      case 9: {
        // Type 9: High-Speed Granular Ratchet
        static const int map9[16] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
        t.sourceStep = map9[step];
        t.direction = (step % 2 == 1) ? -1 : 1;
        t.retrigCount = (depth > 0.60f) ? 6 : (depth > 0.35f ? 4 : 2);
        t.gateLength = 0.45f;
        if (depth > 0.60f && (step % 3 == 0)) {
          t.pitchMult = 2.0f; // Octave jump (+12 semitones)
        }
        break;
      }

      case 10: {
        // Type 10: Full-Buffer Scramble & Glitch
        static const int map10[16] = {14, 3, 9, 0, 11, 6, 15, 2, 13, 4, 8, 1, 12, 7, 10, 5};
        t.sourceStep = map10[step];
        if (step == 1 || step == 3 || step == 6 || step == 8 || step == 11 || step == 14) {
          t.direction = -1;
        }
        static const int retrigs[16] = {1, 4, 2, 8, 1, 3, 6, 2, 1, 4, 3, 8, 2, 1, 4, 6};
        t.retrigCount = (depth > 0.30f) ? retrigs[step] : 1;
        t.gateLength = 0.35f + 0.50f * ((step * 7) % 10) / 10.0f;
        if (t.retrigCount >= 4) {
          t.pitchMult = 2.0f; // Octave ratchet
        } else if (step == 7 || step == 15) {
          t.pitchMult = 0.35f; // Tape stop dive
        }
        break;
      }

      case 11: {
        // Type 11: Tape Reel Backspin (Accelerating reverse rewind sweeps)
        if (step >= 4 && step <= 7) {
          // Beat 2 reverse tape sweep
          t.sourceStep = 7 - (step - 4);
          t.direction = -1;
          t.pitchMult = (depth > 0.50f) ? 1.5f : 1.0f;
        } else if (step >= 12 && step <= 15) {
          // Bar end extended backspin
          t.sourceStep = 15 - (step - 12);
          t.direction = -1;
          t.pitchMult = (depth > 0.70f) ? 2.0f : 1.25f;
          t.retrigCount = (depth > 0.60f) ? 2 : 1;
        }
        if (step == 3 || step == 11) {
          t.gateLength = 0.50f;
        }
        break;
      }

      case 12: {
        // Type 12: Pendulum Bounce (Alternating forward and backward 16ths)
        t.sourceStep = (step / 2) * 2 + ((step % 2 == 0) ? 0 : 1);
        t.direction = (step % 2 == 1) ? -1 : 1;
        if (depth > 0.40f && (step % 4 == 3)) {
          t.retrigCount = 2; // Bounce ratchet on upbeats
          t.gateLength = 0.75f;
        }
        if (depth > 0.75f && (step == 7 || step == 15)) {
          t.retrigCount = 4;
          t.pitchMult = 1.26f; // Major 3rd interval on roll
        }
        break;
      }

      case 13: {
        // Type 13: 5-Step Polyrhythmic Cluster (5/16 + 5/16 + 6/16 phrase groupings)
        static const int map13[16] = {
          0, 1, 2, 3, 4,
          0, 1, 2, 3, 4,
          0, 1, 2, 3, 4, 5
        };
        t.sourceStep = map13[step];
        if (step == 4 || step == 9 || step == 15) {
          t.direction = -1;
          t.retrigCount = (depth > 0.50f) ? 2 : 1;
          t.gateLength = 0.60f;
        }
        if (depth > 0.70f && (step == 0 || step == 5 || step == 10)) {
          t.pitchMult = 1.122f; // subtle tone lift (+2 semitones)
        }
        break;
      }

      case 14: {
        // Type 14: Downbeat Anchor & Granular Sputter
        // Beats 1, 2, 3, 4 (steps 0, 4, 8, 12) are anchored pure & solid;
        // Off-beat 16ths stutter into dense granular bursts
        if (step % 4 == 0) {
          t.sourceStep = step;
          t.direction = 1;
          t.retrigCount = 1;
          t.gateLength = 1.0f;
        } else {
          t.sourceStep = (step / 4) * 4 + ((step % 4) == 2 ? 1 : 2);
          t.retrigCount = (depth > 0.70f) ? 4 : (depth > 0.35f ? 2 : 1);
          t.gateLength = std::max(0.20f, 0.75f - depth * 0.55f);
          if (step % 4 == 3) {
            t.direction = -1;
          }
        }
        break;
      }

      case 15: {
        // Type 15: Half-Time Cassette Drop
        // Even quarter-note blocks play at half-speed chunk repeat, dropping the beat
        if (step >= 4 && step <= 7) {
          t.sourceStep = 4 + (step - 4) / 2;
          t.pitchMult = (depth > 0.50f) ? 0.75f : 0.85f;
          t.gateLength = 0.90f;
        } else if (step >= 12 && step <= 15) {
          t.sourceStep = 12 + (step - 12) / 2;
          t.pitchMult = (depth > 0.50f) ? 0.50f : 0.70f;
          t.gateLength = 0.80f;
          if (step == 15) t.direction = -1;
        }
        break;
      }

      case 16:
      default: {
        // Type 16: Subdivision Cascade (Exponential Ratchet Build)
        // Beat 1: 1x, Beat 2: 2x, Beat 3: 4x, Beat 4: 8x / 16x climax
        int beat = step / 4;
        if (beat == 0) {
          t.retrigCount = 1;
        } else if (beat == 1) {
          t.retrigCount = (depth > 0.30f) ? 2 : 1;
        } else if (beat == 2) {
          t.retrigCount = (depth > 0.50f) ? 4 : 2;
          if (step % 2 == 1) t.direction = -1;
        } else {
          t.retrigCount = (depth > 0.70f) ? 8 : 4;
          t.gateLength = 0.50f;
          if (step == 15) {
            t.retrigCount = (depth > 0.85f) ? 16 : 8;
            t.pitchMult = 2.0f; // Octave jump on climax
          }
        }
        break;
      }
    }

    return t;
  }

  float process(float in, const Parameters& p) {
    if (!memory) return in;

    // Handle clear trigger
    if (p.clearTrigger) {
      isDiscrete = false;
      recordedLength = 0;
      isRecording = false;
      masterPhase = 0.0;
    }

    // Handle sync trigger (restart 16-step phase)
    if (p.syncTrig) {
      masterPhase = 0.0;
    }

    // Completely bypassed if not playing
    if (!p.isPlaying) {
      return in;
    }

    // 1. Record incoming audio
    if (p.recActive) {
      if (!isRecording) {
        isRecording = true;
        recordPos = 0;
        recordedLength = 0;
      }
      if (recordPos < memorySamples) {
        memory[recordPos++] = in;
        recordedLength = recordPos;
      }
      return in; // Live monitoring while recording
    } else {
      if (isRecording) {
        // Finish recording discrete loop
        isRecording = false;
        if (recordedLength > 1000) {
          loopLength = recordedLength;
          masterPhase = 0.0;
          hasRecorded = true;
          isDiscrete = true;
        }
      }
    }

    if (!isDiscrete || p.mode == 2) {
      // Rolling buffer: continuously capture latest 1 bar (or 2 bars if mode == 1)
      float tempoBpm = 60.f + p.tempo * 180.f;
      double barSec = (60.0 / tempoBpm) * (p.mode == 1 ? 8.0 : 4.0);
      int targetLen = std::min(int(sampleRate * barSec), memorySamples);
      if (targetLen < 1000) targetLen = 1000;
      loopLength = targetLen;
      if (recordPos >= loopLength) recordPos %= loopLength;
      memory[recordPos] = in;
      recordPos = (recordPos + 1) % loopLength;
      hasRecorded = true;
    }

    if (!hasRecorded || loopLength < 100) {
      return in; // Nothing recorded yet
    }

    // Clean bypass when Scatter is OFF in rolling buffer mode
    // (Prevents phase cancellation / comb filtering with live guitar)
    if (!p.scatterActive) {
      if (!isDiscrete || p.mode == 2) {
        return in;
      }
    }

    // 2. Compute 16-step phase position
    // For recorded discrete loops, stepRate matches loopLength so playback is ALWAYS 1.0x (natural guitar pitch)
    float tempoBpm;
    double stepRate;
    if (isDiscrete && loopLength > 100) {
      double barSeconds = (p.mode == 1) ? (double(loopLength) / (2.0 * sampleRate)) : (double(loopLength) / sampleRate);
      tempoBpm = float(240.0 / barSeconds);
      tempoBpm = std::max(60.0f, std::min(240.0f, tempoBpm));
      stepRate = 16.0 / double(loopLength);
    } else {
      tempoBpm = 60.f + p.tempo * 180.f; // 60 to 240 BPM
      double barSeconds = (60.0 / tempoBpm) * 4.0;
      if (p.mode == 1) barSeconds *= 2.0; // 2-bar mode
      stepRate = 16.0 / (barSeconds * sampleRate);
    }

    // Grid divider: 0 = 16th, 1 = 8th (half speed), 2 = 32nd (double speed)
    float gridMultiplier = (p.grid == 1) ? 0.5f : (p.grid == 2 ? 2.0f : 1.0f);

    int currentStep = int(masterPhase) % 16;
    float intraPhase = float(masterPhase - int(masterPhase)); // [0.0, 1.0)

    // 3. Evaluate Scatter transform
    int typeIdx = 1 + int(p.type * 15.99f);
    if (typeIdx < 1) typeIdx = 1;
    if (typeIdx > 16) typeIdx = 16;

    StepTransform st;
    if (p.scatterActive && p.depth > 0.01f) {
      st = evaluateScatter(currentStep, typeIdx, p.depth);
    } else {
      st.sourceStep = currentStep;
      st.direction = 1;
      st.retrigCount = 1;
      st.gateLength = 1.0f;
      st.pitchMult = 1.0f;
    }

    // 4. Sample accurate slice read pointer calculation
    float stepSize = float(loopLength) / 16.0f;
    int R = std::max(1, st.retrigCount);
    float subPhase = std::fmod(intraPhase * float(R), 1.0f);

    float dirPhase = (st.direction >= 0) ? subPhase : (1.0f - subPhase);
    float baseReadPos = (float(st.sourceStep) + dirPhase) * stepSize;

    // Direct clean Hermite interpolation read: 100% pure guitar tone, zero grain artifacts
    float readPos = baseReadPos;
    while (readPos < 0.f) readPos += float(loopLength);
    while (readPos >= float(loopLength)) readPos -= float(loopLength);

    int i0 = int(readPos);
    float frac = readPos - float(i0);
    int im1 = (i0 - 1 + loopLength) % loopLength;
    int i1 = (i0 + 1) % loopLength;
    int i2 = (i0 + 2) % loopLength;
    float wetSample = hermite(memory[im1], memory[i0], memory[i1], memory[i2], frac);

    // 5. Anti-click windowing & Gate envelope
    // 3ms raised-cosine crossfade at sub-step boundaries
    float subSamples = stepSize / float(R);
    float currentSubSample = subPhase * subSamples;
    float fadeSamples = std::min(144.f, subSamples * 0.25f);

    float env = 1.0f;
    // Fade in
    if (currentSubSample < fadeSamples) {
      env *= 0.5f * (1.0f - std::cos(3.14159265f * currentSubSample / fadeSamples));
    }
    // Fade out or gate cutoff
    float gateEndSample = subSamples * st.gateLength;
    if (currentSubSample > gateEndSample - fadeSamples) {
      if (currentSubSample >= gateEndSample) {
        env = 0.f;
      } else {
        float d = (gateEndSample - currentSubSample) / fadeSamples;
        env *= 0.5f * (1.0f - std::cos(3.14159265f * d));
      }
    }
    wetSample *= env;

    // 6. Post-Scatter Bipolar Filter (LP/HP)
    wetSample = filter.process(wetSample, p.filter, sampleRate);

    // 7. Lo-Fi Glitch Bloom (Rhythmic micro-skips, 12-bit sampler space, zero distortion)
    float bloomSample = bloom.process(wetSample, p.bloom, tempoBpm);
    wetSample += bloomSample;

    // 8. Advance master loop phase — LOCKED TO MASTER TEMPO!
    double phaseDelta = stepRate * gridMultiplier;
    masterPhase += phaseDelta;
    if (masterPhase >= 16.0) {
      masterPhase = std::fmod(masterPhase, 16.0);
    }

    // 9. Dry / Wet mix
    return in * (1.0f - p.mix) + wetSample * p.mix;
  }
};

} // namespace needleskip
