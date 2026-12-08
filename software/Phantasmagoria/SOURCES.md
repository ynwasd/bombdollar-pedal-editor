# Sources and exact port boundary

- Repository: https://github.com/FuzzyLotus/Phantasmagoria
- Source revision: `9fe6081128b7b01e95e9386c3acac2c3669dffb8` (HEAD verified October 4, 2026).
- Active source: https://github.com/FuzzyLotus/Phantasmagoria/blob/9fe6081128b7b01e95e9386c3acac2c3669dffb8/phantasmagoria.cpp
- Engine source SHA256: `d8c8b6eeb3441981404b4b88a8b1cb56f278dc7dbf33c16195699fb2389d1559`.

`generate-port.py` verifies the source checksum, converts the original global DSP state into instance members, moves fixed audio buffers into caller-owned storage, extracts the original initialization and parameter equations, and changes only the input/output plumbing of the sample callback. The function-local evolution phase becomes resettable instance state. DaisySP's actual Oscillator and fonepole implementation come from this repository's pinned dependency; they are not approximations. Delay/reverb/freeze memory sizes, filter constants, reverse windows, math approximations and saturators remain original.

`test-native.cpp` includes the untouched upstream file through tiny test-only hardware stubs. It calls the original main initialization, original UpdateControls and original AudioCallback. Reference Analog/Parameter stubs supply normalized knob values with the original LINEAR scaling. This compares digital processing and parameter/gesture mapping after analog sampling; it does not emulate a Terrarium's ADC, smoothing/noise, board circuitry or elapsed wall time. Control time is explicitly advanced in milliseconds. The port uses original mono input/output routing.

Local additions: all FunBox wrappers and tests, complete reset, optional preset chooser, saved-value pickup, 24 factory settings, and private browser interface. The factory values are new settings for the original algorithms. They are not upstream factory presets. There is no reverb, fuzz, pitch or gain redesign inside this port. Existing Memory Bloom remains a separate, deliberately changed instrument.

The source repository includes GPL-3.0 and a README with an additional noncommercial statement. Both are retained unmodified; this local work makes no distribution/license-resolution claim. No source is pushed, recording uploaded or public binary distributed.
