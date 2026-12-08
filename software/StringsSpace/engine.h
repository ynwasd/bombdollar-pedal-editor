#pragma once
#include "../shared/bounded-ring.h"
#include "../shared/fast-math.h"
#include <cmath>
#include <algorithm>

namespace strings_space {

// Topography parameters for Scattering:
// Knobs:
//   space:  BBD clock rate (short metallic room to stretched fluttery taps)
//   dwell:  feedback decay amount
//   filter: stereo 2-pole low-pass filter on reverb output
//   mix:    analog-style dry/wet blend
//   rate:   LFO modulation speed
//   depth:  LFO modulation depth on Space clock
// Toggles:
//   mode:   0: X1 (MN3011 6-tap), 1: Matrix (4x4 Hadamard FDN), 2: Nonlinear (16-tap reverse swell)
//   wave:   0: Sine, 1: Random (Lorenz attractor), 2: Off
//   auxMode: 0: Morph, 1: Preset, 2: Hold
struct Parameters {
 float space = 0.28f;
 float dwell = 0.55f;
 float filter = 0.65f;
 float mix = 0.45f;
 float rate = 0.25f;
 float depth = 0.18f;
 int mode = 0;
 int wave = 0;
 int auxMode = 0;
 bool on = true;
 bool hold = false;
};

// Faithful reproduction of EAE Scattering / MN3011 multi-tap stereo reverb.
// Exact MN3011 tap ratios: 396, 662, 1194, 1726, 2790, 3328 stages.
// Mode 0 (X1): 6 taps with tap 6 feedback.
// Mode 1 (Matrix): 4x4 Hadamard feedback delay network using the longest tap ratios.
// Mode 2 (Nonlinear): 16-tap ascending-volume reverse bloom swell.
struct Engine {
 static constexpr int lineSize = 16384;
 static constexpr int memorySamples = 8 * lineSize;

 fb::BoundedRing lines[8]; // Delay lines: 0-3 for Left taps/matrix, 4-7 for Right taps/matrix
 float damping[8] = {};
 float sr = 48000.f;
 float hold = 0.f;
 float engage = 1.f;
 float lfoPhase = 0.f;
 unsigned count = 0;
 int side = 0; // 0 = Left, 1 = Right

 // Lorenz attractor states for random LFO
 float lx = 0.1f, ly = 0.f, lz = 0.f;
 float randomLfo = 0.f;

 // Filter states: 4-pole cascaded OTA / transistor ladder with nonlinear saturation & resonance
 float s1 = 0.f, s2 = 0.f, s3 = 0.f, s4 = 0.f;
 float dcX = 0.f, dcY = 0.f;

 // Smoothed parameters
 float vSpace = 0.28f, vDwell = 0.55f, vFilter = 0.65f, vMix = 0.45f, vRate = 0.25f, vDepth = 0.18f;
 float cachedLfoHz = 0.3f, cachedCutoff = 0.35f, cachedSamplesPerStage = 1.0f;

 void init(float* memory, float rate, int pan) {
  sr = rate;
  side = pan;
  for (int i = 0; i < 8; i++) {
   lines[i].init(memory + i * lineSize, lineSize);
   damping[i] = 0.f;
  }
  s1 = s2 = s3 = s4 = 0.f;
  dcX = dcY = 0.f;
  hold = 0.f;
  engage = 1.f;
  lfoPhase = side ? 0.25f : 0.f; // 90-degree quadrature stereo LFO offset
  lx = side ? 0.2f : 0.1f;
  ly = lz = 0.f;
 }

 static float soft(float x) {
  float a = std::fabs(x);
  return a <= 0.65f ? x : std::copysign(0.65f + 0.32f * (a - 0.65f) / (0.32f + a - 0.65f), x);
 }

 void updateLfo(float rate, float depth, int wave) {
  if (wave == 2 || depth <= 0.001f) {
   return;
  }
  // Rate: 0.08 Hz to 7.5 Hz exponential sweep (cached at control rate)
  float dt = cachedLfoHz / sr;
  lfoPhase += dt;
  if (lfoPhase >= 1.f) lfoPhase -= 1.f;

  if (wave == 1) {
   // Lorenz attractor step
   float s = 10.f, r = 28.f, b = 8.f / 3.f;
   float ldt = dt * 12.f;
   float dx = s * (ly - lx);
   float dy = lx * (r - lz) - ly;
   float dz = lx * ly - b * lz;
   lx += dx * ldt; ly += dy * ldt; lz += dz * ldt;
   if (std::isnan(lx) || std::fabs(lx) > 100.f) { lx = 0.1f; ly = 0.f; lz = 0.f; }
   randomLfo += 0.005f * ((lx * 0.045f) - randomLfo);
  }
 }

 float getModulation(float depth, int wave) {
  if (wave == 2 || depth <= 0.001f) return 0.f;
  if (wave == 1) return randomLfo * depth * 0.45f;
  // Sine with stereo phase
  float p = lfoPhase + (side ? 0.25f : 0.f);
  return fb::fastSinTurn(p) * depth * 0.035f;
 }

 float process(float x, const Parameters& p) {
  if ((count++ & 31) == 0) {
   vSpace  += 0.05f * (fb::clamp(p.space)  - vSpace);
   vDwell  += 0.05f * (fb::clamp(p.dwell)  - vDwell);
   vFilter += 0.05f * (fb::clamp(p.filter) - vFilter);
   vMix    += 0.05f * (fb::clamp(p.mix)    - vMix);
   vRate   += 0.05f * (fb::clamp(p.rate)   - vRate);
   vDepth  += 0.05f * (fb::clamp(p.depth)  - vDepth);
   cachedLfoHz = 0.08f * fb::fastPow2(6.491853f * vRate);
   cachedCutoff = 0.008f + 0.88f * (vFilter > 1e-5f ? fb::fastPow2(2.2f * fb::fastLog2(vFilter)) : 0.f);
   float modCtrl = getModulation(vDepth, p.wave);
   cachedSamplesPerStage = 0.000010f * fb::fastPow2(4.f * fb::clamp(vSpace + modCtrl)) * sr;
  }

  updateLfo(vRate, vDepth, p.wave);
  float samplesPerStage = cachedSamplesPerStage;

  float hTarget = (p.hold && p.on) ? 1.f : 0.f;
  float eTarget = p.on ? 1.f : 0.f;
  hold   += 0.001f * (hTarget - hold);
  engage += 0.001f * (eTarget - engage);

  // Preamp emulation: gentle analog tanh saturation on input
  float inputSignal = fb::fastTanh(x * 1.15f) * engage * (1.f - hold);

  float wet = 0.f;
  int m = std::max(0, std::min(2, p.mode));

  if (m == 0) {
   // ============================================================
   // MODE 0: X1 (Classic MN3011 6-tap BBD reverb)
   // Taps: 396, 662, 1194, 1726, 2790, 3328
   // Stereo: Right channel taps slightly offset for wide decorrelation
   // ============================================================
   const float mnTaps[6] = { 396.f, 662.f, 1194.f, 1726.f, 2790.f, 3328.f };
   float stereoShift = side ? 1.055f : 1.0f;
   float tapDelay6 = mnTaps[5] * samplesPerStage * stereoShift;
   tapDelay6 = std::max(2.f, std::min(tapDelay6, float(lineSize - 2)));

   // Read feedback from tap 6
   float fbSignal = lines[0].delay(fb::mix(tapDelay6, std::round(tapDelay6), hold));
   // Inner loop lowpass damping (darkens feedback tail naturally like BBD)
   damping[0] += (0.12f + 0.45f * vFilter) * (fbSignal - damping[0]);

   float loopGain = fb::mix(0.20f + 0.77f * vDwell, 1.0f, hold);
   float toPush = soft(inputSignal * 0.7f + fb::mix(damping[0], fbSignal, hold) * loopGain);
   lines[0].push(toPush);

   // Sum all 6 taps with equal amplitude (per MN3011 hardware architecture)
   float tapSum = 0.f;
   for (int i = 0; i < 6; i++) {
    float d = mnTaps[i] * samplesPerStage * stereoShift;
    d = std::max(2.f, std::min(d, float(lineSize - 2)));
    tapSum += lines[0].delay(d);
   }
   wet = tapSum * 0.38f;

  } else if (m == 1) {
   // ============================================================
   // MODE 1: MATRIX (4x4 Hadamard Feedback Delay Network)
   // Lossless, mathematically stable even at infinite Dwell
   // Delays derived from the longest MN3011 proportions
   // ============================================================
   const float baseStages[4] = { 1194.f, 1726.f, 2790.f, 3328.f };
   float stereoShift[4] = {
    side ? 1.08f : 1.00f,
    side ? 0.94f : 1.00f,
    side ? 1.05f : 1.00f,
    side ? 0.97f : 1.00f
   };

   float reads[4];
   for (int i = 0; i < 4; i++) {
    float d = baseStages[i] * samplesPerStage * stereoShift[i];
    d = std::max(2.f, std::min(d, float(lineSize - 2)));
    reads[i] = lines[i].delay(fb::mix(d, std::round(d), hold));
    // Damping per delay line
    damping[i] += (0.10f + 0.50f * vFilter) * (reads[i] - damping[i]);
   }

   // 4x4 Normalized Hadamard Matrix multiplication:
   // [ 1  1  1  1 ]
   // [ 1 -1  1 -1 ] * 0.5
   // [ 1  1 -1 -1 ]
   // [ 1 -1 -1  1 ]
   float h0 = ( reads[0] + reads[1] + reads[2] + reads[3]) * 0.5f;
   float h1 = ( reads[0] - reads[1] + reads[2] - reads[3]) * 0.5f;
   float h2 = ( reads[0] + reads[1] - reads[2] - reads[3]) * 0.5f;
   float h3 = ( reads[0] - reads[1] - reads[2] + reads[3]) * 0.5f;

   float matrixGain = fb::mix(0.35f + 0.64f * vDwell, 1.0f, hold);

   lines[0].push(soft(inputSignal * 0.5f + fb::mix(damping[0], h0, hold) * matrixGain));
   lines[1].push(soft(inputSignal * 0.5f + fb::mix(damping[1], h1, hold) * matrixGain));
   lines[2].push(soft(inputSignal * 0.5f + fb::mix(damping[2], h2, hold) * matrixGain));
   lines[3].push(soft(inputSignal * 0.5f + fb::mix(damping[3], h3, hold) * matrixGain));

   wet = (reads[0] + reads[1] - reads[2] + reads[3]) * 0.45f;

  } else {
   // ============================================================
   // MODE 2: NONLINEAR (8-tap reverse volume swell — half the SDRAM bandwidth)
   // Early reflections quiet, late reflections loud, feedback from tap 3
   // ============================================================
   static constexpr float nonlinStages[8] = {
    240.f, 580.f, 1020.f, 1580.f, 2240.f, 2950.f, 3720.f, 4600.f
   };
   static constexpr float nonlinAmp[8] = {
    0.09f, 0.14f, 0.22f, 0.33f, 0.47f, 0.63f, 0.81f, 1.00f
   };
   float stereoShift = side ? 1.04f : 1.0f;
   float fbTap = nonlinStages[2] * samplesPerStage * stereoShift;
   fbTap = std::max(2.f, std::min(fbTap, float(lineSize - 2)));

   float fbSignal = lines[0].delay(fb::mix(fbTap, float(int(fbTap + 0.5f)), hold));
   damping[0] += (0.15f + 0.55f * vFilter) * (fbSignal - damping[0]);

   float loopGain = fb::mix(0.15f + 0.82f * vDwell, 1.0f, hold);
   lines[0].push(soft(inputSignal * 0.7f + fb::mix(damping[0], fbSignal, hold) * loopGain));

   float swellSum = 0.f;
   for (int i = 0; i < 8; i++) {
    float d = nonlinStages[i] * samplesPerStage * stereoShift;
    d = std::max(2.f, std::min(d, float(lineSize - 2)));
    swellSum += lines[0].delay(d) * nonlinAmp[i];
   }
   wet = swellSum * 0.48f;
  }

  // Thick, syrupy 4-pole OTA / transistor ladder filter with soft saturation and chew
  // Cutoff sweeps from 120 Hz to >16 kHz; tuned resonance gives a vocal wah-like body sweep
  float cutoff = cachedCutoff;
  float resonance = 0.35f * (1.f - 0.45f * vFilter); // more syrupy chew in the lower/mid sweep
  
  float driveIn = soft(wet * 1.35f);
  float feedback = s4 * resonance * 3.2f;
  float u = fb::fastTanh(driveIn - feedback);

  s1 += cutoff * (fb::fastTanh(u) - s1);
  s2 += cutoff * (s1 - s2);
  s3 += cutoff * (s2 - s3);
  s4 += cutoff * (s3 - s4);

  // Blend 4-pole steep roll-off with 2-pole bite so fully open stays bright & airy
  float filteredWet = soft(s4 * 1.25f + s2 * 0.45f * vFilter);

  // DC blocking filter
  dcY = filteredWet - dcX + 0.996f * dcY;
  dcX = filteredWet;

  // Clean analog-style wet/dry mixing
  // When Hold is engaged, live dry guitar passes at full unity (dryGain = 1.0)
  float mMix = vMix;
  float dryGain = 1.f - mMix * 0.95f * engage * (1.f - hold);
  float wetGain = mMix * 1.85f;

  return soft(x * dryGain + dcY * wetGain);
 }
};

} // namespace strings_space
