# Hothouse Bloom — source and hardware provenance

Audio engine is the identical `../MemoryBloom/engine.h`, not a copied fork. All algorithm provenance and GPL qualifications in [Memory Bloom SOURCES](../MemoryBloom/SOURCES.md) apply. Primary external project: [FuzzyLotus/Phantasmagoria](https://github.com/FuzzyLotus/Phantasmagoria).

Hardware pin facts verified against [Cleveland Music Co. HothouseExamples src/hothouse.cpp](https://github.com/clevelandmusicco/HothouseExamples/blob/ff2b5ac0874fd03557eece62dbb3c784562cb7ee/src/hothouse.cpp), commit `ff2b5ac0874fd03557eece62dbb3c784562cb7ee`.

Independent `board.h` initializes knobs D16–D21, switch pairs D9/D10, D7/D8, D5/D6, stomps D25/D26 and LEDs D22/D23. These switch pins differ from FunBox. It uses six ADC channels and eight switch contacts; it initializes no DIPs, expression ADC or MIDI transport. It does not call the manufacturer's optional both-stomp bootloader reset. Both stomps are reserved for the secondary control page.

`hothouse::Controller` rejects unsupported DIP/expression/remote flags. Browser bridge ignores MIDI and preserves right input instead of accepting the FunBox mono DIP. The UI hides nonexistent hardware controls. `series/test-parity.mjs` compares 54 seconds across all 27 toggle combinations exactly against the FunBox engine with DIPs off. Physical jack wiring, switch orientation, CPU time and incoming board revision still require verification. No claim of firmware cross-flash compatibility: use only this separately compiled Hothouse build after hardware confirmation.
