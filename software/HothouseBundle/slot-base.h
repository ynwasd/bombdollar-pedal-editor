#pragma once
#include <cstddef>
#include <cstdint>
#include "../shared/control-input.h"
#include "../shared/live-midi.h"

namespace hhbundle {

constexpr int kSlotCount = 30;

// Keep wire protocol IDs stable between the working and public editions.
constexpr bool slotAvailable(int index) {
    return index >= 0 && index < kSlotCount && index != 2;
}

struct SlotInfo {
    const char* name;
    const uint8_t* voiceAdpcm;
    size_t voiceSize;
};

// Names show on the phone screen. The spoken names are not stored here (the
// program memory is full); they come from the voice pack, see voice.h.
inline constexpr SlotInfo kSlots[kSlotCount] = {
    {"Signal Wreck",    nullptr, 0},
    {"Backscatter",     nullptr, 0},
    {"",                nullptr, 0}, // Reserved legacy slot.
    {"Drift Loom",      nullptr, 0},
    {"Bloom",           nullptr, 0},
    {"Afterimage",      nullptr, 0},
    {"Prism Wake",      nullptr, 0},
    {"Splice Relay",    nullptr, 0},
    {"Fault Garden",    nullptr, 0},
    {"Fracture Hall",   nullptr, 0},
    {"Cut Sequence",    nullptr, 0},
    {"Cold Archive",    nullptr, 0},
    {"Lanes",           nullptr, 0},
    {"Still Current",   nullptr, 0},
    {"Arcade Relay",    nullptr, 0},
    {"Dust Circuit",    nullptr, 0},
    {"Phantasmagoria",  nullptr, 0},
    {"Ghost Reel",      nullptr, 0},
    {"Longspan",        nullptr, 0},
    {"Needle Skip",     nullptr, 0},
    {"Shard",           nullptr, 0},
    {"Shatterbox",      nullptr, 0},
    {"Storybook",       nullptr, 0},
    {"Strings & Space", nullptr, 0},
    {"Soft Recall",     nullptr, 0},
    {"Air Debris",      nullptr, 0},
    {"Rain Relay",      nullptr, 0},
    {"Glass Jaw",       nullptr, 0},
    {"Memory Drift",    nullptr, 0},
    {"Bit Fallout",     nullptr, 0},
};

struct Slot {
    virtual ~Slot() = default;
    virtual void process(const fb::ControlInput& input,
                         const float* inL, const float* inR,
                         float* outL, float* outR,
                         size_t count, float sr, uint32_t nowMs) = 0;
    virtual float leftLight() const = 0;
    virtual float rightLight() const = 0;
    virtual void readLiveState(fb::livemidi::LiveState&) const {}
    virtual void applyRemote(const fb::livemidi::RemoteCommand&) {}
};

#define HH_SLOT_LIVE_METHODS \
    void readLiveState(fb::livemidi::LiveState& out) const override { \
        fb::livemidi::readControlsLive(controls, out); \
    } \
    void applyRemote(const fb::livemidi::RemoteCommand& cmd) override { \
        fb::livemidi::applyControlsRemote(controls, cmd); \
    }

} // namespace hhbundle
