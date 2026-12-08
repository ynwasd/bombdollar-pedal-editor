// SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
// SPDX-License-Identifier: GPL-3.0-only
// Host test for the spoken effect names (voice.h + Picker + make-voice-pack.py output).
// Build: c++ -std=gnu++17 -O1 -g -fsanitize=address,undefined -I../../include test-voice.cpp -o build/test-voice
// Run from this folder (reads voice-pack.bin and, if present, build/bombdollar_hothouse_29_voice.bin).
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
#include "picker.h"
#include "voice.h"
#include "../shared/live-midi.h"

using namespace hhbundle;

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { std::printf("FAIL %s\n", msg); ++failures; } else std::printf("PASS %s\n", msg); } while (0)

static std::vector<uint8_t> readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

// Plays the voice into silence; returns the peak and the number of samples it ran.
static float renderPeak(voice::Voice& v, int& samples, float rate = 48000.f) {
    float l[48], r[48], peak = 0.f;
    samples = 0;
    while (v.speaking() && samples < int(rate) * 4) {
        for (float& x : l) x = 0.f;
        for (float& x : r) x = 0.f;
        v.mix(l, r, 48, rate);
        for (int i = 0; i < 48; ++i) {
            if (l[i] != r[i] || !std::isfinite(l[i])) return 99.f;
            peak = std::max(peak, std::fabs(l[i]));
        }
        samples += 48;
    }
    return peak;
}

int main() {
    // 1. The pack the build ships parses, holds one clip per effect, and every clip plays.
    std::vector<uint8_t> raw = readFile("voice-pack.bin");
    std::vector<uint16_t> aligned((raw.size() + 1) / 2);
    std::memcpy(aligned.data(), raw.data(), raw.size());
    const auto* pack = reinterpret_cast<const uint8_t*>(aligned.data());
    voice::Pack p;
    CHECK(raw.size() > 1000 && voice::packBytes(pack) == raw.size(), "voice-pack.bin header gives its exact size");
    CHECK(voice::parse(pack, raw.size(), kSlotCount, p) && p.count == kSlotCount, "voice pack has a clip for every slot (29 names + reserved)");

    voice::Voice v;
    v.attach(&p);
    bool allPlay = true;
    float loudest = 0.f;
    for (int i = 0; i < kSlotCount; ++i) {
        if (!slotAvailable(i)) continue; // reserved slot holds silence
        v.say(i);
        int n = 0;
        const float peak = renderPeak(v, n);
        const float seconds = n / 48000.f;
        if (peak > 1.f || seconds < 0.25f || seconds > 2.f) {
            std::printf("  clip %d (%s): peak %.3f, %.2f s\n", i, kSlots[i].name, peak, seconds);
            allPlay = false;
        }
        loudest = std::max(loudest, peak);
    }
    CHECK(allPlay, "every name plays for 0.25-2 s, same on both channels");
    const float db = 20.f * std::log10(loudest);
    std::printf("     loudest spoken peak %.1f dBFS\n", db);
    CHECK(db < -17.0f && db > -19.5f, "spoken peak is about -18 dBFS");

    // 2. Stepping again mid-name restarts the new name from the start.
    v.say(0);
    float l[48]{}, r[48]{};
    for (int b = 0; b < 100; ++b) v.mix(l, r, 48, 48000.f);
    v.say(1);
    int restartLen = 0;
    renderPeak(v, restartLen);
    v.say(1);
    int fullLen = 0;
    renderPeak(v, fullLen);
    CHECK(restartLen == fullLen && fullLen > 0, "a new step mid-name plays the whole new name");

    // 3. Damaged or missing packs are refused, so the pedal stays silent instead of making noise.
    std::vector<uint16_t> bad = aligned;
    reinterpret_cast<uint8_t*>(bad.data())[raw.size() / 2] ^= 0x40;
    voice::Pack q;
    CHECK(!voice::parse(reinterpret_cast<const uint8_t*>(bad.data()), raw.size(), kSlotCount, q), "one flipped byte is caught");
    std::vector<uint8_t> blank(4096, 0xFF);
    CHECK(voice::packBytes(blank.data()) == 0, "blank flash is not mistaken for a pack");
    CHECK(!voice::parse(pack, raw.size(), kSlotCount - 1, q), "a pack for a different effect count is refused");
    voice::Voice silent;
    silent.say(3);
    CHECK(!silent.speaking(), "with no pack, stepping makes no sound");

    // 4. Picker: entering is silent; every left/right step asks for its name.
    Picker pk;
    pk.init(5);
    fb::ControlInput in{};
    in.down[0] = in.down[1] = true;
    bool spokeOnEnter = false, entered = false;
    for (int i = 0; i < 2100; ++i) {
        auto ev = pk.update(in, 0.001f);
        entered |= ev.enteredPicker;
        spokeOnEnter |= ev.speakCandidate;
    }
    in.down[0] = in.down[1] = false;
    for (int i = 0; i < 20; ++i) spokeOnEnter |= pk.update(in, 0.001f).speakCandidate;
    CHECK(entered && !spokeOnEnter, "entering the Effect Picker is silent");
    int spoken = 0, lastIndex = -1;
    for (int t = 0; t < 3; ++t) {
        in.down[1] = true;  pk.update(in, 0.05f);
        in.down[1] = false; auto ev = pk.update(in, 0.05f);
        if (ev.speakCandidate) { ++spoken; lastIndex = ev.slotIndex; }
    }
    in.down[0] = true;  pk.update(in, 0.05f);
    in.down[0] = false; auto evL = pk.update(in, 0.05f);
    if (evL.speakCandidate) { ++spoken; lastIndex = evL.slotIndex; }
    CHECK(spoken == 4 && lastIndex == 7, "each next/previous step speaks the new effect");
    in.down[0] = in.down[1] = true;
    bool spokeOnConfirm = false;
    for (int i = 0; i < 700; ++i) spokeOnConfirm |= pk.update(in, 0.001f).speakCandidate;
    CHECK(!spokeOnConfirm, "confirming the choice is silent");

    // 4b. An open editor app keeps the pedal quiet; footswitch-only use speaks.
    fb::livemidi::HostPresence host;
    CHECK(!host.active(1000), "no app ever connected: names are spoken");
    host.note(10000);
    CHECK(host.active(10000) && host.active(14999), "app sent 'still here' within 5 s: names stay quiet");
    CHECK(!host.active(15000), "app closed or unplugged for 5 s: names are spoken again");
    host.note(0xFFFFF000u);
    CHECK(host.active(0x00000100u), "still works when the pedal's millisecond clock wraps");
    CHECK(fb::livemidi::parseIncomingMidi(0xBF, 118, 0).op == fb::livemidi::RemoteOp::None,
          "'still here' message changes nothing else on the pedal");

    // 5. The flash image keeps the program inside the 480 KB the bootloader copies,
    //    and carries the same pack at the address the firmware reads.
    std::vector<uint8_t> image = readFile("build/bombdollar_hothouse_29_voice.bin");
    if (!image.empty()) {
        const size_t at = voice::kVoicePackQspiOffset - 0x40000u;
        bool programFits = true;
        for (size_t i = 0x78000; i < at; ++i) programFits &= image[i] == 0xFF;
        CHECK(programFits, "program ends inside the bootloader's 480 KB copy");
        CHECK(image.size() == at + raw.size() && std::memcmp(image.data() + at, raw.data(), raw.size()) == 0,
              "flash image carries the voice pack where the firmware looks");
    } else {
        std::printf("SKIP flash image not built yet\n");
    }

    std::printf(failures ? "VOICE TEST FAILED (%d)\n" : "ALL VOICE CHECKS PASSED\n", failures);
    return failures ? 1 : 0;
}
