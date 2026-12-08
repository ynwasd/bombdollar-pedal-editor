#include <cstring>
#include <new>
#include "slots.h"

#include "../HothouseSignalWreck/controls.h"
#include "../HothouseBackscatter/controls.h"
#include "../HothouseBloom/controls.h"
#include "../HothouseAfterimage/controls.h"
#include "../HothousePrismWake/controls.h"
#include "../HothouseSpliceRelay/controls.h"
#include "../HothouseFaultGarden/controls.h"
#include "../HothouseFractureHall/controls.h"
#include "../HothouseCutSequence/controls.h"
#include "../ColdArchiveSeed12/placement.h"
#include "../HothouseColdArchive/controls.h"
#include "../HothouseLanes/controls.h"
#include "../HothouseStillCurrent/controls.h"
#include "../HothouseArcadeRelay/controls.h"
#include "../HothouseDustCircuit/controls.h"
#include "../HothousePhantasmagoria/controls.h"
#include "../HothouseGhostReel/controls.h"
#include "../NeedleSkip/controls.h"
#include "../HothouseShard/controls.h"
#include "../HothouseShatterbox/controls.h"
#include "../HothouseStorybook/controls.h"
#include "../StringsSpace/controls.h"
#include "../HothouseSoftRecall/controls.h"
#include "../HothouseAirDebris/engine.h"
#include "../HothouseRainRelay/engine.h"
#include "../HothouseGlassJaw/controls.h"
#include "../HothouseGlassJaw/engine.h"
#include "../HothouseMemoryDrift/controls.h"
#include "../HothouseBitFallout/controls.h"

namespace hhbundle {

// Implemented in separate translation units to avoid macro/header collisions:
Slot* createDriftLoomSlot(void* arena, size_t arenaBytes, uint8_t* sdram, size_t sdramBytes);
Slot* createLongspanSlot(void* arena, size_t arenaBytes);

// Dedicated D2 SRAM reverb buffer for Cold Archive (95 KB, matching standalone Seed 1.2 build)
#if defined(__arm__)
COLD_ARCHIVE12_REVERB_MEMORY
#endif
static float gColdArchiveReverbMemory[coldarchive12::Engine::kReverbSamples];

namespace {

template <class T, class... Args>
Slot* makeInArena(void* arena, size_t arenaBytes, Args&&... args) {
    static_assert(sizeof(T) <= kSlotArenaBytes, "Slot exceeds kSlotArenaBytes");
    if (arenaBytes < sizeof(T)) return nullptr;
    return new (arena) T(std::forward<Args>(args)...);
}

// 0: Backscatter
struct BackscatterSlot final : Slot {
    hhbackscatter::Controls controls;
    backward::Engine engines[2];
    BackscatterSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * backward::Engine::memorySamples, sr, c);
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p));
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p));
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 3: Bloom
struct BloomSlot final : Slot {
    hhbloom::Controls controls;
    bloom::Engine engines[2];
    BloomSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * bloom::Engine::memorySamples, sr, false, c ? 1.f : -1.f);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p) * controls.outputGain);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p) * controls.outputGain);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 4: Afterimage
struct AfterimageSlot final : Slot {
    hhafterimage::Controls controls;
    hhafterimage::Engine engine;
    AfterimageSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], l, r, controls.p);
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 5: Prism Wake
struct PrismWakeSlot final : Slot {
    hhprismwake::Controls controls;
    hhprismwake::Engine engine;
    PrismWakeSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], l, r, controls.p);
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 6: Splice Relay
struct SpliceRelaySlot final : Slot {
    splicerelayv3::Controls controls;
    splicerelay::V3Engine engine;
    explicit SpliceRelaySlot(uint8_t* sdram) {
        engine.init(reinterpret_cast<float*>(sdram));
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            const float y = fb::safe(engine.process(inL[i] + inR[i], controls.p));
            outL[i] = outR[i] = y;
        }
    }
    float leftLight() const override { return controls.light(0) ? 1.f : 0.f; }
    float rightLight() const override { return controls.light(1) ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 7: Fault Garden
struct FaultGardenSlot final : Slot {
    hhfault::Controls controls;
    fault::Engine engines[2];
    FaultGardenSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * fault::Engine::memorySamples, sr, false, c ? 1.f : -1.f);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p) * controls.outputGain);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p) * controls.outputGain);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 8: Fracture Hall
struct FractureHallSlot final : Slot {
    hhfracture::Controls controls;
    fracture::Engine engines[2];
    FractureHallSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * fracture::Engine::memorySamples, sr, false, c ? 1.f : -1.f);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p) * controls.outputGain);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p) * controls.outputGain);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 9: Cold Archive
struct ColdArchiveSlot final : Slot {
    hhcoldarchive::Controls controls;
    coldarchive12::Engine engine;
    unsigned elapsedSamples = 0;
    ColdArchiveSlot(uint8_t* sdram, float sr) {
        coldArchive12EnableReverbMemory();
        engine.init(reinterpret_cast<float*>(sdram), gColdArchiveReverbMemory, coldarchive12::Engine::kReverbSamples, sr);
        engine.style = coldarchive12::RefractStyle::Slow;
        controls.syncEngine(engine);
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr, engine);
        const float g = controls.outputGain;
        for (size_t i = 0; i < n; ++i) {
            float l = 0.f, r = 0.f;
            engine.process(inL[i], inR[i], l, r);
            outL[i] = fb::safe(l * g);
            outR[i] = fb::safe(r * g);
        }
        elapsedSamples += static_cast<unsigned>(n);
    }
    float leftLight() const override { return controls.leftLight(engine.loop(0), elapsedSamples) ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight(engine.loop(1), elapsedSamples) ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 10: Lanes
struct LanesSlot final : Slot {
    hhlanes::Controls controls;
    lanes::Engine engines[2];
    LanesSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) {
            engines[c].init(mem + (c * 2) * 192000, mem + (c * 2 + 1) * 192000, 192000, sr);
        }
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const float g = controls.outputGain;
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p, controls.lockGlitch, controls.lockFreeze) * g);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p, controls.lockGlitch, controls.lockFreeze) * g);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 11: Still Current
struct StillCurrentSlot final : Slot {
    hhstillcurrent::Controls controls;
    stillcurrent::Engine engines[2];
    StillCurrentSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) {
            engines[c].init(mem + (c * 2) * 192000, mem + (c * 2 + 1) * 192000, 192000, sr);
        }
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const float g = controls.outputGain;
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p, controls.lockGlitch, controls.lockFreeze) * g);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p, controls.lockGlitch, controls.lockFreeze) * g);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 12: Arcade Relay
struct ArcadeRelaySlot final : Slot {
    hharcaderelay::Controls controls;
    hharcaderelay::Engine engine;
    ArcadeRelaySlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        engine.init(mem, mem + hharcaderelay::kStutterFrames, hharcaderelay::kStutterFrames, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const auto p = controls.params();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], p, l, r);
            outL[i] = fb::safe(controls.engaged ? l : inL[i]);
            outR[i] = fb::safe(controls.engaged ? r : inR[i]);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

// 13: Dust Circuit
struct DustCircuitSlot final : Slot {
    hhdustcircuit::Controls controls;
    dustcircuit::Engine engines[2];
    DustCircuitSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * dustcircuit::Engine::memorySamples, sr, c ? 1 : -1);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p) * controls.outputGain);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p) * controls.outputGain);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight(engines[0].autoFrozen()) ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 14: Phantasmagoria
struct PhantasmagoriaSlot final : Slot {
    hhphantasm::Controls controls;
    phantasm::Engine engine;
    explicit PhantasmagoriaSlot(uint8_t* sdram) {
        engine.init(reinterpret_cast<float*>(sdram));
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        float k[6];
        bool sw[4];
        controls.fillEngine(k, sw);
        engine.parameters(k, sw, controls.engaged, controls.freeze, controls.accum);
        const float g = controls.outputGain;
        for (size_t i = 0; i < n; ++i) {
            const float y = fb::safe(engine.process(0.5f * (inL[i] + inR[i])) * g);
            outL[i] = outR[i] = y;
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 15: Ghost Reel
struct GhostReelSlot final : Slot {
    hhghostreel::Controls controls;
    guarded::StereoEngine engine;
    GhostReelSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        constexpr size_t kHist = 48000u * 60u;
        constexpr size_t kDelay = 96017u;
        constexpr size_t kRev = 8192u;
        float* h0 = mem;
        float* h1 = h0 + kHist;
        float* d0 = h1 + kHist;
        float* d1 = d0 + kDelay;
        float* r0 = d1 + kDelay;
        float* r1 = r0 + kRev;
        engine.init(0, h0, kHist, d0, kDelay, sr);
        engine.init(1, h1, kHist, d1, kDelay, sr);
        engine.initSpace(0, r0);
        engine.initSpace(1, r1);
        controls.delay = true;
        controls.loop = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const bool active = controls.p.loop || controls.p.delay;
        for (size_t i = 0; i < n; ++i) {
            const float x[2] = {inL[i], inR[i]};
            float wet[2] = {x[0], x[1]};
            engine.process(x, wet, controls.p, controls.freeze);
            outL[i] = fb::safe(active ? wet[0] * controls.outputGain : x[0]);
            outR[i] = fb::safe(active ? wet[1] * controls.outputGain : x[1]);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 17: Needle Skip (places its two large needleskip::Engine instances in SDRAM)
struct NeedleSkipSlot final : Slot {
    needleskip::Controller controls;
    needleskip::Engine* engines[2]{};
    uint32_t lastNowMs = 0;
    NeedleSkipSlot(uint8_t* sdram, float sr) {
        size_t offset = 0;
        const size_t engStride = (sizeof(needleskip::Engine) + 15u) & ~size_t(15u);
        for (int c = 0; c < 2; ++c) {
            engines[c] = new (sdram + offset) needleskip::Engine;
            offset += engStride;
        }
        auto* mem = reinterpret_cast<float*>(sdram + offset);
        for (int c = 0; c < 2; ++c) {
            engines[c]->init(mem + c * needleskip::Engine::memorySamples, sr, c);
        }
    }
    ~NeedleSkipSlot() override {
        for (int c = 0; c < 2; ++c) if (engines[c]) engines[c]->~Engine();
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t nowMs) override {
        lastNowMs = nowMs;
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0]->process(inL[i], controls.p));
            controls.observeRecording(*engines[0]);
            outR[i] = fb::safe(engines[1]->process(inR[i], controls.p));
        }
    }
    float leftLight() const override {
        const bool recBlink = ((lastNowMs / 125u) % 2u) == 0u;
        return (controls.p.recActive ? recBlink : controls.leftLight()) ? 1.f : 0.f;
    }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 18: Shatterbox
struct ShatterboxSlot final : Slot {
    hhshatter::Controls controls;
    shatter::Engine engines[2];
    ShatterboxSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * shatter::Engine::memorySamples, sr, false, c ? 1.f : -1.f);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p) * controls.outputGain);
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p) * controls.outputGain);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 19: Strings & Space
struct StringsSpaceSlot final : Slot {
    strings_space::Controller controls;
    strings_space::Engine engines[2];
    StringsSpaceSlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        for (int c = 0; c < 2; ++c) engines[c].init(mem + c * strings_space::Engine::memorySamples, sr, c ? 1 : -1);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            outL[i] = fb::safe(engines[0].process(inL[i], controls.p));
            outR[i] = fb::safe(engines[1].process(inR[i], controls.p));
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 20: Soft Recall
struct SoftRecallSlot final : Slot {
    hhsoftrecall::Controls controls;
    softrecall::Engine engine;
    float lightClock = 0.f;
    SoftRecallSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), sr);
        controls.left.on = controls.right.on = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        const float dt = float(n) / sr;
        lightClock += dt;
        if (lightClock >= 100.f) lightClock -= 100.f;
        controls.update(in, dt);
        const float g = controls.masterGain();
        for (size_t i = 0; i < n; ++i) {
            float l = 0.f, r = 0.f;
            engine.process(inL[i], inR[i], controls.p, l, r);
            outL[i] = fb::safe(l * g);
            outR[i] = fb::safe(r * g);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight(lightClock) ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 21: Air Debris
struct AirDebrisSlot final : Slot {
    airdebris::Controls controls;
    airdebris::Engine engine;
    AirDebrisSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        for (size_t i = 0; i < n; ++i) {
            float stereo[2];
            engine.process(inL[i], inR[i], controls.p, stereo);
            outL[i] = fb::safe(stereo[0]);
            outR[i] = fb::safe(stereo[1]);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};

// 26: Glass Jaw
struct GlassJawSlot final : Slot {
    glassjaw::Controls controls;
    glassjaw::Engine engine;
    GlassJawSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), sr);
        controls.patch = &engine.patch;
        controls.engaged = true;
        controls.recall(0);
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        engine.engaged = controls.engaged;
        engine.holdNotes = controls.holdActive();
        for (size_t i = 0; i < n; ++i) {
            float stereo[2];
            engine.process(inL[i], inR[i], stereo);
            outL[i] = fb::safe(stereo[0]);
            outR[i] = fb::safe(stereo[1]);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    void readLiveState(fb::livemidi::LiveState& out) const override {
        fb::livemidi::readControlsLive(controls, out);
    }
    void applyRemote(const fb::livemidi::RemoteCommand& cmd) override {
        if (cmd.op == fb::livemidi::RemoteOp::SetDeepIndex) {
            controls.deepIndex = cmd.value;
            return;
        }
        if (cmd.op == fb::livemidi::RemoteOp::SetDeepValue) {
            controls.setDeepMidi(controls.deepIndex, cmd.value);
            return;
        }
        fb::livemidi::applyControlsRemote(controls, cmd);
    }
};

// 22: Cut Sequence
struct CutSequenceSlot final : Slot {
    hhcutsequence::Controls controls;
    hhcutsequence::Engine engine;
    CutSequenceSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), hhcutsequence::kTotalFrames, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const auto p = controls.params();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], p, l, r);
            outL[i] = fb::safe(controls.engaged ? l : inL[i]);
            outR[i] = fb::safe(controls.engaged ? r : inR[i]);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

// 23: Shard
struct ShardSlot final : Slot {
    hhshard::Controls controls;
    hhshard::Engine engine;
    ShardSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), hhshard::kTotalFloats, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        auto p = controls.params();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], p, l, r);
            p.triggerPulse = false;
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

// 24: Signal Wreck
struct SignalWreckSlot final : Slot {
    hhsignalwreck::Controls controls;
    hhsignalwreck::Engine engine;
    SignalWreckSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), hhsignalwreck::kTotalFloats, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        auto act = controls.actions();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], controls.liveDeep, act, l, r);
            act.needleSkip = false;
            act.glitchRearmPulse = false;
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

// 25: Storybook
struct StorybookSlot final : Slot {
    hhstorybook::Controls controls;
    hhstorybook::Engine engine;
    StorybookSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), hhstorybook::kTotalFloats, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const auto p = controls.params();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], p, l, r);
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

// 26: Rain Relay
struct RainRelaySlot final : Slot {
    rainrelay::Controls controls;
    rainrelay::Engine delay;
    RainRelaySlot(uint8_t* sdram, float sr) {
        auto* mem = reinterpret_cast<float*>(sdram);
        delay.init(mem, mem + rainrelay::Engine::tapeSamples, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        delay.parameters(controls);
        for (size_t i = 0; i < n; ++i) {
            float stereo[2];
            delay.process(inL[i], inR[i], stereo);
            outL[i] = fb::safe(stereo[0]);
            outR[i] = fb::safe(stereo[1]);
        }
    }
    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override {
        return controls.rightLight(delay.motionActive, controls.randomOctaves()) ? 1.f : 0.f;
    }
    HH_SLOT_LIVE_METHODS
};

// 28: Memory Drift
struct MemoryDriftSlot final : Slot {
    hhmemorydrift::Controls controls;
    hhmemorydrift::Engine engine;
    MemoryDriftSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), hhmemorydrift::kTotalFloats, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        auto p = controls.params();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], p, l, r);
            p.wipePulse = false;
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

// 29: Bit Fallout
struct BitFalloutSlot final : Slot {
    hhbitfallout::Controls controls;
    hhbitfallout::Engine engine;
    BitFalloutSlot(uint8_t* sdram, float sr) {
        engine.init(reinterpret_cast<float*>(sdram), hhbitfallout::kTotalFloats, sr);
        controls.engaged = true;
    }
    void process(const fb::ControlInput& in, const float* inL, const float* inR,
                 float* outL, float* outR, size_t n, float sr, uint32_t) override {
        controls.update(in, float(n) / sr);
        const auto p = controls.params();
        for (size_t i = 0; i < n; ++i) {
            float l = inL[i], r = inR[i];
            engine.process(inL[i], inR[i], p, l, r);
            outL[i] = fb::safe(l);
            outR[i] = fb::safe(r);
        }
    }
    float leftLight() const override { return controls.leftLight(); }
    float rightLight() const override { return controls.rightLight(); }
    HH_SLOT_LIVE_METHODS
};

} // namespace

Slot* createSlot(int index, void* arena, size_t arenaBytes, uint8_t* sdram, size_t sdramBytes, float sr) {
    switch (index) {
        case 0:  return makeInArena<SignalWreckSlot>(arena, arenaBytes, sdram, sr);
        case 1:  return makeInArena<BackscatterSlot>(arena, arenaBytes, sdram, sr);
        case 3:  return createDriftLoomSlot(arena, arenaBytes, sdram, sdramBytes);
        case 4:  return makeInArena<BloomSlot>(arena, arenaBytes, sdram, sr);
        case 5:  return makeInArena<AfterimageSlot>(arena, arenaBytes, sdram, sr);
        case 6:  return makeInArena<PrismWakeSlot>(arena, arenaBytes, sdram, sr);
        case 7:  return makeInArena<SpliceRelaySlot>(arena, arenaBytes, sdram);
        case 8:  return makeInArena<FaultGardenSlot>(arena, arenaBytes, sdram, sr);
        case 9:  return makeInArena<FractureHallSlot>(arena, arenaBytes, sdram, sr);
        case 10: return makeInArena<CutSequenceSlot>(arena, arenaBytes, sdram, sr);
        case 11: return makeInArena<ColdArchiveSlot>(arena, arenaBytes, sdram, sr);
        case 12: return makeInArena<LanesSlot>(arena, arenaBytes, sdram, sr);
        case 13: return makeInArena<StillCurrentSlot>(arena, arenaBytes, sdram, sr);
        case 14: return makeInArena<ArcadeRelaySlot>(arena, arenaBytes, sdram, sr);
        case 15: return makeInArena<DustCircuitSlot>(arena, arenaBytes, sdram, sr);
        case 16: return makeInArena<PhantasmagoriaSlot>(arena, arenaBytes, sdram);
        case 17: return makeInArena<GhostReelSlot>(arena, arenaBytes, sdram, sr);
        case 18: return createLongspanSlot(arena, arenaBytes);
        case 19: return makeInArena<NeedleSkipSlot>(arena, arenaBytes, sdram, sr);
        case 20: return makeInArena<ShardSlot>(arena, arenaBytes, sdram, sr);
        case 21: return makeInArena<ShatterboxSlot>(arena, arenaBytes, sdram, sr);
        case 22: return makeInArena<StorybookSlot>(arena, arenaBytes, sdram, sr);
        case 23: return makeInArena<StringsSpaceSlot>(arena, arenaBytes, sdram, sr);
        case 24: return makeInArena<SoftRecallSlot>(arena, arenaBytes, sdram, sr);
        case 25: return makeInArena<AirDebrisSlot>(arena, arenaBytes, sdram, sr);
        case 26: return makeInArena<RainRelaySlot>(arena, arenaBytes, sdram, sr);
        case 27: return makeInArena<GlassJawSlot>(arena, arenaBytes, sdram, sr);
        case 28: return makeInArena<MemoryDriftSlot>(arena, arenaBytes, sdram, sr);
        case 29: return makeInArena<BitFalloutSlot>(arena, arenaBytes, sdram, sr);
        default: return makeInArena<PrismWakeSlot>(arena, arenaBytes, sdram, sr);
    }
}

} // namespace hhbundle
