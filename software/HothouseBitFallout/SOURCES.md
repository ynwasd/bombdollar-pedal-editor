# HothouseBitFallout — Sources & Provenance

All DSP code in `HothouseBitFallout` is clean-room C++17 written for BombDollar / FunBox. No third-party source code or proprietary wavetable dumps were copied.

## Design References (Ideas & Specifications Only)

- **WMD Geiger Counter (Classic Pedal & Eurorack)** — William Mathewson Devices (`wmdevices.com`), official user manual specifications: analog high-gain input preamp with Tone and Tone Defeat, sample-rate reduction (~260/280 Hz to ~58 kHz), 8-bit down to 1-bit depth reduction, 8-bit logical AND Bit Mask mode, Pre/Post wavetable bit-crushing order, and 252 mathematical transfer-function wavetables (`00`–`FB`).
- **WMD Geiger Counter Pro** — official user manual specifications: wavetable Morph blending between adjacent tables, post-processing resonant anti-aliasing low-pass filter, parallel Wet/Dry and Preamp-Mix (`DRY` off) blending, and dual CV/expression modulation routing.
- **Community Settings Guides** — public user discussions (TalkBass, Modwiggler, user blog guides) documenting classic table zones (`00`–`02` clean/mild, `14`–`2B` organic crunch, `63` mid-range aggressive folding, `FB` extreme digital destruction) used to inspire the 20 factory presets.
- **Cleveland Music Co. Hothouse / FunBox Shared Framework** — BombDollar 3-page soft-takeover template (`software/HothouseShard`, `software/HothouseBloom/board.h`, `software/shared/`).
