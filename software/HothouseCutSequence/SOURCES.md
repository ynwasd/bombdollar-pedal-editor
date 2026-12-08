# Hothouse Cut Sequence — Sources & Provenance

- **Design Inspiration:** Glitchmachines Fracture (`GI-AD8F` in BombDollar `INSPIRATION.md`) — buffer stutter (`-2×` to `+2×`), 4×-oversampled leapfrog saturating State Variable Filter (`x / sqrt(x² + 1)` damping + dual-stage `tanh` integrator clipping), smoothed modulated delay, and multi-wave LFO routing.
- **Implementation:** Clean-room C++17 implementation written for BombDollar / FunBox Hothouse (`software/shared/fracture-svf.h` and `software/HothouseCutSequence/engine.h`).
- **License:** Original BombDollar work in this release is available under GPL-3.0-only.
