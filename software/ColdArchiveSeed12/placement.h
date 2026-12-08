#pragma once
// Where the Drift reverb's delay memory lives on the Seed (95,028 bytes, float).
//  * Internal-flash firmware (APP_TYPE=BOOT_NONE, this folder's effect.cpp): an ordinary global.
//    libDaisy's flash linker script puts it in the 512 KB AXI SRAM (fast, cached).
//  * Bootloader builds (APP_TYPE=BOOT_SRAM: the bundle and its timing probe): there, ordinary
//    globals go to the 128 KB DTCM, which the bundle needs for itself. The ".heap" section is
//    the only free on-chip block in libDaisy's BOOT_SRAM script: 256 KB of D2 SRAM at
//    0x30008000, cached, unused by the bundle. newlib's heap starts after it (end = .), so they
//    never overlap.
// Never SDRAM: waiting for SDRAM is most of what this placement removes.
#if defined(BOOT_APP)
#define COLD_ARCHIVE12_REVERB_MEMORY __attribute__((section(".heap"), aligned(32)))
#else
#define COLD_ARCHIVE12_REVERB_MEMORY __attribute__((aligned(32)))
#endif
#if defined(BOOT_APP) && defined(__arm__)
#include "daisy_seed.h"
// D2 SRAM clocks (harmless if already on).
inline void coldArchive12EnableReverbMemory() { __HAL_RCC_D2SRAM1_CLK_ENABLE(); __HAL_RCC_D2SRAM2_CLK_ENABLE(); __HAL_RCC_D2SRAM3_CLK_ENABLE(); }
#else
inline void coldArchive12EnableReverbMemory() {}
#endif
