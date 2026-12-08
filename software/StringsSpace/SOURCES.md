# Strings and Space (Hothouse prototype) — sources

StringsSpace is original C++ code. No manufacturer code is compiled or copied. "StringsSpace" is a working folder name, not an approved product name.

| Source | What it gave | How it is used |
|---|---|---|
| [Electronic Audio Experiments Prismatic Wall](https://www.electronicaudioexperiments.com/pedals/prismatic-wall), read November 12, 2026 | Concept of incoming sound exciting a sympathetic bank of tuned imaginary strings with harmonic intervals and damping | Musical inspiration only; our four-string phase-compensated resonator bank is original |
| [Electronic Audio Experiments Scattering blog post](https://www.electronicaudioexperiments.com/blog/scattering-2026-08-27), read November 12, 2026 | Concept of a stereo multi-tap reverb network with modulated space and sustained hold | Musical inspiration only; our four-line orthogonal feedback network is original |
| [Cleveland Music Co. HothouseExamples `src/hothouse.cpp`](https://github.com/clevelandmusicco/HothouseExamples/blob/ff2b5ac0874fd03557eece62dbb3c784562cb7ee/src/hothouse.cpp), commit `ff2b5ac0874fd03557eece62dbb3c784562cb7ee` | Hothouse pin mapping: knobs D16–D21, toggles D9/D10, D7/D8, D5/D6, stomps D25/D26, LEDs D22/D23 | Used via `../HothouseBloom/board.h` |
| `../shared/dsp.h`, `../shared/bounded-ring.h`, `../shared/control-input.h`, `../HothouseBloom/board.h`, `../HothouseBloom/bridge.h`, `../DustCircuit/make-presets.py` | Shared ring buffers, control smoothing, Hothouse hardware/browser adapters and preset-saving pattern | Shared project code |

Catalog records: `SRC-EAE-001`, `SRC-EAE-002` in `../references/catalog/sources.json`.
