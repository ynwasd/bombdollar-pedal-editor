#pragma once
#include <cstddef>
#include <cstdint>
#include "slot-base.h"

namespace hhbundle {

// Shared SDRAM buffer sized for the largest consumer (Cold Archive: 48000*60*4*4 = 46,080,000 B).
// Longspan keeps its own 8 MB SDRAM arena (48 MB + 8 MB = 56 MB < 64 MB Seed SDRAM).
constexpr size_t kSharedSdramBytes = 48u * 1024u * 1024u;

// Shared slot object arena in SRAM/DTCM for placement-new of the single active effect.
constexpr size_t kSlotArenaBytes = 96u * 1024u;

Slot* createSlot(int index,
                 void* arena, size_t arenaBytes,
                 uint8_t* sdram, size_t sdramBytes,
                 float sampleRate);

} // namespace hhbundle
