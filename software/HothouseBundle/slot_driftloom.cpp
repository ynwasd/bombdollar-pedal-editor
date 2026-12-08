#include <cstring>
#include <new>
#include "slot-base.h"
#include "../HothouseDriftLoom/controls.h"

namespace hhbundle {

namespace {
struct DriftLoomSlot final : Slot {
    hhdriftloom::Controls controls;
    beads::Processor processor;
    beads::Processor::Media activeMedia = beads::Processor::MEDIA_DIGITAL;
    bool activeMono = false;

    DriftLoomSlot(uint8_t* sdram, size_t sdramBytes) {
        // Use shared SDRAM: 512 KB delay1 + 256 KB delay2 + 64 KB reverbBuffer
        constexpr size_t kNeed = 512u * 1024u + 256u * 1024u + 32768u * sizeof(uint16_t);
        if (sdramBytes >= kNeed) {
            std::memset(sdram, 0, kNeed);
            uint8_t* d1 = sdram;
            uint8_t* d2 = sdram + 512u * 1024u;
            auto* rev = reinterpret_cast<uint16_t*>(sdram + 768u * 1024u);
            uint8_t* buffers[3] = {d1, d1 + 256u * 1024u, d2};
            processor.Init(buffers, rev);
            activeMedia = controls.media();
            activeMono = controls.monoBuffer();
            processor.Configure(activeMedia, activeMono);
        }
        controls.engaged = true;
    }

    void process(const fb::ControlInput& input,
                 const float* inL, const float* inR,
                 float* outL, float* outR,
                 size_t count, float sr, uint32_t) override {
        controls.update(input, float(count) / sr);
        const auto m = controls.media();
        const bool mono = controls.monoBuffer();
        if (m != activeMedia || mono != activeMono) {
            processor.Configure(m, mono);
            activeMedia = m;
            activeMono = mono;
        }

        beads::ModulatedParameter density;
        beads::Parameters params;
        beads::Processor::MixParameters mix;
        controls.fillProcessor(density, params, mix);
        const float g = controls.outputGain;

        constexpr size_t kBlock = 12;
        beads::FloatFrame inF[kBlock], outF[kBlock];
        bool freezes[kBlock];
        for (size_t i = 0; i < kBlock; ++i) freezes[i] = controls.freeze;

        for (size_t offset = 0; offset < count; offset += kBlock) {
            const size_t n = (count - offset < kBlock) ? (count - offset) : kBlock;
            for (size_t i = 0; i < n; ++i) inF[i] = {inL[offset + i], inR[offset + i]};
            processor.Process(controls.seedState(), nullptr, freezes, density, params, mix, inF, outF, n);
            for (size_t i = 0; i < n; ++i) {
                const float l = controls.engaged ? outF[i].l * g : inL[offset + i];
                const float r = controls.engaged ? outF[i].r * g : inR[offset + i];
                outL[offset + i] = fb::safe(l);
                outR[offset + i] = fb::safe(r);
            }
        }
    }

    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};
} // namespace

Slot* createDriftLoomSlot(void* arena, size_t arenaBytes, uint8_t* sdram, size_t sdramBytes) {
    static_assert(sizeof(DriftLoomSlot) <= 96u * 1024u, "DriftLoomSlot too large");
    if (arenaBytes < sizeof(DriftLoomSlot)) return nullptr;
    return new (arena) DriftLoomSlot(sdram, sdramBytes);
}

} // namespace hhbundle
