#if defined(__arm__)
#define PORT_FIRMWARE
#define PORT_POOL_BYTES 16
#include "../SourcePorts/arena.h"
#endif
#include <new>
#include "slot-base.h"
#include "../LongspanFunBox/engine.h"
#include "../HothouseLongspan/controls.h"

namespace hhbundle {

namespace {
struct LongspanSlot final : Slot {
    port::Engine engine;
    hhlongspan::Controls controls;

    LongspanSlot() {
        engine.init();
        controls.engaged = true;
    }

    void process(const fb::ControlInput& input,
                 const float* inL, const float* inR,
                 float* outL, float* outR,
                 size_t count, float sr, uint32_t) override {
        controls.update(input, float(count) / sr);
        float parameters[18];
        controls.fillParameters(parameters);
        engine.configure(parameters, false, controls.frozen());
        engine.process(inL, inR, outL, outR);
        if (!controls.engaged) {
            for (size_t i = 0; i < count; ++i) {
                outL[i] = inL[i];
                outR[i] = inR[i];
            }
        } else {
            for (size_t i = 0; i < count; ++i) {
                outL[i] = fb::safe(outL[i]);
                outR[i] = fb::safe(outR[i]);
            }
        }
    }

    float leftLight() const override { return controls.leftLight() ? 1.f : 0.f; }
    float rightLight() const override { return controls.rightLight() ? 1.f : 0.f; }
    HH_SLOT_LIVE_METHODS
};
} // namespace

Slot* createLongspanSlot(void* arena, size_t arenaBytes) {
    static_assert(sizeof(LongspanSlot) <= 96u * 1024u, "LongspanSlot too large");
    if (arenaBytes < sizeof(LongspanSlot)) return nullptr;
    return new (arena) LongspanSlot();
}

} // namespace hhbundle
