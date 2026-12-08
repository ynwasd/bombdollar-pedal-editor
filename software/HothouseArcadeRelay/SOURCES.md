# Sources — Hothouse Arcade Relay

- **Inspiration:** Meris Ottobit Jr. (BombDollar Glitch Index `GI-D32E`, https://bombdollar.com/glitch-pedals/pedal/meris-ottobit-jr/).
- **Public documentation consulted:** Meris Ottobit Jr. official product page and manual specifications (48 Hz–48 kHz sample-rate reduction, 1–24 bit crushing, 96 Hz–24 kHz resonant ladder low-pass filter, full/double/half/random stutter with hold freeze, and 6-step Pitch/Filter/Sample-Rate sequencer with skip and mute steps).
- **DSP implementation:** Original C++17 stereo DSP authored for BombDollar Hothouse (`engine.h`, `controls.h`, `effect.cpp`, `demo-engine.cpp`). No proprietary code or firmware was used.
