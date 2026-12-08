// SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Says the effect's name over the audio when the footswitches step to another
// effect in the Effect Picker, unless an editor app is open.
//
// The program memory is full, so the recordings do not live in the program.
// make-voice-pack.py builds a "voice pack" that the flash image carries right
// after the 480 KB program (QSPI offset kVoicePackQspiOffset). The bootloader
// copies only the first 480 KB into fast memory, so the pack is never run as
// code. At power-up main.cpp copies the pack into SDRAM and checks it here;
// if the pack is missing or damaged the pedal simply stays silent.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace hhbundle::voice {

// 0x90040000 (program) + 512 KB. Must match VOICE_PACK_OFFSET in make-voice-pack.py.
constexpr uint32_t kVoicePackQspiOffset = 0x000C0000u;
constexpr uint32_t kMagic = 0x50564848u; // "HHVP"
constexpr uint32_t kVersion = 1;
constexpr int kMaxClips = 32;
constexpr size_t kMaxPackBytes = 1536u * 1024u;

// Header: magic, version, rate, count, dataBytes, checksum, then count x {offset, length}.
constexpr size_t kHeaderWords = 6;

struct Clip {
    const int16_t* data = nullptr;
    int length = 0;
};

struct Pack {
    int rate = 0;
    int count = 0;
    Clip clips[kMaxClips];
};

inline uint32_t readWord(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

// Total pack size from its header, or 0 if the header is not a voice pack.
inline size_t packBytes(const uint8_t* bytes) {
    if (readWord(bytes) != kMagic || readWord(bytes + 4) != kVersion) return 0;
    const uint32_t count = readWord(bytes + 12);
    if (count == 0 || count > uint32_t(kMaxClips)) return 0;
    const size_t total = (kHeaderWords + 2 * count) * 4 + readWord(bytes + 16);
    return total <= kMaxPackBytes ? total : 0;
}

// Checks a whole pack held in memory (2-byte aligned) and fills in the clip table.
inline bool parse(const uint8_t* bytes, size_t size, int expectedCount, Pack& out) {
    out = Pack{};
    if ((reinterpret_cast<uintptr_t>(bytes) & 1u) != 0) return false;
    if (size < kHeaderWords * 4 || packBytes(bytes) == 0 || packBytes(bytes) > size) return false;
    const int count = int(readWord(bytes + 12));
    const uint32_t rate = readWord(bytes + 8);
    if (count != expectedCount || rate < 8000 || rate > 48000) return false;
    const size_t dataStart = (kHeaderWords + 2 * size_t(count)) * 4;
    const size_t dataBytes = readWord(bytes + 16);
    uint32_t sum = 0;
    for (size_t i = 0; i < dataBytes; ++i) sum = sum * 31u + bytes[dataStart + i];
    if (sum != readWord(bytes + 20)) return false;
    for (int i = 0; i < count; ++i) {
        const uint32_t offset = readWord(bytes + (kHeaderWords + 2 * size_t(i)) * 4);
        const uint32_t length = readWord(bytes + (kHeaderWords + 2 * size_t(i)) * 4 + 4);
        if ((offset & 1u) != 0 || length < 2 || offset < dataStart ||
            size_t(offset) + size_t(length) * 2 > dataStart + dataBytes) {
            out = Pack{};
            return false;
        }
        out.clips[i].data = reinterpret_cast<const int16_t*>(bytes + offset);
        out.clips[i].length = int(length);
    }
    out.rate = int(rate);
    out.count = count;
    return true;
}

class Voice {
public:
    void attach(const Pack* p) { pack = (p && p->count > 0) ? p : nullptr; clip = nullptr; }

    // Starts the name from the beginning, even if another name is still playing.
    void say(int index) {
        if (!pack || index < 0 || index >= pack->count) return;
        clip = &pack->clips[index];
        position = 0.0f;
    }

    void mix(float* outL, float* outR, size_t count, float hostRate) {
        if (!clip) return;
        const float step = float(pack->rate) / hostRate;
        const int last = clip->length - 1;
        for (size_t i = 0; i < count; ++i) {
            const int at = int(position);
            if (at >= last) { clip = nullptr; return; }
            const float frac = position - float(at);
            const float a = clip->data[at], b = clip->data[at + 1];
            const float sample = (a + (b - a) * frac) * kGain;
            outL[i] += sample;
            outR[i] += sample;
            position += step;
        }
    }

    bool speaking() const { return clip != nullptr; }

    // Clips are stored peaking at full scale; this puts the spoken peak at
    // about -18 dB below full scale.
    static constexpr float kGain = 0.125f / 32767.0f;

private:
    const Pack* pack = nullptr;
    const Clip* clip = nullptr;
    float position = 0.0f;
};

} // namespace hhbundle::voice
