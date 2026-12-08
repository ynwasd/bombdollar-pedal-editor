#pragma once
#include <cstddef>
#include <cstdint>

namespace fb {

// Lightweight IMA-ADPCM mono voice player for short spoken effect announcements
// (~4 KB/s at 8 kHz, zero dynamic allocation, negligible CPU load).
struct VoiceAnnouncer {
    const uint8_t* data = nullptr;
    size_t nibbles = 0;
    size_t index = 0;
    int predictor = 0;
    int stepIndex = 0;
    float phase = 0.f;
    float ratio = 8000.f / 48000.f;
    float currentSample = 0.f;
    float nextSample = 0.f;
    bool active = false;

    void init(const uint8_t* adpcmBytes, size_t byteCount, float sourceRate = 8000.f, float sampleRate = 48000.f) {
        data = adpcmBytes;
        nibbles = byteCount * 2;
        ratio = sourceRate / (sampleRate > 1000.f ? sampleRate : 48000.f);
        active = false;
    }

    void trigger() {
        if (!data || nibbles < 2) return;
        index = 0;
        predictor = 0;
        stepIndex = 0;
        phase = 0.f;
        currentSample = decodeNext();
        nextSample = decodeNext();
        active = true;
    }

    void stop() { active = false; }

    float process(float gain = .28f) {
        if (!active) return 0.f;
        const float out = (currentSample + (nextSample - currentSample) * phase) * gain;
        phase += ratio;
        while (phase >= 1.f) {
            phase -= 1.f;
            currentSample = nextSample;
            if (index >= nibbles) {
                active = false;
                return out;
            }
            nextSample = decodeNext();
        }
        return out;
    }

  private:
    float decodeNext() {
        if (!data || index >= nibbles) return 0.f;
        static constexpr int indexTable[16] = {
            -1, -1, -1, -1, 2, 4, 6, 8,
            -1, -1, -1, -1, 2, 4, 6, 8
        };
        static constexpr int stepTable[89] = {
            7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
            34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
            157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
            724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
            3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
            15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
        };
        const uint8_t byte = data[index >> 1];
        const int nibble = (index & 1) ? ((byte >> 4) & 0x0F) : (byte & 0x0F);
        ++index;

        const int step = stepTable[stepIndex];
        int diff = step >> 3;
        if (nibble & 1) diff += step >> 2;
        if (nibble & 2) diff += step >> 1;
        if (nibble & 4) diff += step;
        if (nibble & 8) predictor -= diff;
        else predictor += diff;
        if (predictor > 32767) predictor = 32767;
        if (predictor < -32768) predictor = -32768;

        stepIndex += indexTable[nibble];
        if (stepIndex < 0) stepIndex = 0;
        if (stepIndex > 88) stepIndex = 88;
        return predictor / 32768.f;
    }
};

} // namespace fb
