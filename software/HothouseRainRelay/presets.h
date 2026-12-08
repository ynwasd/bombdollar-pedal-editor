#pragma once
// Factory sounds read from Hangman's published booklet drawings and the
// "Favorite Settings" video. Knob positions are our reading of those drawings.
namespace rainrelay {
struct Preset {
    float knobs[2][6];
    // Clock: 0 octaves, 1 free, 2 divisions.
    // Bypass: 0 cut, 1 trails, 2 steady level.
    // Extra: 0 random octaves, 1 follow, 2 play a recorded clock move.
    // Input: 0 stereo, 1 mono, 2 left only.
    int switches[4];
    int program; // 0 red … 5 aqua, 6 pitch, 7 raindrop
};
inline constexpr Preset presets[] = {
    // 4/4 Repeater — yellow, two synced taps, clean clock.
    {{{0.42f, 0.48f, 0.46f, 0.35f, 0.92f, 0.50f}, {0.72f, 0.45f, 0.55f, 0.00f, 0.20f, 0.40f}}, {1, 1, 1, 1}, 4},
    // Worship This Tone — aqua, one delay, slow ping-pong tremolo, swirl.
    {{{0.50f, 0.62f, 0.55f, 0.22f, 0.96f, 0.50f}, {0.68f, 0.70f, 0.75f, 0.00f, 0.15f, 0.40f}}, {1, 1, 1, 1}, 5},
    // Wet Dream-Pop — full wet, clock near the bottom, hiss left in on purpose.
    {{{0.28f, 0.58f, 1.00f, 0.12f, 0.10f, 0.88f}, {0.48f, 0.80f, 0.70f, 0.00f, 0.25f, 0.40f}}, {1, 1, 1, 1}, 5},
    // +1 Octave Looper — clock locked to octaves, parked one octave down.
    {{{0.40f, 0.84f, 0.70f, 0.05f, 0.75f, 0.50f}, {0.62f, 0.40f, 0.50f, 0.00f, 0.20f, 0.40f}}, {0, 1, 1, 1}, 5},
    // Lush Deconstructed Reverb — red, three drifting taps, long repeats.
    {{{0.62f, 0.66f, 0.52f, 0.18f, 0.82f, 0.50f}, {0.28f, 0.55f, 0.70f, 0.00f, 0.18f, 0.30f}}, {1, 1, 1, 1}, 0},
    // Ultra Stereo Dancing Delays — pink, ping-pong, wide vibrato.
    {{{0.48f, 0.60f, 0.58f, 0.16f, 0.90f, 0.50f}, {0.70f, 0.90f, 0.85f, 0.00f, 0.20f, 0.40f}}, {1, 1, 1, 1}, 3},
    // Secret Pitch — repeats climb when Trem is up.
    {{{0.45f, 0.72f, 0.60f, 0.82f, 0.88f, 0.50f}, {0.32f, 0.50f, 0.60f, 0.00f, 0.35f, 0.40f}}, {1, 1, 1, 1}, 6},
    // Haunted Alien Raindrop — the tape head wanders and the repeats ring.
    {{{0.50f, 0.66f, 0.62f, 0.70f, 0.80f, 0.50f}, {0.40f, 0.40f, 0.50f, 0.00f, 0.75f, 0.40f}}, {1, 1, 1, 1}, 7},
    // Short Slap — one bright echo, almost no repeat.
    {{{0.14f, 0.18f, 0.42f, 0.00f, 0.98f, 0.50f}, {0.88f, 0.12f, 0.40f, 0.00f, 0.10f, 0.40f}}, {1, 1, 1, 1}, 5},
    // Dotted Skip — two taps on the dotted clock step.
    {{{0.46f, 0.52f, 0.50f, 0.20f, 0.83f, 0.50f}, {0.74f, 0.30f, 0.50f, 0.00f, 0.15f, 0.40f}}, {2, 1, 1, 1}, 4},
    // Triplet Bounce — pink ping-pong on the triplet step.
    {{{0.40f, 0.48f, 0.52f, 0.30f, 0.72f, 0.50f}, {0.70f, 0.55f, 0.60f, 0.00f, 0.18f, 0.40f}}, {2, 1, 1, 0}, 3},
    // Half-Time Drift — green echoes at half clock.
    {{{0.55f, 0.60f, 0.50f, 0.16f, 0.61f, 0.50f}, {0.48f, 0.60f, 0.65f, 0.00f, 0.20f, 0.35f}}, {2, 1, 1, 1}, 2},
    // Cassette Hymn — clock down into tape hiss, one long echo.
    {{{0.36f, 0.64f, 0.62f, 0.18f, 0.28f, 0.50f}, {0.42f, 0.50f, 0.60f, 0.00f, 0.22f, 0.40f}}, {1, 1, 1, 1}, 5},
    // Old Radio — clock near the floor, hiss left in on purpose.
    {{{0.30f, 0.50f, 0.75f, 0.10f, 0.08f, 0.88f}, {0.55f, 0.35f, 0.50f, 0.00f, 0.30f, 0.40f}}, {1, 1, 1, 1}, 5},
    // Two Octaves Down — clock locked two octaves below the note.
    {{{0.42f, 0.70f, 0.58f, 0.04f, 0.50f, 0.50f}, {0.60f, 0.25f, 0.45f, 0.00f, 0.18f, 0.40f}}, {0, 1, 1, 1}, 5},
    // Three Octaves Down — clock locked three octaves below.
    {{{0.38f, 0.66f, 0.60f, 0.04f, 0.25f, 0.50f}, {0.50f, 0.20f, 0.40f, 0.00f, 0.20f, 0.40f}}, {0, 1, 1, 1}, 5},
    // Random Octaves — the clock jumps. Span is open, so it can use all five.
    {{{0.48f, 0.55f, 0.55f, 0.12f, 0.62f, 0.50f}, {0.65f, 0.40f, 0.55f, 0.00f, 0.15f, 0.05f}}, {1, 1, 0, 1}, 5},
    // Blooming Violin — the secret pitch climbs, and a dark filter lets each repeat open up.
    {{{0.44f, 0.74f, 0.64f, 0.92f, 0.90f, 0.50f}, {0.18f, 0.45f, 0.70f, 0.00f, 0.28f, 0.40f}}, {1, 1, 1, 1}, 6},
    // Down the Stairs — each repeat falls toward an octave down.
    {{{0.40f, 0.58f, 0.58f, 0.08f, 0.92f, 0.50f}, {0.55f, 0.30f, 0.50f, 0.00f, 0.22f, 0.40f}}, {1, 1, 1, 1}, 6},
    // Slight Climb — just above the note, still the secret pitch.
    {{{0.50f, 0.64f, 0.52f, 0.62f, 0.94f, 0.50f}, {0.48f, 0.55f, 0.65f, 0.00f, 0.20f, 0.40f}}, {1, 1, 1, 1}, 6},
    // Slow Rain — the tape head barely wanders, and the repeats ring dark.
    {{{0.52f, 0.60f, 0.56f, 0.28f, 0.88f, 0.50f}, {0.32f, 0.25f, 0.45f, 0.00f, 0.82f, 0.40f}}, {1, 1, 1, 1}, 7},
    // Metal Rain — a faster wander and a bright ringing filter.
    {{{0.36f, 0.52f, 0.60f, 0.82f, 0.72f, 0.50f}, {0.62f, 0.20f, 0.40f, 0.00f, 0.92f, 0.40f}}, {1, 1, 1, 0}, 7},
    // Almost Forever — length near the edge, three dark taps, not full wet.
    {{{0.58f, 0.78f, 0.36f, 0.10f, 0.86f, 0.15f}, {0.30f, 0.40f, 0.55f, 0.00f, 0.16f, 0.30f}}, {1, 1, 1, 1}, 0},
    // Far Third Tap — Trem parks the third echo a long way out.
    {{{0.34f, 0.56f, 0.50f, 0.86f, 0.90f, 0.50f}, {0.66f, 0.35f, 0.50f, 0.00f, 0.18f, 0.40f}}, {1, 1, 1, 0}, 1},
    // Close Third Tap — the third echo stays tucked in.
    {{{0.30f, 0.40f, 0.46f, 0.12f, 0.96f, 0.50f}, {0.80f, 0.20f, 0.40f, 0.00f, 0.12f, 0.40f}}, {1, 1, 1, 1}, 1},
    // Chorus Cloud — green drift with the swirl wide open.
    {{{0.66f, 0.62f, 0.54f, 0.14f, 0.78f, 0.50f}, {0.46f, 0.95f, 0.85f, 0.00f, 0.18f, 0.35f}}, {1, 1, 1, 0}, 2},
    // Fast Vibrato — pink, tremolo and swirl both up.
    {{{0.32f, 0.44f, 0.50f, 0.78f, 0.94f, 0.50f}, {0.72f, 0.95f, 0.80f, 0.00f, 0.20f, 0.40f}}, {1, 1, 1, 0}, 3},
    // Headphone Wide — pink, stereo in, repeats walking side to side.
    {{{0.50f, 0.58f, 0.66f, 0.22f, 0.92f, 0.50f}, {0.64f, 0.88f, 0.90f, 0.00f, 0.16f, 0.40f}}, {1, 1, 1, 0}, 3},
    // Deep Tremolo — red, the volume pulse almost all the way up.
    {{{0.42f, 0.50f, 0.48f, 0.82f, 0.96f, 0.50f}, {0.70f, 0.30f, 0.50f, 0.00f, 0.12f, 0.40f}}, {1, 1, 1, 1}, 0},
    // Dark Chapel — one echo, filter nearly closed, long and wide.
    {{{0.60f, 0.72f, 0.58f, 0.16f, 0.90f, 0.50f}, {0.16f, 0.75f, 0.80f, 0.00f, 0.20f, 0.40f}}, {1, 1, 1, 0}, 5},
    // Grit Garden — clock in the crushed zone, three short taps.
    {{{0.28f, 0.36f, 0.58f, 0.08f, 0.06f, 0.50f}, {0.58f, 0.25f, 0.45f, 0.00f, 0.35f, 0.40f}}, {1, 1, 1, 1}, 0},
    // Hint of Echo — mostly the guitar, one quiet repeat, loudness stays put.
    {{{0.22f, 0.24f, 0.22f, 0.00f, 0.98f, 0.50f}, {0.84f, 0.10f, 0.30f, 0.00f, 0.08f, 0.40f}}, {1, 2, 1, 1}, 5},
};
}
