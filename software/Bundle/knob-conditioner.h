#pragma once
// Knob conditioning for the bundle (Steve's approval, October 11, 2026).
// Pure C++: the board adapter (board-adapter.h) runs it on every physical knob
// reading (and the FunBox expression input) before any effect sees it, and the
// host tests run the same code (test-knobs.cpp).
//
// Why: libDaisy's AnalogControl is set up with its default 2 ms slew at the
// 1 kHz control rate, which works out to a smoothing coefficient of 1.0, so
// every ADC flicker reaches the effects (FaultGarden and GhostReelGuarded
// diagnosis reports). Ghost Reel turns a tiny Time flicker into gritty repeats.
//
// What, per knob, once per 48-sample block (1 ms):
//  1. A one-pole smoother, 20 ms time constant. White ADC noise drops about
//     6x (standard deviation x0.16): +/-1.4% uniform noise (sd 0.81%) leaves a
//     wobble of sd 0.13%. A turn lags by about 20 ms, under what a hand feels
//     (10 ms would leave sd 0.18%; 30 ms adds lag for little gain).
//  2. A dead band around a band centre: the centre moves only when the
//     smoothed reading leaves the band, and then only by what it left by, so a
//     turning knob moves the output continuously, never in steps. A settled
//     knob has a +/-1% band (about 8 times the remaining wobble): noise never
//     moves it, a turn starts after 1% of travel. While turning the band is
//     +/-0.3%, so reversing a turn costs only 0.6% of travel (a slow turn
//     backwards keeps being followed, e.g. by the Longspan edition's controls).
//  3. Settling: once the smoothed reading has stayed within +/-0.5% for 250 ms,
//     the knob counts as settled: the band is re-centred on the reading's
//     average over those 250 ms and widened to +/-1%, WITHOUT changing the
//     output. (A band left with the reading at its edge, as after every turn,
//     would otherwise creep on rare noise peaks forever.) Result: a still knob
//     reads exactly constant (test-knobs: uniform noise up to +/-2%, 30
//     minutes, no change; at +/-2.5% it moves now and then, by about 0.1%).
//     The small offset re-centring leaves between output and band (about 1%
//     at most) is taken back over the next 5% of a turn.
//  4. The band range [3%, 97%] is stretched to 0..1 (x1.064), so the end stops
//     read exactly 0 and 1 even with the offset of step 3 and a pot whose noisy
//     reading stops a little inside the rail.
// The first reading starts the output on the same stretched law (step 4); the
// knob then settles like any other (step 3), within about 0.3 s of power-up.
//
// Thresholds elsewhere stay consistent: the 4-second picker gesture and the
// pickup light count a knob as turning after a 3% change of this output (the
// same value effects see); the settled dead band (1%) is a third of that, so
// noise never counts and any real turn of about 4-5% does.
#include <cmath>

namespace bundle {

class KnobConditioner {
public:
    static constexpr int kChannels = 7;             // six knobs + expression
    static constexpr float smoothSeconds = .02f;    // one-pole time constant
    static constexpr float deadBand = .01f;         // half-width of the band, settled knob
    static constexpr float moveBand = .003f;        // half-width of the band while turning
    static constexpr float settleBand = .005f;      // "still": within +/- this ...
    static constexpr float settleSeconds = .25f;    // ... for this long
    static constexpr float catchUp = .05f;          // offset taken back over this much travel
    static constexpr float low = .03f, high = .97f; // band range stretched to 0..1
    // updatesPerSecond: how often process() runs per channel (blocks per second).
    explicit KnobConditioner(float updatesPerSecond = 1000.f)
    : coefficient_(1.f - std::exp(-1.f / (smoothSeconds * updatesPerSecond))),
      settleUpdates_(int(settleSeconds * updatesPerSecond + .5f)) {}

    // One new raw reading (0..1) of channel i; returns the conditioned value.
    float process(int i, float raw) {
        Channel& c = channel_[i];
        if(!(raw >= 0.f)) raw = 0.f; // also catches NaN
        if(raw > 1.f) raw = 1.f;
        if(!c.started) {
            c = Channel{};
            c.started = true; // not settled yet: it settles on its average reading (step 3)
            c.smooth = c.centre = c.anchor = raw;
            c.out = map(raw);
        } else c.smooth += coefficient_ * (raw - c.smooth);
        // 2. Dead band: the centre follows a reading that leaves the band (1% for
        //    a settled knob, 0.3% once it is turning).
        const float band = c.centred ? deadBand : moveBand;
        float moved = 0;
        if(c.smooth > c.centre + band) moved = c.smooth - band - c.centre;
        else if(c.smooth < c.centre - band) moved = c.smooth + band - c.centre;
        if(moved != 0) {
            if(c.centred) { // a settled knob starts turning: narrow band, output continues smoothly
                c.centred = false; c.anchor = c.smooth; c.still = 0; c.sum = 0;
                c.centre = c.smooth - (moved > 0 ? moveBand : -moveBand);
            } else c.centre += moved;
            const float next = c.out + moved / (high - low);
            const float k = std::fabs(moved) < catchUp ? std::fabs(moved) / catchUp : 1.f;
            c.out = next + (map(c.centre) - next) * k;
        }
        // 3. Settling: re-centre the band on a still reading; the output stays.
        if(!c.centred) {
            if(std::fabs(c.smooth - c.anchor) > settleBand) { c.anchor = c.smooth; c.still = 0; c.sum = 0; }
            else {
                c.sum += c.smooth;
                if(++c.still >= settleUpdates_) { c.centre = c.sum / float(c.still); c.centred = true; } // centre on the average, not one noisy reading
            }
        }
        return c.out < 0.f ? 0.f : (c.out > 1.f ? 1.f : c.out);
    }
    // Forget a channel's history: its next reading starts it afresh.
    void reset(int i) { channel_[i] = Channel{}; }

private:
    static float map(float centre) { return (centre - low) / (high - low); }
    struct Channel { float smooth = 0, centre = 0, anchor = 0, out = 0, sum = 0; int still = 0; bool started = false, centred = false; };
    float coefficient_;
    int settleUpdates_;
    Channel channel_[kChannels];
};

} // namespace bundle
