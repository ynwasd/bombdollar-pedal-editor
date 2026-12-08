#pragma once
// Drift reverb for the Cold Archive Seed 1.2 edition.
//
// Valley Audio's Dattorro plate (ValleyRackFree, GPL-3.0, Dale Johnson;
// ../Longspan/upstream/src at 86f02e4), the same algorithm the original
// Cold Archive runs, with the dead work removed that Cold Archive never uses.
// Ported from ../ColdArchive/perf/valley-real.inc (VR_LEAN = 1), where every
// removal was checked to leave the output unchanged:
//   * 32-bit delay positions instead of 64-bit; no debug checks.
//   * The zero-length pre-delay is skipped (it passed its input straight through).
//   * The right input is always 0, so its DC blocker (always 0) is skipped.
//   * Input diffusion is always on and the tank never freezes, so the two
//     cross-fades (x*0 + y*1) are skipped.
//   * The input filters' cutoffs are set when they change, not every sample.
//   * Delay memory is sized to what Cold Archive's fixed time scale can reach
//     (about 95 KB in float instead of about 3 MB), taken from a caller-supplied
//     pool so the firmware can put it in fast on-chip SRAM. No heap.
// Real = double reproduces the original output bit for bit (test-native.cpp);
// Real = float is the edition's choice (measured difference about -113 dBFS).
// Parameter math (coefficients, delay times, LFO phase) stays in double, as upstream.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace drift {
using Index = int32_t;

// Cold Archive's Drift uses one fixed time scale (configureDrift); the delay lines only need to reach it.
constexpr double kTimeScale = .01 + 3.99 * .34 * .34;
constexpr double kMaxLfoDepth = 16; // as Cold Archive constructs the plate: Dattorro(rate, 16, 4)

// Bump allocator over the caller's pool. A request that does not fit marks the pool
// as failed and gets a one-sample line; the plate then outputs silence (never reads outside).
template <class Real> struct Store {
    Real* base = nullptr;
    size_t cap = 0, used = 0;
    bool ok = true;
    Real* take(Index n, Index& granted) {
        if(n < 1) n = 1;
        if(!ok || used + size_t(n) > cap) { static Real spare = 0; ok = false; granted = 1; spare = 0; return &spare; }
        Real* p = base + used;
        used += size_t(n);
        std::fill(p, p + n, Real(0));
        granted = n;
        return p;
    }
};

template <typename T> inline T linterp(T a, T b, T f) { return a + f * (b - a); }

class TriSawLFO {
public:
    TriSawLFO(double sampleRate = 44100.0, double frequency = 1.0) {
        phase = 0.0; _output = 0.0; _sampleRate = sampleRate; _step = 0.0; _rising = true;
        setFrequency(frequency); setRevPoint(0.5);
    }
    // The phase accumulator stays double in every build (float would detune the slow modulation).
    double process() {
        if(_step > 1.0) { _step -= 1.0; _rising = true; }
        if(_step >= _revPoint) _rising = false;
        double o;
        if(_rising) o = _step * _riseRate;
        else o = _step * _fallRate - _fallRate;
        _step += _stepSize;
        o *= 2.0;
        o -= 1.0;
        return o;
    }
    void setFrequency(double frequency) { if(frequency == _frequency) return; _frequency = frequency; _stepSize = _frequency / _sampleRate; }
    void setRevPoint(double revPoint) {
        double rp = revPoint;
        if(rp < 0.0001) rp = 0.0001;
        if(rp > 0.999) rp = 0.999;
        _revPoint = rp; _riseRate = 1.0 / rp; _fallRate = -1.0 / (1.0 - rp);
    }
    double phase;
private:
    double _output; double _sampleRate; double _frequency = 0.0; double _revPoint, _riseRate, _fallRate, _step, _stepSize; bool _rising;
};

template <class Real> class OnePoleLPFilter {
public:
    OnePoleLPFilter(double cutoffFreq = 22049.0, double initSampleRate = 44100.0) { setSampleRate(initSampleRate); setCutoffFreq(cutoffFreq); }
    Real process() { _z = _a * input + _z * _b; output = _z; return output; }
    void clear() { input = 0; _z = 0; output = 0; }
    void setSampleRate(double sr) { _sampleRate = sr; _1_sampleRate = 1.0 / sr; _maxCutoffFreq = sr / 2.0 - 1.0; setCutoffFreq(_cutoffFreq); }
    void setCutoffFreq(double cutoffFreq) {
        if(cutoffFreq == _cutoffFreq) return;
        _cutoffFreq = cutoffFreq;
        const double b = expf(-2.0 * M_PI * _cutoffFreq * _1_sampleRate);
        _b = Real(b); _a = Real(1.0 - b);
    }
    Real input = 0, output = 0;
private:
    double _sampleRate = 44100.0, _1_sampleRate = 1.0 / 44100.0, _cutoffFreq = 0.0, _maxCutoffFreq = 22050.0;
    Real _a = 0, _b = 0, _z = 0;
};

template <class Real> class OnePoleHPFilter {
public:
    OnePoleHPFilter(double initCutoffFreq = 10.0, double initSampleRate = 44100.0) { setSampleRate(initSampleRate); setCutoffFreq(initCutoffFreq); clear(); }
    Real process() { _x0 = input; _y0 = _a0 * _x0 + _a1 * _x1 + _b1 * _y1; _y1 = _y0; _x1 = _x0; output = _y0; return _y0; }
    void clear() { input = output = _x0 = _x1 = _y0 = _y1 = 0; }
    void setCutoffFreq(double cutoffFreq) {
        if(cutoffFreq == _cutoffFreq) return;
        _cutoffFreq = cutoffFreq;
        const double b1 = expf(-2.0 * M_PI * _cutoffFreq * _1_sampleRate);
        const double a0 = (1.0 + b1) / 2.0;
        _b1 = Real(b1); _a0 = Real(a0); _a1 = Real(-a0);
    }
    void setSampleRate(double sr) { _sampleRate = sr; _1_sampleRate = 1.0 / sr; _maxCutoffFreq = sr / 2.0 - 1.0; setCutoffFreq(_cutoffFreq); clear(); }
    Real input = 0, output = 0;
private:
    double _sampleRate = 0.0, _1_sampleRate = 0.0, _cutoffFreq = 0.0, _maxCutoffFreq = -1.0;
    Real _y0 = 0, _y1 = 0, _x0 = 0, _x1 = 0, _a0 = 0, _a1 = 0, _b1 = 0;
};

template <class Real> class InterpDelay {
public:
    Real input = 0, output = 0;
    InterpDelay() = default;
    InterpDelay(Store<Real>& s, Index maxLength, Index initDelayTime = 0) { buffer = s.take(maxLength, l); setDelayTime(double(initDelayTime)); }
    void process() {
        buffer[w] = input;
        Index r = w - t;
        if(r < 0) r += l;
        ++w;
        if(w == l) w = 0;
        Index upperR = r - 1;
        if(upperR < 0) upperR += l;
        output = linterp(buffer[r], buffer[upperR], f);
    }
    Real tap(Index i) const {
        Index j = w - i;
        if(j < 0) j += l;
        return buffer[j];
    }
    void setDelayTime(double newDelayTime) {
        if(newDelayTime >= double(l)) newDelayTime = double(l - 1);
        if(newDelayTime < 0) newDelayTime = 0;
        t = static_cast<Index>(newDelayTime);
        f = Real(newDelayTime - static_cast<double>(t));
    }
    void clear() { std::fill(buffer, buffer + l, Real(0)); input = 0; output = 0; }
private:
    Real* buffer = nullptr;
    Index w = 0, t = 0;
    Real f = 0;
    Index l = 0;
};

template <class Real> class AllpassFilter {
public:
    AllpassFilter() { gain = 0; }
    AllpassFilter(Store<Real>& s, Index maxDelay, Index initDelay = 0, double g = 0) : delay(s, maxDelay, initDelay) { clearState(); gain = Real(g); }
    Real process() {
        _inSum = input + delay.output * gain;
        output = delay.output + _inSum * gain * Real(-1);
        delay.input = _inSum;
        delay.process();
        return output;
    }
    void clear() { clearState(); delay.clear(); }
    void setGain(double g) { gain = Real(g); }
    Real input = 0, output = 0;
    InterpDelay<Real> delay;
private:
    void clearState() { input = output = _inSum = 0; }
    Real gain = 0, _inSum = 0;
};

template <class Real> class Tank {
public:
    Tank() = default;
    Tank(Store<Real> pool, double initSampleRate, double initMaxLfoDepth, double initMaxTimeScale) : store(pool), maxTimeScale(initMaxTimeScale) {
        timePadding = initMaxLfoDepth;
        setSampleRate(initSampleRate);
        leftOutDCBlock.setCutoffFreq(20.0); rightOutDCBlock.setCutoffFreq(20.0);
        lfo1.setFrequency(0.10); lfo2.setFrequency(0.150); lfo3.setFrequency(0.120); lfo4.setFrequency(0.180);
        lfo2.phase = 0.25; lfo3.phase = 0.5; lfo4.phase = 0.75;
        lfo1.setRevPoint(0.5); lfo2.setRevPoint(0.5); lfo3.setRevPoint(0.5); lfo4.setRevPoint(0.5);
    }
    void process(Real leftIn, Real* leftOut, Real* rightOut) { // both tank inputs carry the same feed
        leftApf1.delay.setDelayTime(double(Real(lfo1.process()) * lfoExcursion) + scaledLeftApf1Time);
        leftApf2.delay.setDelayTime(double(Real(lfo2.process()) * lfoExcursion) + scaledLeftApf2Time);
        rightApf1.delay.setDelayTime(double(Real(lfo3.process()) * lfoExcursion) + scaledRightApf1Time);
        rightApf2.delay.setDelayTime(double(Real(lfo4.process()) * lfoExcursion) + scaledRightApf2Time);
        const Real decay = decayParam;
        leftSum += leftIn;
        rightSum += leftIn;
        leftApf1.input = leftSum;
        leftDelay1.input = leftApf1.process();
        leftDelay1.process();
        leftHighCutFilter.input = leftDelay1.output;
        leftLowCutFilter.input = leftHighCutFilter.process();
        leftApf2.input = leftLowCutFilter.process() * decay;
        leftDelay2.input = leftApf2.process();
        leftDelay2.process();
        rightApf1.input = rightSum;
        rightDelay1.input = rightApf1.process();
        rightDelay1.process();
        rightHighCutFilter.input = rightDelay1.output;
        rightLowCutFilter.input = rightHighCutFilter.process();
        rightApf2.input = rightLowCutFilter.process() * decay;
        rightDelay2.input = rightApf2.process();
        rightDelay2.process();
        rightSum = leftDelay2.output * decay;
        leftSum = rightDelay2.output * decay;
        leftOutDCBlock.input = leftApf1.output;
        leftOutDCBlock.input += leftDelay1.tap(taps[0]);
        leftOutDCBlock.input += leftDelay1.tap(taps[1]);
        leftOutDCBlock.input -= leftApf2.delay.tap(taps[2]);
        leftOutDCBlock.input += leftDelay2.tap(taps[3]);
        leftOutDCBlock.input -= rightDelay1.tap(taps[4]);
        leftOutDCBlock.input -= rightApf2.delay.tap(taps[5]);
        leftOutDCBlock.input -= rightDelay2.tap(taps[6]);
        rightOutDCBlock.input = rightApf1.output;
        rightOutDCBlock.input += rightDelay1.tap(taps[0]);
        rightOutDCBlock.input += rightDelay1.tap(taps[1]);
        rightOutDCBlock.input -= rightApf2.delay.tap(taps[2]);
        rightOutDCBlock.input += rightDelay2.tap(taps[3]);
        rightOutDCBlock.input -= leftDelay1.tap(taps[4]);
        rightOutDCBlock.input -= leftApf2.delay.tap(taps[5]);
        rightOutDCBlock.input -= leftDelay2.tap(taps[6]);
        *leftOut = leftOutDCBlock.process() * Real(0.5);
        *rightOut = rightOutDCBlock.process() * Real(0.5);
    }
    void setSampleRate(double sr) {
        sampleRate = sr > maxSampleRate ? maxSampleRate : sr;
        sampleRate = sampleRate < 1.f ? 1.f : sampleRate;
        sampleRateScale = sampleRate / 29761.0;
        leftOutDCBlock.setSampleRate(sampleRate); rightOutDCBlock.setSampleRate(sampleRate);
        static const long kOutputTaps[7] = {266, 2974, 1913, 1996, 1990, 187, 1066};
        for(int i = 0; i < 7; ++i) taps[i] = Index(long(double(kOutputTaps[i]) * sampleRateScale));
        setTimeScale(timeScale);
        // The delay lines are laid out afresh (as upstream reallocates them): positions,
        // delay times and all-pass gains restart, exactly as a new upstream line would.
        store.used = 0;
        const Index* T = taps;
        leftApf1 = AllpassFilter<Real>(store, fit(672.0, 0)); leftDelay1 = InterpDelay<Real>(store, fit(4453.0, std::max({T[0], T[1], T[4]})));
        leftApf2 = AllpassFilter<Real>(store, fit(1800.0, std::max(T[2], T[5]))); leftDelay2 = InterpDelay<Real>(store, fit(3720.0, std::max(T[3], T[6])));
        rightApf1 = AllpassFilter<Real>(store, fit(908.0, 0)); rightDelay1 = InterpDelay<Real>(store, fit(4217.0, std::max({T[0], T[1], T[4]})));
        rightApf2 = AllpassFilter<Real>(store, fit(2656.0, std::max(T[2], T[5]))); rightDelay2 = InterpDelay<Real>(store, fit(3163.0, std::max(T[3], T[6])));
        clear();
    }
    void setTimeScale(double ts) {
        timeScale = ts < 0.0001 ? 0.0001 : ts;
        const double s = timeScale * sampleRateScale;
        scaledLeftApf1Time = 672.0 * s; scaledLeftApf2Time = 1800.0 * s; scaledRightApf1Time = 908.0 * s; scaledRightApf2Time = 2656.0 * s;
        leftDelay1.setDelayTime(4453.0 * s); leftDelay2.setDelayTime(3720.0 * s); rightDelay1.setDelayTime(4217.0 * s); rightDelay2.setDelayTime(3163.0 * s);
    }
    void setDecay(double d) { decayParam = Real(d > 1.0 ? 1.0 : (d < 0.0 ? 0.0 : d)); }
    void setModSpeed(double s) { lfo1.setFrequency(0.10 * s); lfo2.setFrequency(0.150 * s); lfo3.setFrequency(0.120 * s); lfo4.setFrequency(0.180 * s); }
    void setModDepth(double d) { lfoExcursion = Real(d * 16.0 * sampleRateScale); }
    void setModShape(double s) { lfo1.setRevPoint(s); lfo2.setRevPoint(s); lfo3.setRevPoint(s); lfo4.setRevPoint(s); }
    void setHighCutFrequency(double f) { leftHighCutFilter.setCutoffFreq(f); rightHighCutFilter.setCutoffFreq(f); }
    void setLowCutFrequency(double f) { leftLowCutFilter.setCutoffFreq(f); rightLowCutFilter.setCutoffFreq(f); }
    void setDiffusion(double diffusion) {
        const double d1 = diffusion / 10.0 * 0.7, d2 = diffusion / 10.0 * 0.7;
        leftApf1.setGain(-d1); leftApf2.setGain(d2); rightApf1.setGain(-d1); rightApf2.setGain(d2);
    }
    void clear() {
        leftApf1.clear(); leftDelay1.clear(); leftHighCutFilter.clear(); leftLowCutFilter.clear(); leftApf2.clear(); leftDelay2.clear();
        rightApf1.clear(); rightDelay1.clear(); rightHighCutFilter.clear(); rightLowCutFilter.clear(); rightApf2.clear(); rightDelay2.clear();
        leftOutDCBlock.clear(); rightOutDCBlock.clear(); leftSum = rightSum = 0;
    }
    bool ok() const { return store.ok; }
    size_t floatsUsed() const { return store.used; }
    // Sized to what is actually read: the longest delay plus the largest modulation swing
    // (mod depth up to timePadding x 16 samples), or the furthest output tap on that line, plus 2.
    static constexpr Index fitLength(double scale, double d, double maxTS, double padding, Index tapNeed) {
        const double x = scale * (d * maxTS + padding * 16.0);
        const long whole = long(x);
        const Index need = Index(double(whole) < x ? whole + 1 : whole) + 2;
        return std::max(need, Index(tapNeed + 2));
    }
private:
    Index fit(double d, Index tapNeed) const { return fitLength(sampleRateScale, d, maxTimeScale, timePadding, tapNeed); }
    Store<Real> store;
    double timePadding = 0, scaledLeftApf1Time = 0, scaledLeftApf2Time = 0, scaledRightApf1Time = 0, scaledRightApf2Time = 0;
    Index taps[7] = {};
    double maxSampleRate = 44100., sampleRate = 44100., sampleRateScale = 44100. / 29761.0, maxTimeScale = 1.0, timeScale = 1.0;
    Real decayParam = 0, lfoExcursion = 0;
    TriSawLFO lfo1, lfo2, lfo3, lfo4;
    Real leftSum = 0, rightSum = 0;
    AllpassFilter<Real> leftApf1; InterpDelay<Real> leftDelay1; OnePoleLPFilter<Real> leftHighCutFilter; OnePoleHPFilter<Real> leftLowCutFilter; AllpassFilter<Real> leftApf2; InterpDelay<Real> leftDelay2;
    AllpassFilter<Real> rightApf1; InterpDelay<Real> rightDelay1; OnePoleLPFilter<Real> rightHighCutFilter; OnePoleHPFilter<Real> rightLowCutFilter; AllpassFilter<Real> rightApf2; InterpDelay<Real> rightDelay2;
    OnePoleHPFilter<Real> leftOutDCBlock, rightOutDCBlock;
};
// Upstream behaviour, kept: the tank's maximum rate stays 44,100, so at 48 kHz it runs
// 44.1 kHz delay times and filter coefficients (the input diffusers run at the host rate).

// Pool size (in samples of Real) for a plate built for `maxRate` with Cold Archive's settings.
constexpr size_t poolSamples(double maxRate) {
    const double inScale = maxRate / 29761.0;
    size_t n = 0;
    for(double d : {141.0, 107.0, 379.0, 277.0}) n += size_t(Index(d * inScale) + 2);
    const double tankRate = maxRate > 44100. ? 44100. : maxRate, s = tankRate / 29761.0;
    const long outTaps[7] = {266, 2974, 1913, 1996, 1990, 187, 1066};
    Index T[7] = {};
    for(int i = 0; i < 7; ++i) T[i] = Index(long(double(outTaps[i]) * s));
    using Tk = Tank<float>;
    const double ts = kTimeScale, pad = kMaxLfoDepth;
    n += size_t(Tk::fitLength(s, 672.0, ts, pad, 0)) + size_t(Tk::fitLength(s, 4453.0, ts, pad, std::max({T[0], T[1], T[4]})));
    n += size_t(Tk::fitLength(s, 1800.0, ts, pad, std::max(T[2], T[5]))) + size_t(Tk::fitLength(s, 3720.0, ts, pad, std::max(T[3], T[6])));
    n += size_t(Tk::fitLength(s, 908.0, ts, pad, 0)) + size_t(Tk::fitLength(s, 4217.0, ts, pad, std::max({T[0], T[1], T[4]})));
    n += size_t(Tk::fitLength(s, 2656.0, ts, pad, std::max(T[2], T[5]))) + size_t(Tk::fitLength(s, 3163.0, ts, pad, std::max(T[3], T[6])));
    return n;
}

// The plate as Cold Archive drives it: left input only, fixed time scale, predelay 0, input diffusion on.
template <class Real> class Plate {
public:
    Plate() = default;
    // Same construction as upstream Dattorro(initMaxSampleRate, 16, maxTimeScale).
    Plate(Real* pool, size_t poolSize, double initMaxSampleRate, double initMaxLfoDepth = kMaxLfoDepth, double initMaxTimeScale = kTimeScale) {
        Store<Real> s; s.base = pool; s.cap = poolSize;
        sampleRate = initMaxSampleRate;
        scaleFactor = sampleRate / 29761.0;
        inputLpf = OnePoleLPFilter<Real>(22000.0);
        inputHpf = OnePoleHPFilter<Real>(0.0);
        inApf1 = AllpassFilter<Real>(s, Index(scale(141)) + 2, Index(scale(141)), 0.75);
        inApf2 = AllpassFilter<Real>(s, Index(scale(107)) + 2, Index(scale(107)), 0.75);
        inApf3 = AllpassFilter<Real>(s, Index(scale(379)) + 2, Index(scale(379)), 0.625);
        inApf4 = AllpassFilter<Real>(s, Index(scale(277)) + 2, Index(scale(277)), 0.625);
        inputOk = s.ok;
        Store<Real> rest; rest.base = s.ok ? pool + s.used : pool; rest.cap = s.ok ? poolSize - s.used : 0;
        tank = Tank<Real>(rest, initMaxSampleRate, initMaxLfoDepth, initMaxTimeScale);
        leftInputDCBlock.setCutoffFreq(20.0);
    }
    bool ok() const { return inputOk && tank.ok(); }
    void process(Real leftInput) {
        if(!ok()) { leftOut = rightOut = 0; return; }
        leftInputDCBlock.input = leftInput;
        inputLpf.input = leftInputDCBlock.process() + Real(0); // the right input (always 0) adds exactly 0
        inputHpf.input = inputLpf.process();
        inputHpf.process();
        inApf1.input = inputHpf.output; // a zero-time pre-delay passes its input straight through
        inApf2.input = inApf1.process();
        inApf3.input = inApf2.process();
        inApf4.input = inApf3.process();
        const Real feed = inApf4.process();
        tank.process(feed, &leftOut, &rightOut);
    }
    void clear() {
        if(!ok()) return;
        leftInputDCBlock.clear(); inputLpf.clear(); inputHpf.clear();
        inApf1.clear(); inApf2.clear(); inApf3.clear(); inApf4.clear(); tank.clear();
    }
    void setTimeScale(double ts) { tank.setTimeScale(ts < 0.0001 ? 0.0001 : ts); }
    void setPreDelay(double) {} // always 0 in Cold Archive
    void setSampleRate(double sr) {
        if(!ok()) return;
        sampleRate = sr; tank.setSampleRate(sr); scaleFactor = sr / 29761.0;
        inApf1.delay.setDelayTime(scale(141)); inApf2.delay.setDelayTime(scale(107)); inApf3.delay.setDelayTime(scale(379)); inApf4.delay.setDelayTime(scale(277));
        leftInputDCBlock.setSampleRate(sr); inputLpf.setSampleRate(sr); inputHpf.setSampleRate(sr);
        inputLpf.setCutoffFreq(inputHighCut); inputHpf.setCutoffFreq(inputLowCut);
        clear();
    }
    void setInputFilterLowCutoffPitch(double p) { inputLowCut = 440.0 * std::pow(2.0, p - 5.0); inputHpf.setCutoffFreq(inputLowCut); inputLpf.setCutoffFreq(inputHighCut); }
    void setInputFilterHighCutoffPitch(double p) { inputHighCut = 440.0 * std::pow(2.0, p - 5.0); inputLpf.setCutoffFreq(inputHighCut); inputHpf.setCutoffFreq(inputLowCut); }
    void enableInputDiffusion(bool) {} // always on in Cold Archive
    void setDecay(double d) { tank.setDecay(d); }
    void setTankDiffusion(double d) { tank.setDiffusion(d); }
    void setTankFilterHighCutFrequency(double p) { tank.setHighCutFrequency(440.0 * std::pow(2.0, p - 5.0)); }
    void setTankFilterLowCutFrequency(double p) { tank.setLowCutFrequency(440.0 * std::pow(2.0, p - 5.0)); }
    void setTankModSpeed(double s) { tank.setModSpeed(s); }
    void setTankModDepth(double d) { tank.setModDepth(d); }
    void setTankModShape(double s) { tank.setModShape(s); }
    Real getLeftOutput() const { return leftOut; }
    Real getRightOutput() const { return rightOut; }
private:
    double scale(double d) const { return d * scaleFactor; }
    double sampleRate = 44100, scaleFactor = 44100 / 29761.0, inputLowCut = 0, inputHighCut = 10000;
    Real rightOut = 0, leftOut = 0;
    bool inputOk = false;
    OnePoleHPFilter<Real> leftInputDCBlock;
    OnePoleLPFilter<Real> inputLpf;
    OnePoleHPFilter<Real> inputHpf;
    AllpassFilter<Real> inApf1, inApf2, inApf3, inApf4;
    Tank<Real> tank;
};
} // namespace drift
