# Memory Bloom — precise provenance

Primary code source: [FuzzyLotus/Phantasmagoria](https://github.com/FuzzyLotus/Phantasmagoria), commit `9fe6081128b7b01e95e9386c3acac2c3669dffb8`.

- [Active phantasmagoria.cpp](https://github.com/FuzzyLotus/Phantasmagoria/blob/9fe6081128b7b01e95e9386c3acac2c3669dffb8/phantasmagoria.cpp), `GrainReader`: copied and adapted its two complementary triangle-window heads into `engine.h:ReversePair`. Each head wraps at zero amplitude. We replace its fixed 1 Hz / 1999 ms sweep with a 35–635 ms span and −12…+12 semitone rate. Reads are bounded, including wrap-rounding protection. Reverse rate also accounts for a stationary writer during freeze.
- Same file, `FreezeVoice`: adapted three continuously primed feedback memories at 97/149/199 ms into `engine.h`. Smooth gates transition from recording to recirculation. Our recirculation loses 0.1% each loop, so this is extended sustain rather than infinite mathematical freeze. Source had one mono input copied to both outputs; ours has independent stereo engines and user-controlled timing offsets.
- Same file, v31b Smear section: adapted +500/+1200 sample reads with coefficients .45/.28/.22, controlled by three smear positions. A feedback-dependent blur compounds on successive echoes. Source README describes an older room/halo version; this build follows the active Smear/Erosion code.
- Same file, reverb section: `../series/audio-support.h:Space` adapts the four taps at 83/151/227/311 ms and their averaged feedback. It adds variable decay/tone and stereo offsets. This inexpensive delay network is deliberately simpler than a commercial hall reverb.
- New local work: fuzz compensation, bounded output with smooth bypass, input and feedback routing, stutter hold, second control page, expression and MIDI mapping, native/browser tests. The evolving freeze modulation is scaled from the tape LFO rather than reproducing the original fourth switch.

Pristine source, README and GPL-3.0 license are retained in `upstream/`. The README also says noncommercial, inconsistent with its GPL file. This private build is not a public distribution or a claim that the conflicting statement is resolved. No closed binaries from this project were used. This is a substantial adaptation, not an exact recreation or an endorsed product.

Secondary inspiration: [xcporter/stammler](https://github.com/xcporter/stammler), commit `adee8f745fe810d7b0a72b983ff2c1eaadd57d8a`, reverse/filter/reverb organization. No Pure Data patch code is copied. See the earlier full-source survey in `../references/GLITCH-MINING.md`.
