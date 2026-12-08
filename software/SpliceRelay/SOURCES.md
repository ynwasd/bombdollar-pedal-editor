# Splice Relay — source and fidelity ledger

Reference: **Pladask Elektrisk Fabrikat v3**, researched October 4, 2026.

- [Official v3 manual](https://pladaskelektrisk.com/wp-content/uploads/2019/06/FAB3_manual_ENG.pdf): all sixteen program roles and P1/P2 ranges, Loop retention, processed feedback through EQ, expression assignment and 500 ms momentary footswitch behavior.
- [Official product page](https://pladaskelektrisk.com/product/fabrikat-tall-knobs/): the granular/sample-playback instrument and hardware identity. The page describes this version as discontinued; that does not affect the software interpretation.
- [Original manual in the archive](https://www.pladaskelektrisk.com/wp-content/uploads/2018/05/FABRIKAT_Manual_ENG.pdf): version context only. V3 is the control-behavior reference.

No manufacturer's DSP source was found in the inspected official material or focused public code search. No original binary, proprietary sound code, artwork or circuit model is included. All processing in `engine.h` is independently written, using local math/RNG helpers from `shared/dsp.h`. Browser transport and interface derive from the existing local demo infrastructure. No other external effect source was imported for this build.

## Program-by-program correspondence

| Program | Documented role reflected here | Our implementation |
|---|---|---|
| B1.1 | Stretch; P1 buffer 100–1000 ms, P2 reverse/freeze/forward | Unit-pitch overlapping grains scan a variable-size ring at −1…+1 speed |
| B1.2 | Stretch with independent octave pitch range | Grain read rate changes from half to double while scan speed stays separate |
| B1.3 | Stretch with 10–200 ms grains | Variable grain window; scan speed still independent |
| B1.4 | Forward/reverse pendulum | Scan direction reflects at buffer endpoints; grain size controls texture |
| B1.5 | Random direction at 0–10 Hz | Random direction scheduler independent of 0…1 scan speed |
| B1.6 | Scrub with random spread | Fixed scrub anchor with randomized grain offsets |
| B1.7 | Scrub with pitch | Scrub anchor plus independent half-to-double grain speed |
| B1.8 | Single-grain beat repeat, 10–1000 ms | One forward window reader, short edge fades, no randomization |
| B2.1 | Variable-speed tape, −2…+2 | One signed-speed read head; center stops and becomes silent |
| B2.2 | Nine octave/direction states | −2, −1, −½, −¼, stop, +¼, +½, +1, +2 |
| B2.3 | Two independently swept heads | Two signed-speed heads mixed equally |
| B2.4 | Two octave-stepped heads, harsher character | Quantized rates plus a local 12-bit-style amplitude reduction; not recovered original coloration |
| B2.5 | Random octave/direction at 0–40 Hz | Random choice of half, unity or double rates in either direction |
| B2.6 | Delay gradually becoming shuffled | Mix of full-buffer delay and overlapping randomized grains |
| B2.7 | Buffer shuffle with 20–400 ms grains | Random segment placement and sequential grain windows |
| B2.8 | 250 ms shuffle/mask with 10–200 ms grains | Independent random grain inclusion; zero excludes all, maximum excludes none |

Our ring holds up to one second at 48 kHz per channel. Four fixed grain slots use interpolated raised-cosine windows; tape modes use direct interpolated heads. Random sequences, window shape, overlap, gain, filtering, buffer regeneration and transition behavior are original choices. No side-by-side physical/audio-reference comparison establishes equal sound.

## Controls and deliberate departures

- The original has a rotary algorithm selector; four FunBox DIPs encode the same sixteen program addresses. The named browser menu changes those same DIPs, not a separate hidden program state.
- Six knobs supply P1, P2, Loop, Feedback, Mix and one of Tone/Master level/Input trim. Toggle 3 changes knob 6's assignment; saved-value pickup preserves the other settings.
- Tone is a digital low/high tilt in the wet/feedback path. Level has midpoint unity and +16 dB maximum before protection. Input trim adds a continuous digital −10…0 dB range. It does **not** emulate an analog input pad's headroom or change input impedance; a clipped converter cannot be repaired here.
- Left Loop override uses three choices: overdub, freeze, or added wet mute. Right is bypass. Both follow immediate-change/tap-latch/long-press-return behavior at 500 ms. Digital bypass is not the original relay bypass.
- Loop regenerates unprocessed buffer content; Feedback regenerates processed/tone-shaped output. Upper-range Loop layering injects new audio at a reduced level and limits accumulation. This gain law is an approximation.
- Program changes fully discard memory, matching the documented erase. Buffer-size changes also fully discard it; the original describes destructive resizing but does not specify this exact erase behavior. Two-millisecond resize hysteresis reduces knob jitter.
- FunBox runs independent left/right engines with matched random schedules. This stereo expansion is not a claim about original mono hardware behavior. Connect both inputs for stereo; no automatic mono duplication is implemented.
- Output soft limiting, an 0.08-per-sample change limit and short fades are deliberate protections. At extreme volume/feedback they change the sound. Grain masking, low repeat windows and harsh tape settings can still sound abruptly cut.
- No analog impedance switch, saved recordings, clock synchronization, user-program storage or AU port. Firmware starts bypassed; browser starts engaged. Expression and channel-1 CC14–19 share the hardware controller but the browser only simulates these messages.

These are sixteen distinct implemented behaviors, not sixteen presets over an unrelated reverb. Presets merely supply starting settings. Source, tests and receipts are local; recordings remain private. No endorsement by Pladask Elektrisk is implied.
