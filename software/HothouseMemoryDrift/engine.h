#pragma once
// HothouseMemoryDrift — Authentic Chase Bliss Habit "Echo Collector" DSP engine.
// Hardware-agnostic stereo C++17 DSP for Daisy Seed / Seed3 (Hothouse) and Emscripten WASM.
//
// SDRAM layout (46,848,000 bytes = 11,712,000 floats < 48 MB shared bundle SDRAM):
//   - 3-minute (180 s @ 48 kHz) stereo 16-bit continuous rolling memory reel: 8,640,000 floats (34.56 MB)
//   - 60-second stereo 16-bit primary delay line:                             2,880,000 floats (11.52 MB)
//   - 2-second stereo float modifier / varispeed / grain buffer:                192,000 floats ( 0.77 MB)

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "../shared/dsp.h"

namespace hhmemorydrift {

constexpr size_t kMaxSampleRate = 48000;
constexpr size_t kMemoryFrames  = kMaxSampleRate * 180; // 3 minutes = 8,640,000 frames
constexpr size_t kDelayFrames   = kMaxSampleRate * 60;  // 60 seconds = 2,880,000 frames
constexpr size_t kModFrames     = kMaxSampleRate * 2;   // 2 seconds = 96,000 frames

// Each stereo int16 frame packs 2x int16_t = 4 bytes = 1 float slot.
constexpr size_t kMemoryFloats = kMemoryFrames;
constexpr size_t kDelayFloats  = kDelayFrames;
constexpr size_t kModFloats    = kModFrames * 2;
constexpr size_t kTotalFloats  = kMemoryFloats + kDelayFloats + kModFloats; // 11,712,000 floats (~44.68 MiB)

constexpr float kPi    = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

struct Params {
    // Page 0 (Up · Main)
    float size       = 0.35f; // Delay time 50ms .. 60s
    float repeats    = 0.45f; // Feedback / Feed loop gain
    float mix        = 0.50f; // Wet / Dry balance (1.0 = Dry Kill)
    float modify     = 0.50f; // Bipolar modifier knob (0.5 = neutral)
    float scan       = 0.25f; // Memory scan depth / manual time travel
    float level      = 0.50f; // Output level (0.5 = unity, 1.0 = +6 dB)

    // Page 1 (Center · Memory)
    float spread      = 0.35f; // Secondary echo tap offset / memory weave
    float memoryDepth = 0.55f; // Reachable memory span (4s .. 180s)
    float scanSpeed   = 0.45f; // Auto-scan hop rate / manual glide speed
    float collectGain = 0.65f; // Collect overdub retention & memory warmth
    float tone        = 0.60f; // Tape reel damping / brightness
    float stereoWidth = 0.70f; // Stereo width of primary, spread & scan heads

    // Page 2 (Down · Mod & Presets)
    float modRate     = 0.35f; // Internal drift / LFO rate
    float modDepth    = 0.25f; // Delay / tape drift depth
    float filterRes   = 0.35f; // Resonance for Bank B2 Filter & Stability
    float grainFade   = 0.50f; // Crossfade / window size for Speed/Trim/Drop
    float spaceHalo   = 0.25f; // Internal SRAM stereo diffusion smear
    float duck        = 0.00f; // Wet ducking under dry playing

    // 6 independent per-page switches (0=Up, 1=Center, 2=Down)
    int modBank     = 0; // Page 0 Mid:   0=Bank A, 1=Off, 2=Bank B
    int modSlot     = 0; // Page 0 Right: 0=1 (Speed), 1=2 (Stab/Filt), 2=3 (Trim/Drop)
    int routeMode   = 1; // Page 1 Mid:   0=In, 1=Out, 2=Feed
    int scanMode    = 0; // Page 1 Right: 0=Auto Scan, 1=Manual Scan, 2=Collect
    int memLoopMode = 0; // Page 2 Mid:   0=Rolling 3m, 1=Hold Reel, 2=Reverse Reel
    int spreadMode  = 0; // Page 2 Right: 0=Synced Tap, 1=Free Drift, 2=Ping-Pong

    // Performance / gesture state
    bool engaged      = true;
    bool loopHold     = false;
    bool collectLatch = false;
    bool wipePulse    = false;
    bool hasTapTempo  = false;
    float tapSeconds  = 0.45f;
};

struct Engine {
    // Live telemetry for demo / companion status
    float activeDelayMs   = 350.0f;
    float activeScanSec   = 0.0f;
    float recordedSec     = 0.0f;
    bool  collectingNow   = false;
    bool  loopHoldingNow  = false;

    void init(float* arena, size_t arenaFloats, float sampleRate) {
        sr = (sampleRate >= 22050.0f && sampleRate <= 96000.0f) ? sampleRate : 48000.0f;
        invSr = 1.0f / sr;
        if (arena && arenaFloats >= kTotalFloats) {
            memBuf   = reinterpret_cast<int16_t*>(arena);
            delayBuf = reinterpret_cast<int16_t*>(arena + kMemoryFloats);
            modBuf   = arena + kMemoryFloats + kDelayFloats;
            // Zero only the small 2s float buffer and the first 1s of delay/mem;
            // recordedFrames / delayValidFrames gate unrecorded regions cleanly in O(1)!
            std::memset(modBuf, 0, kModFloats * sizeof(float));
        } else {
            memBuf = nullptr;
            delayBuf = nullptr;
            modBuf = nullptr;
        }
        resetState();
    }

    void resetState() {
        memWrite = 0;
        delayWrite = 0;
        modWrite = 0;
        recordedFrames = 0;
        delayValidFrames = 0;
        modValidFrames = 0;
        wipeFade = 1.0f;
        wipeTarget = 1.0f;

        // Smoothed params
        smSize = 0.35f;
        smRepeats = 0.45f;
        smMix = 0.50f;
        smModify = 0.50f;
        smScan = 0.25f;
        smSpread = 0.35f;
        smLevel = 0.50f;
        smEngaged = 1.0f;
        smDelaySamples = 0.35f * sr;

        // Scan / Spread head state
        scanOffsetCur = 0.0f;
        scanOffsetTarget = 0.0f;
        scanOffsetPrev = 0.0f;
        scanXfade = 1.0f;
        scanTimer = 0.0f;
        scanRevPhase = 0.0f;
        spreadOffsetCur = 0.25f * sr;
        spreadOffsetTarget = 0.25f * sr;
        spreadTimer = 0.0f;
        spreadRevPhase = 0.0f;

        // Loop Hold state
        holdActive = false;
        holdStartFrame = 0;
        holdLengthFrames = size_t(0.5f * sr);
        holdReadPos = 0.0f;

        // Modifier states
        grainPhaseA = 0.0f;
        grainPhaseB = 0.5f;
        grainPosA = 0.0f;
        grainPosB = 0.0f;
        trimPhase = 0.0f;
        dropGain = 1.0f;
        dropTarget = 1.0f;
        dropTimer = 0.0f;
        dropFreeze = false;
        dropFreezePos = 0.0f;
        dropFreezeLen = 2400.0f;

        // LFOs & RNG
        lfoPhase1 = 0.0f;
        lfoPhase2 = 0.31f;
        wowPhase = 0.0f;
        flutterPhase = 0.0f;
        rngState = 0x51A7C3D9u;

        // Filters & feedback state
        svfL1 = svfL2 = svfR1 = svfR2 = 0.0f;
        toneLpL = toneLpR = 0.0f;
        stabLpL = stabLpR = 0.0f;
        dcInL = dcOutL = dcInR = dcOutR = 0.0f;
        feedL = feedR = 0.0f;
        envDry = 0.0f;

        // SRAM Stereo Halo diffusion
        std::memset(apBufL, 0, sizeof(apBufL));
        std::memset(apBufR, 0, sizeof(apBufR));
        for (int i = 0; i < 4; ++i) apIdxL[i] = apIdxR[i] = 0;

        activeDelayMs = 350.0f;
        activeScanSec = 0.0f;
        recordedSec = 0.0f;
        collectingNow = false;
        loopHoldingNow = false;
    }

    void process(float inL, float inR, const Params& p, float& outL, float& outR) {
        inL = fb::safe(inL);
        inR = fb::safe(inR);

        if (!memBuf || !delayBuf || !modBuf) {
            outL = inL;
            outR = inR;
            return;
        }

        // Instant O(1) Wipe gesture: resets valid frame counters with a brief click-free fade
        if (p.wipePulse) {
            recordedFrames = 0;
            delayValidFrames = 0;
            modValidFrames = 0;
            feedL = feedR = 0.0f;
            svfL1 = svfL2 = svfR1 = svfR2 = 0.0f;
            toneLpL = toneLpR = stabLpL = stabLpR = 0.0f;
            dcInL = dcOutL = dcInR = dcOutR = 0.0f;
            std::memset(apBufL, 0, sizeof(apBufL));
            std::memset(apBufR, 0, sizeof(apBufR));
            wipeFade = 0.0f;
            scanOffsetCur = scanOffsetTarget = scanOffsetPrev = 0.0f;
            holdActive = false;
        }
        wipeFade += (1.0f - wipeFade) * 0.0025f;
        if (wipeFade > 0.999f) wipeFade = 1.0f;

        // Parameter smoothing with exact endpoint snapping
        const float smoothFast = 0.0018f;
        const float smoothSlow = 0.00045f;
        smSize    += (fb::clamp(p.size) - smSize) * smoothFast;
        smRepeats += (fb::clamp(p.repeats) - smRepeats) * smoothFast;
        smMix     += (fb::clamp(p.mix) - smMix) * smoothFast;
        smModify  += (fb::clamp(p.modify) - smModify) * smoothFast;
        smScan    += (fb::clamp(p.scan) - smScan) * smoothFast;
        smSpread  += (fb::clamp(p.spread) - smSpread) * smoothFast;
        smLevel   += (fb::clamp(p.level) - smLevel) * smoothFast;
        const float engTarget = p.engaged ? 1.0f : 0.0f;
        smEngaged += (engTarget - smEngaged) * 0.003f;
        if (smEngaged < 0.0005f && !p.engaged) smEngaged = 0.0f;
        if (smEngaged > 0.9995f && p.engaged)  smEngaged = 1.0f;

        float mixVal = smMix;
        if (p.mix <= 0.001f && mixVal < 0.002f) mixVal = 0.0f;
        if (p.mix >= 0.999f && mixVal > 0.998f) mixVal = 1.0f;

        // Delay time mapping: 50 ms .. 60 s (musical piecewise curve: 0..0.7 -> 50ms..2.0s, 0.7..1.0 -> 2.0s..60s)
        float targetDelaySec = 0.35f;
        if (p.hasTapTempo) {
            targetDelaySec = std::clamp(p.tapSeconds, 0.05f, 60.0f);
        } else {
            targetDelaySec = mapSizeSeconds(smSize);
        }
        const float maxDelaySec = float(kDelayFrames - 16) * invSr;
        targetDelaySec = std::min(targetDelaySec, maxDelaySec);
        const float targetDelaySamples = targetDelaySec * sr;
        smDelaySamples += (targetDelaySamples - smDelaySamples) * smoothSlow;
        activeDelayMs = (smDelaySamples * invSr) * 1000.0f;

        // Internal organic LFOs
        const float lfoHz = 0.08f + p.modRate * p.modRate * 4.2f;
        lfoPhase1 += lfoHz * invSr;
        if (lfoPhase1 >= 1.0f) lfoPhase1 -= 1.0f;
        lfoPhase2 += (lfoHz * 0.6180339f) * invSr;
        if (lfoPhase2 >= 1.0f) lfoPhase2 -= 1.0f;
        const float lfo1 = fastSin(lfoPhase1 * kTwoPi);
        const float lfo2 = fastSin(lfoPhase2 * kTwoPi);

        // Input envelope follower for wet ducking
        const float dryMag = 0.5f * (std::fabs(inL) + std::fabs(inR));
        const float envCoeff = (dryMag > envDry) ? 0.01f : 0.00025f;
        envDry += (dryMag - envDry) * envCoeff;

        // Routing flags
        const bool isInRoute   = (p.routeMode == 0);
        const bool isOutRoute  = (p.routeMode == 1);
        const bool isFeedRoute = (p.routeMode == 2);
        const bool isCollect   = (p.scanMode == 2) || p.collectLatch;
        const bool isHoldReel  = (p.memLoopMode == 1);
        const bool isRevReel   = (p.memLoopMode == 2);
        collectingNow = isCollect;

        // 1) Prepare input to the echo/memory engine (bypassed pedals still feed dry trails cleanly)
        const float dryFeedL = inL * smEngaged;
        const float dryFeedR = inR * smEngaged;

        // In-route applies Modifier BEFORE delay & memory
        float preL = dryFeedL;
        float preR = dryFeedR;
        if (isInRoute) {
            processModifier(preL, preR, p, preL, preR);
        }

        // 2) Loop Hold management (freezes primary delay slice while memory keeps recording)
        if (p.loopHold && !holdActive) {
            holdActive = true;
            holdLengthFrames = std::clamp(size_t(smDelaySamples), size_t(sr * 0.05f),
                                          std::min(delayValidFrames > 64 ? delayValidFrames : size_t(sr * 0.5f),
                                                   kDelayFrames - 16));
            holdStartFrame = (delayWrite + kDelayFrames - holdLengthFrames) % kDelayFrames;
            holdReadPos = 0.0f;
        } else if (!p.loopHold && holdActive) {
            holdActive = false;
        }
        loopHoldingNow = holdActive;

        // 3) Read Primary Delay Head (with subtle organic drift from Mod Depth)
        float primL = 0.0f, primR = 0.0f;
        const float driftSamples = p.modDepth * p.modDepth * 0.008f * sr;
        if (holdActive) {
            const float readF = float(holdStartFrame) + holdReadPos;
            readRing16(delayBuf, kDelayFrames, readF, primL, primR);
            holdReadPos += 1.0f;
            if (holdReadPos >= float(holdLengthFrames)) holdReadPos -= float(holdLengthFrames);
        } else if (delayValidFrames > 8) {
            const float maxValid = float(std::min(delayValidFrames - 4, kDelayFrames - 8));
            const float dL = std::clamp(smDelaySamples + lfo1 * driftSamples, 4.0f, maxValid);
            const float dR = std::clamp(smDelaySamples + lfo2 * driftSamples * (0.4f + 0.6f * p.stereoWidth), 4.0f, maxValid);
            const float posL = wrapPos(float(delayWrite) - dL, float(kDelayFrames));
            const float posR = wrapPos(float(delayWrite) - dR, float(kDelayFrames));
            float tL = 0.0f, tR = 0.0f, uL = 0.0f, uR = 0.0f;
            readRing16(delayBuf, kDelayFrames, posL, tL, tR);
            readRing16(delayBuf, kDelayFrames, posR, uL, uR);
            primL = tL;
            primR = uR;
        }

        // 4) Read 3-Minute Memory Scan Head
        float scanL = 0.0f, scanR = 0.0f;
        const float maxMemDepthSec = 4.0f + p.memoryDepth * p.memoryDepth * 176.0f; // 4s .. 180s
        const float availMemSec = float(recordedFrames) * invSr;
        recordedSec = availMemSec;
        const float usableMemSec = std::min(maxMemDepthSec, std::max(0.0f, availMemSec - 0.05f));

        if (smScan > 0.015f && usableMemSec > 0.10f) {
            if (p.scanMode == 1) {
                // Manual Scan: direct time-travel dial into 3-minute history
                scanOffsetTarget = smScan * usableMemSec * sr;
                const float glideCoeff = 0.00012f + p.scanSpeed * p.scanSpeed * 0.0035f;
                scanOffsetCur += (scanOffsetTarget - scanOffsetCur) * glideCoeff;
                scanXfade = 1.0f;
            } else {
                // Auto Scan (default Habit behavior, also active gently in Collect mode)
                const float hopPeriod = 0.28f + (1.0f - p.scanSpeed) * (1.0f - p.scanSpeed) * 3.8f;
                scanTimer += invSr;
                if (scanTimer >= hopPeriod) {
                    scanTimer = 0.0f;
                    scanOffsetPrev = scanOffsetCur;
                    // Jump back to a musical point in memory weighted by Scan knob
                    const float r = randFloat();
                    const float reach = smScan * usableMemSec;
                    // Occasionally snap near present, otherwise jump into past history
                    const float secBack = (r < 0.18f) ? (0.15f + r * 2.0f) : (0.2f + r * reach);
                    scanOffsetTarget = std::clamp(secBack, 0.08f, usableMemSec) * sr;
                    scanXfade = 0.0f;
                }
                scanOffsetCur = scanOffsetTarget;
                if (scanXfade < 1.0f) {
                    scanXfade = std::min(1.0f, scanXfade + invSr * 14.0f); // ~70 ms smooth crossfade
                }
            }

            float curOffset = scanOffsetCur;
            const float maxOff = usableMemSec * sr;
            if (isRevReel) {
                // Reading backward through the 3-minute reel
                scanRevPhase += 2.0f;
                if (scanRevPhase >= maxOff) scanRevPhase -= maxOff;
                curOffset = std::clamp(scanOffsetCur + scanRevPhase, 16.0f, maxOff);
            } else {
                scanRevPhase = 0.0f;
                curOffset = std::clamp(curOffset, 16.0f, maxOff);
            }

            const float posNew = wrapPos(float(memWrite) - curOffset, float(kMemoryFrames));
            float nL = 0.0f, nR = 0.0f;
            readRing16(memBuf, kMemoryFrames, posNew, nL, nR);
            if (scanXfade < 0.999f) {
                const float prevOff = std::clamp(scanOffsetPrev, 16.0f, maxOff);
                const float posOld = wrapPos(float(memWrite) - prevOff, float(kMemoryFrames));
                float oL = 0.0f, oR = 0.0f;
                readRing16(memBuf, kMemoryFrames, posOld, oL, oR);
                scanL = oL * (1.0f - scanXfade) + nL * scanXfade;
                scanR = oR * (1.0f - scanXfade) + nR * scanXfade;
            } else {
                scanL = nL;
                scanR = nR;
            }

            const float scanGain = std::min(1.0f, smScan * 1.35f);
            scanL *= scanGain;
            scanR *= scanGain;
            activeScanSec = curOffset * invSr;
        } else {
            activeScanSec = 0.0f;
        }

        // 5) Read Spread (Secondary Echo Tap)
        float sprL = 0.0f, sprR = 0.0f;
        if (smSpread > 0.015f) {
            if (p.spreadMode == 0 || p.spreadMode == 2) {
                // Synced Tap or Ping-Pong: secondary tap locked to musical ratios of Size
                static constexpr float kRatios[6] = {0.375f, 0.5f, 0.6667f, 0.75f, 1.5f, 2.0f};
                const int rIdx = std::clamp(int(smSpread * 5.999f), 0, 5);
                const float ratio = (p.spreadMode == 2) ? 0.5f : kRatios[rIdx];
                const float maxValid = float(std::min(delayValidFrames > 8 ? delayValidFrames - 4 : 8, kDelayFrames - 8));
                const float sprSamples = std::clamp(smDelaySamples * ratio, 8.0f, maxValid);
                spreadOffsetCur += (sprSamples - spreadOffsetCur) * 0.0008f;
                if (delayValidFrames > 16) {
                    const float clampedSpr = std::clamp(spreadOffsetCur, 8.0f, maxValid);
                    const float pos = wrapPos(float(delayWrite) - clampedSpr, float(kDelayFrames));
                    readRing16(delayBuf, kDelayFrames, pos, sprL, sprR);
                }
            } else if (usableMemSec > 0.15f) {
                // Free Drift: independent second head wandering through 3-minute memory
                spreadTimer += invSr;
                const float driftPeriod = 0.9f + (1.0f - p.scanSpeed) * 4.5f;
                if (spreadTimer >= driftPeriod) {
                    spreadTimer = 0.0f;
                    const float secBack = 0.15f + randFloat() * smSpread * usableMemSec;
                    spreadOffsetTarget = std::clamp(secBack, 0.10f, usableMemSec) * sr;
                }
                spreadOffsetCur += (spreadOffsetTarget - spreadOffsetCur) * 0.0002f;
                const float maxOff = usableMemSec * sr;
                float off = std::clamp(spreadOffsetCur, 16.0f, maxOff);
                if (isRevReel) {
                    spreadRevPhase += 2.0f;
                    if (spreadRevPhase >= maxOff) spreadRevPhase -= maxOff;
                    off = std::clamp(off + spreadRevPhase, 16.0f, maxOff);
                }
                const float pos = wrapPos(float(memWrite) - off, float(kMemoryFrames));
                readRing16(memBuf, kMemoryFrames, pos, sprL, sprR);
            }
            const float sprGain = std::min(0.95f, smSpread * 1.15f);
            sprL *= sprGain;
            sprR *= sprGain;
        }

        // 6) Combine Primary + Spread + Scan with stereo imaging
        const float w = fb::clamp(p.stereoWidth);
        float wetL = primL;
        float wetR = primR;
        if (p.spreadMode == 2) {
            // Ping-Pong stereo placement
            wetL = primL * (0.5f + 0.5f * w) + sprR * (0.5f - 0.35f * w) + scanL * 0.65f;
            wetR = sprL * (0.5f + 0.5f * w) + primR * (0.5f - 0.35f * w) + scanR * 0.65f;
        } else {
            // Pan Spread & Scan slightly across stereo field for lush dimension
            wetL = primL + sprL * (0.65f + 0.35f * w) + sprR * (0.35f - 0.35f * w)
                         + scanL * (0.5f - 0.35f * w) + scanR * (0.5f + 0.35f * w);
            wetR = primR + sprR * (0.65f + 0.35f * w) + sprL * (0.35f - 0.35f * w)
                         + scanR * (0.5f - 0.35f * w) + scanL * (0.5f + 0.35f * w);
        }

        // Tape reel warmth / tone lowpass
        const float toneCut = 900.0f + p.tone * p.tone * 14500.0f;
        const float toneA = std::min(0.98f, kTwoPi * toneCut * invSr / (1.0f + kTwoPi * toneCut * invSr));
        toneLpL += (wetL - toneLpL) * toneA;
        toneLpR += (wetR - toneLpR) * toneA;
        wetL = toneLpL;
        wetR = toneLpR;

        // 7) Out-route or Feed-route Modifier processing
        if (isOutRoute || isFeedRoute) {
            processModifier(wetL, wetR, p, wetL, wetR);
        }

        // Optional subtle SRAM Halo stereo diffusion
        if (p.spaceHalo > 0.01f) {
            float haloL = wetL, haloR = wetR;
            processHalo(haloL, haloR, p.spaceHalo, haloL, haloR);
            const float hMix = p.spaceHalo * 0.65f;
            wetL = wetL * (1.0f - hMix * 0.45f) + haloL * hMix;
            wetR = wetR * (1.0f - hMix * 0.45f) + haloR * hMix;
        }

        // DC blocker on wet path so Feed & Collect never drift
        const float dcL = wetL - dcInL + 0.996f * dcOutL;
        dcInL = wetL; dcOutL = dcL; wetL = dcL;
        const float dcR = wetR - dcInR + 0.996f * dcOutR;
        dcInR = wetR; dcOutR = dcR; wetR = dcR;

        wetL *= wipeFade;
        wetR *= wipeFade;

        // 8) Write Primary Delay Line (unless frozen in Loop Hold)
        const float fbGain = std::min(0.985f, smRepeats * 0.99f);
        if (!holdActive) {
            float writeDelL = preL;
            float writeDelR = preR;
            if (isFeedRoute) {
                // Closed-loop Habit FEED: modified output feeds back into delay input
                writeDelL = softClip(preL + wetL * fbGain);
                writeDelR = softClip(preR + wetR * fbGain);
            } else if (p.spreadMode == 2) {
                // Ping-Pong cross-feedback
                writeDelL = softClip(preL + primR * fbGain);
                writeDelR = softClip(preR + primL * fbGain);
            } else {
                writeDelL = softClip(preL + primL * fbGain);
                writeDelR = softClip(preR + primR * fbGain);
            }
            writeRing16(delayBuf, delayWrite, writeDelL, writeDelR);
            delayWrite = (delayWrite + 1) % kDelayFrames;
            if (delayValidFrames < kDelayFrames) ++delayValidFrames;
        }

        // 9) Write 3-Minute Continuous Rolling Memory Reel (unless Hold Reel)
        if (!isHoldReel) {
            float memInL = isFeedRoute ? softClip(preL + wetL * fbGain * 0.85f) : preL;
            float memInR = isFeedRoute ? softClip(preR + wetR * fbGain * 0.85f) : preR;

            if (isCollect && recordedFrames >= kMemoryFrames / 4) {
                // Collect mode: overdub onto the existing memory reel so past audio layers with new playing!
                float oldL = 0.0f, oldR = 0.0f;
                const size_t ovOffset = std::min(recordedFrames, size_t(maxMemDepthSec * sr));
                const float ovPos = wrapPos(float(memWrite) - float(ovOffset), float(kMemoryFrames));
                readRing16(memBuf, kMemoryFrames, ovPos, oldL, oldR);
                const float keep = 0.35f + p.collectGain * 0.58f;
                memInL = softClip(memInL + oldL * keep);
                memInR = softClip(memInR + oldR * keep);
            }

            writeRing16(memBuf, memWrite, memInL, memInR);
            memWrite = (memWrite + 1) % kMemoryFrames;
            if (recordedFrames < kMemoryFrames) ++recordedFrames;
        }

        // 10) Wet Ducking, Mix (with Dry Kill at 1.0), and Output Level
        const float duckAmount = fb::clamp(p.duck);
        const float duckGain = 1.0f / (1.0f + envDry * duckAmount * 14.0f);
        const float finalWetL = wetL * duckGain;
        const float finalWetR = wetR * duckGain;

        const float dryGain = (mixVal >= 0.999f) ? 0.0f : std::min(1.0f, (1.0f - mixVal) * 1.45f);
        const float wetGain = (mixVal <= 0.001f) ? 0.0f : std::min(1.0f, mixVal * 1.45f);

        // Level knob: 0.5 = unity (1.0), 0.0 = 0.25, 1.0 = 2.0 (+6 dB)
        const float outGain = 0.25f + smLevel * 1.5f + smLevel * smLevel * 0.25f;
        const float mixedL = (inL * dryGain + finalWetL * wetGain) * outGain;
        const float mixedR = (inR * dryGain + finalWetR * wetGain) * outGain;

        // Trails bypass: when bypassed, dry passes at unity while wet tails decay naturally
        outL = fb::safe(inL * (1.0f - smEngaged) + mixedL * smEngaged + finalWetL * wetGain * (1.0f - smEngaged));
        outR = fb::safe(inR * (1.0f - smEngaged) + mixedR * smEngaged + finalWetR * wetGain * (1.0f - smEngaged));
    }

private:
    float sr = 48000.0f;
    float invSr = 1.0f / 48000.0f;

    int16_t* memBuf   = nullptr; // kMemoryFrames * 2 int16_t
    int16_t* delayBuf = nullptr; // kDelayFrames  * 2 int16_t
    float*   modBuf   = nullptr; // kModFrames    * 2 float

    size_t memWrite = 0;
    size_t delayWrite = 0;
    size_t modWrite = 0;
    size_t recordedFrames = 0;
    size_t delayValidFrames = 0;
    size_t modValidFrames = 0;
    float  wipeFade = 1.0f;
    float  wipeTarget = 1.0f;

    // Smoothed controls
    float smSize = 0.35f, smRepeats = 0.45f, smMix = 0.50f, smModify = 0.50f;
    float smScan = 0.25f, smSpread = 0.35f, smLevel = 0.50f, smEngaged = 1.0f;
    float smDelaySamples = 16800.0f;

    // Scan & Spread heads
    float scanOffsetCur = 0.0f, scanOffsetTarget = 0.0f, scanOffsetPrev = 0.0f;
    float scanXfade = 1.0f, scanTimer = 0.0f, scanRevPhase = 0.0f;
    float spreadOffsetCur = 12000.0f, spreadOffsetTarget = 12000.0f;
    float spreadTimer = 0.0f, spreadRevPhase = 0.0f;

    // Loop Hold
    bool   holdActive = false;
    size_t holdStartFrame = 0;
    size_t holdLengthFrames = 24000;
    float  holdReadPos = 0.0f;

    // Modifiers
    float grainPhaseA = 0.0f, grainPhaseB = 0.5f;
    float grainPosA = 0.0f, grainPosB = 0.0f;
    float trimPhase = 0.0f;
    float dropGain = 1.0f, dropTarget = 1.0f, dropTimer = 0.0f;
    bool  dropFreeze = false;
    float dropFreezePos = 0.0f, dropFreezeLen = 2400.0f;

    // LFOs & RNG
    float lfoPhase1 = 0.0f, lfoPhase2 = 0.31f;
    float wowPhase = 0.0f, flutterPhase = 0.0f;
    uint32_t rngState = 0x51A7C3D9u;

    // Filters & feedback
    float svfL1 = 0.0f, svfL2 = 0.0f, svfR1 = 0.0f, svfR2 = 0.0f;
    float toneLpL = 0.0f, toneLpR = 0.0f;
    float stabLpL = 0.0f, stabLpR = 0.0f;
    float dcInL = 0.0f, dcOutL = 0.0f, dcInR = 0.0f, dcOutR = 0.0f;
    float feedL = 0.0f, feedR = 0.0f;
    float envDry = 0.0f;

    // Compact SRAM Stereo Halo allpass network (~11 KB)
    static constexpr int kApLenL[4] = {149, 233, 379, 541};
    static constexpr int kApLenR[4] = {163, 251, 401, 577};
    float apBufL[4][580]{};
    float apBufR[4][580]{};
    int   apIdxL[4]{};
    int   apIdxR[4]{};

    static inline float softClip(float x) {
        // Fast rational tanh approximation, smooth & bounded in (-1, 1)
        const float ax = std::fabs(x);
        if (ax < 1e-6f) return x;
        const float x2 = x * x;
        return x * (27.0f + x2) / (27.0f + 9.0f * x2);
    }

    static inline float fastSin(float rad) {
        // Wrap to [-pi, pi]
        while (rad > kPi)  rad -= kTwoPi;
        while (rad < -kPi) rad += kTwoPi;
        const float b = 4.0f / kPi;
        const float c = -4.0f / (kPi * kPi);
        const float y = b * rad + c * rad * std::fabs(rad);
        return 0.225f * (y * std::fabs(y) - y) + y;
    }

    static inline float mapSizeSeconds(float v) {
        v = fb::clamp(v);
        if (v <= 0.70f) {
            const float t = v / 0.70f;
            // 50 ms .. 2.0 s exponential-like curve
            return 0.05f + 1.95f * (t * t * (0.4f + 0.6f * t));
        }
        const float t = (v - 0.70f) / 0.30f;
        // 2.0 s .. 60.0 s
        return 2.0f + 58.0f * (t * t);
    }

    static inline float wrapPos(float pos, float len) {
        pos = std::fmod(pos, len);
        if (pos < 0.0f) pos += len;
        if (pos >= len) pos = 0.0f;
        return pos;
    }

    inline float randFloat() {
        rngState ^= rngState << 13;
        rngState ^= rngState >> 17;
        rngState ^= rngState << 5;
        return float(rngState & 0x00FFFFFFu) * (1.0f / 16777216.0f);
    }

    static inline void writeRing16(int16_t* buf, size_t idx, float l, float r) {
        const float cl = std::clamp(l, -1.0f, 1.0f);
        const float cr = std::clamp(r, -1.0f, 1.0f);
        buf[idx * 2]     = int16_t(cl * 32767.0f);
        buf[idx * 2 + 1] = int16_t(cr * 32767.0f);
    }

    static inline void readRing16(const int16_t* buf, size_t len, float pos, float& l, float& r) {
        const float wp = wrapPos(pos, float(len));
        const size_t i0 = size_t(wp) % len;
        const size_t i1 = (i0 + 1) % len;
        const float frac = wp - float(size_t(wp));
        constexpr float kInv = 1.0f / 32767.0f;
        const float l0 = float(buf[i0 * 2])     * kInv;
        const float r0 = float(buf[i0 * 2 + 1]) * kInv;
        const float l1 = float(buf[i1 * 2])     * kInv;
        const float r1 = float(buf[i1 * 2 + 1]) * kInv;
        l = l0 + (l1 - l0) * frac;
        r = r0 + (r1 - r0) * frac;
    }

    inline void readModBuf(float pos, float& l, float& r) const {
        if (modValidFrames < 8) {
            l = r = 0.0f;
            return;
        }
        const float wp = wrapPos(pos, float(kModFrames));
        const size_t i0 = size_t(wp) % kModFrames;
        const size_t i1 = (i0 + 1) % kModFrames;
        const float frac = wp - float(size_t(wp));
        l = modBuf[i0 * 2]     + (modBuf[i1 * 2]     - modBuf[i0 * 2])     * frac;
        r = modBuf[i0 * 2 + 1] + (modBuf[i1 * 2 + 1] - modBuf[i0 * 2 + 1]) * frac;
    }

    void processModifier(float inL, float inR, const Params& p, float& outL, float& outR) {
        // Always write incoming signal into the 2s stereo modifier scratch buffer
        modBuf[modWrite * 2]     = inL;
        modBuf[modWrite * 2 + 1] = inR;
        const size_t curWrite = modWrite;
        modWrite = (modWrite + 1) % kModFrames;
        if (modValidFrames < kModFrames) ++modValidFrames;

        // Bank 1 = OFF
        if (p.modBank == 1) {
            outL = inL;
            outR = inR;
            return;
        }

        const float m = smModify; // 0..1, 0.5 = neutral

        if (p.modBank == 0) {
            // ==================== BANK A ====================
            if (p.modSlot == 0) {
                // A1: Stepped Speed (quantized musical intervals & reverse)
                float speed = 1.0f;
                if      (m < 0.14f) speed = -2.0f;  // -Octave Reverse
                else if (m < 0.26f) speed = -1.5f;  // -Fifth Reverse
                else if (m < 0.37f) speed = -1.0f;  // Reverse 1x
                else if (m < 0.46f) speed = -0.5f;  // Half-Speed Reverse
                else if (m <= 0.54f) speed = 1.0f;  // Noon: Neutral
                else if (m < 0.68f) speed = 0.5f;   // Octave Down
                else if (m < 0.84f) speed = 1.5f;   // Fifth Up
                else                speed = 2.0f;   // Octave Up
                if (std::fabs(speed - 1.0f) < 0.01f) {
                    outL = inL;
                    outR = inR;
                } else {
                    processVarispeed(curWrite, speed, p.grainFade, outL, outR);
                }
                return;
            }
            if (p.modSlot == 1) {
                // A2: Stability (analog tape wow, flutter, warmth; CW adds noise/crackle, CCW noise-free)
                const float amt = std::fabs(m - 0.5f) * 2.0f;
                if (amt < 0.03f) {
                    outL = inL;
                    outR = inR;
                    return;
                }
                const bool addNoise = (m > 0.52f);
                wowPhase += (0.45f + amt * 1.1f) * invSr;
                if (wowPhase >= 1.0f) wowPhase -= 1.0f;
                flutterPhase += (5.2f + amt * 6.5f) * invSr;
                if (flutterPhase >= 1.0f) flutterPhase -= 1.0f;
                const float modSmp = (fastSin(wowPhase * kTwoPi) * 0.0045f +
                                      fastSin(flutterPhase * kTwoPi) * 0.0009f) * amt * sr;
                const float baseDelay = 0.008f * sr;
                float sL = 0.0f, sR = 0.0f;
                readModBuf(float(curWrite) - (baseDelay + modSmp), sL, sR);
                // Warm tape low-pass & saturation
                const float lpCut = 12000.0f - amt * 9200.0f;
                const float a = std::min(0.95f, kTwoPi * lpCut * invSr / (1.0f + kTwoPi * lpCut * invSr));
                stabLpL += (sL - stabLpL) * a;
                stabLpR += (sR - stabLpR) * a;
                sL = softClip(stabLpL * (1.0f + amt * 0.65f));
                sR = softClip(stabLpR * (1.0f + amt * 0.65f));
                if (addNoise) {
                    const float hiss = (randFloat() - 0.5f) * 0.012f * amt;
                    const float crackle = (randFloat() > (0.9996f - amt * 0.0006f)) ? ((randFloat() - 0.5f) * 0.14f * amt) : 0.0f;
                    sL += hiss + crackle;
                    sR += hiss - crackle * 0.6f;
                }
                outL = sL;
                outR = sR;
                return;
            }
            // A3: Trimmer (rhythmic micro-slice chopper synced to Size)
            const float amt = std::fabs(m - 0.5f) * 2.0f;
            if (amt < 0.04f) {
                outL = inL;
                outR = inR;
                return;
            }
            const float basePeriod = std::clamp(smDelaySamples * invSr, 0.06f, 2.0f);
            const float div = (m > 0.5f) ? (2.0f + std::floor(amt * 6.0f)) : (1.0f + std::floor(amt * 3.0f));
            const float rateHz = div / basePeriod;
            trimPhase += rateHz * invSr;
            if (trimPhase >= 1.0f) trimPhase -= 1.0f;
            const float duty = (m < 0.5f) ? (0.75f - amt * 0.58f) : (0.55f - amt * 0.30f);
            const float edge = 0.02f + p.grainFade * 0.12f;
            float gate = 0.0f;
            if (trimPhase < duty) {
                if (trimPhase < edge) gate = trimPhase / edge;
                else if (trimPhase > duty - edge) gate = std::max(0.0f, (duty - trimPhase) / edge);
                else gate = 1.0f;
            }
            outL = inL * gate;
            outR = inR * gate;
            return;
        }

        // ==================== BANK B ====================
        if (p.modSlot == 0) {
            // B1: Smooth Speed (continuous varispeed -2x .. +2x, chorus/vibrato near noon)
            if (std::fabs(m - 0.5f) < 0.02f) {
                outL = inL;
                outR = inR;
                return;
            }
            if (std::fabs(m - 0.5f) < 0.12f) {
                // Subtle detune / chorus / vibrato zone around noon
                const float depth = (std::fabs(m - 0.5f) - 0.02f) / 0.10f;
                wowPhase += (0.8f + p.modRate * 3.0f) * invSr;
                if (wowPhase >= 1.0f) wowPhase -= 1.0f;
                const float d = (0.006f + 0.004f * depth * fastSin(wowPhase * kTwoPi)) * sr;
                float cL = 0.0f, cR = 0.0f;
                readModBuf(float(curWrite) - d, cL, cR);
                outL = 0.5f * (inL + cL);
                outR = 0.5f * (inR + cR);
                return;
            }
            float speed = 1.0f;
            if (m < 0.38f) {
                // Smooth reverse: -2.0x .. -0.35x
                const float t = m / 0.38f;
                speed = -2.0f + t * 1.65f;
            } else {
                // Smooth forward: 0.5x .. 2.0x
                const float t = (m - 0.62f) / 0.38f;
                speed = 1.0f + t * 1.0f;
            }
            processVarispeed(curWrite, speed, p.grainFade, outL, outR);
            return;
        }

        if (p.modSlot == 1) {
            // B2: Filter (bipolar resonant SVF: CCW = High-Pass, Noon = flat, CW = Low-Pass)
            const float dev = m - 0.5f;
            if (std::fabs(dev) < 0.025f) {
                outL = inL;
                outR = inR;
                return;
            }
            const bool isLowPass = (dev > 0.0f);
            const float t = std::min(1.0f, (std::fabs(dev) - 0.025f) / 0.475f);
            const float freq = isLowPass
                ? (11000.0f * std::pow(0.018f, t))   // 11 kHz -> ~200 Hz
                : (90.0f * std::pow(45.0f, t));      // 90 Hz  -> ~4.0 kHz
            const float f = std::min(0.68f, 2.0f * fastSin(kPi * std::min(freq, sr * 0.22f) * invSr));
            const float q = std::clamp(1.25f - p.filterRes * 1.05f, 0.18f, 1.25f);

            // Stereo Chamberlin SVF with soft limiting for musical resonance
            const float hpL = inL - svfL2 - q * svfL1;
            svfL1 = softClip(svfL1 + f * hpL);
            svfL2 = softClip(svfL2 + f * svfL1);

            const float hpR = inR - svfR2 - q * svfR1;
            svfR1 = softClip(svfR1 + f * hpR);
            svfR2 = softClip(svfR2 + f * svfR1);

            outL = isLowPass ? svfL2 : hpL;
            outR = isLowPass ? svfR2 : hpR;
            return;
        }

        // B3: Dropper (playback errors, patterned dropouts CCW, random/granular stutter freeze CW)
        const float amt = std::fabs(m - 0.5f) * 2.0f;
        if (amt < 0.04f) {
            dropFreeze = false;
            outL = inL;
            outR = inR;
            return;
        }
        const bool randomMode = (m > 0.5f);
        const float stepDur = 0.045f + (1.0f - amt) * 0.22f;
        dropTimer += invSr;
        if (dropTimer >= stepDur) {
            dropTimer = 0.0f;
            if (randomMode && amt > 0.78f && randFloat() < (amt - 0.65f) * 2.2f) {
                // Granular stutter freeze burst near max CW
                dropFreeze = true;
                dropFreezeLen = (0.025f + p.grainFade * 0.09f) * sr;
                dropFreezePos = 0.0f;
                dropTarget = 1.0f;
            } else {
                dropFreeze = false;
                if (randomMode) {
                    dropTarget = (randFloat() < amt * 0.62f) ? 0.0f : 1.0f;
                } else {
                    // Patterned dropout rhythm CCW
                    const float pVal = std::fmod(trimPhase + 0.37f, 1.0f);
                    trimPhase = pVal;
                    dropTarget = (pVal < amt * 0.55f) ? 0.0f : 1.0f;
                }
            }
        }
        const float slewed = 0.004f + (1.0f - p.grainFade) * 0.03f;
        dropGain += (dropTarget - dropGain) * slewed;
        if (dropFreeze) {
            const float readPos = wrapPos(float(curWrite) - dropFreezeLen + dropFreezePos, float(kModFrames));
            float fL = 0.0f, fR = 0.0f;
            readModBuf(readPos, fL, fR);
            dropFreezePos += 1.0f;
            if (dropFreezePos >= dropFreezeLen) dropFreezePos -= dropFreezeLen;
            outL = fL;
            outR = fR;
        } else {
            outL = inL * dropGain;
            outR = inR * dropGain;
        }
    }

    void processVarispeed(size_t curWrite, float speed, float grainFade, float& outL, float& outR) {
        // Dual-head Hanning-windowed pitch/varispeed reader (zero clicks, supports reverse)
        const float winSamples = (0.045f + grainFade * 0.16f) * sr;
        const float phaseInc = 1.0f / winSamples;
        const float delta = speed - 1.0f;

        grainPhaseA += phaseInc;
        if (grainPhaseA >= 1.0f) {
            grainPhaseA -= 1.0f;
            grainPosA = (speed < 0.0f) ? (winSamples * 0.25f) : (winSamples * 0.85f);
        }
        grainPhaseB += phaseInc;
        if (grainPhaseB >= 1.0f) {
            grainPhaseB -= 1.0f;
            grainPosB = (speed < 0.0f) ? (winSamples * 0.25f) : (winSamples * 0.85f);
        }

        grainPosA = std::clamp(grainPosA - delta, 8.0f, float(kModFrames - 16));
        grainPosB = std::clamp(grainPosB - delta, 8.0f, float(kModFrames - 16));

        const float wA = 0.5f * (1.0f - fastSin((grainPhaseA - 0.25f) * kTwoPi));
        const float wB = 0.5f * (1.0f - fastSin((grainPhaseB - 0.25f) * kTwoPi));

        float aL = 0.0f, aR = 0.0f, bL = 0.0f, bR = 0.0f;
        readModBuf(float(curWrite) - grainPosA, aL, aR);
        readModBuf(float(curWrite) - grainPosB, bL, bR);

        outL = aL * wA + bL * wB;
        outR = aR * wA + bR * wB;
    }

    void processHalo(float inL, float inR, float amount, float& outL, float& outR) {
        const float g = 0.35f + amount * 0.30f;
        float xL = inL;
        float xR = inR;
        for (int s = 0; s < 4; ++s) {
            const int lenL = kApLenL[s];
            const int iL = apIdxL[s];
            const float dL = apBufL[s][iL];
            const float vL = xL - g * dL;
            apBufL[s][iL] = vL;
            xL = dL + g * vL;
            apIdxL[s] = (iL + 1 >= lenL) ? 0 : (iL + 1);

            const int lenR = kApLenR[s];
            const int iR = apIdxR[s];
            const float dR = apBufR[s][iR];
            const float vR = xR - g * dR;
            apBufR[s][iR] = vR;
            xR = dR + g * vR;
            apIdxR[s] = (iR + 1 >= lenR) ? 0 : (iR + 1);
        }
        outL = xL;
        outR = xR;
    }
};

} // namespace hhmemorydrift
