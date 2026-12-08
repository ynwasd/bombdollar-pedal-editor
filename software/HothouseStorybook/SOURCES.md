# Sources & Provenance — HothouseStorybook

- **Inspiration (sound reference, no code copied):** Emily Hopkins' `EH STORYBOOK` preset (Preset 53) demonstrated on the Meris Ottobit X (`https://www.youtube.com/watch?v=Vt_YvPimtU4`, 3:05–3:57).
- **DSP implementation:** Original hardware-agnostic C++17 code written for BombDollar / FunBox (`engine.h`, `controls.h`), reusing only FunBox's own `software/shared/dsp.h`, `software/shared/control-input.h`, `software/shared/voice-announcer.h`, and `software/HothouseBloom/board.h`.
- **Hardware wrapper:** Cleveland Music Co. Hothouse / Electrosmith libDaisy pinout via `../HothouseBloom/board.h`.
- **Licence:** Original BombDollar code; no third-party GPL or proprietary firmware code incorporated.
