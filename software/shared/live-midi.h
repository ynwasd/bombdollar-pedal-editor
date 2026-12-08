#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace fb {

// BombDollar Hothouse Live Companion Protocol (v1)
// Uses standard 3-byte Channel Voice MIDI CC on Channel 16 (0xBF cc val) and Program Change (0xCF pc)
// so it works reliably on Daisy Seed USB MIDI (avoiding libDaisy's SysEx splitter), macOS Chrome,
// Android Chrome, iOS/iPadOS MIDIWeb Browser, native CoreMIDI apps, and DAWs without SysEx permissions.
namespace livemidi {

constexpr uint8_t kProtocolVersion = 1;
constexpr uint8_t kChannel         = 15; // MIDI Channel 16 (0-indexed)
constexpr uint8_t kStatusCC        = 0xB0 | kChannel; // 0xBF
constexpr uint8_t kStatusPC        = 0xC0 | kChannel; // 0xCF

// Telemetry & control CC map (Channel 16)
constexpr uint8_t kCcSlot            = 0;   // 0..26 active effect slot (or standalone ID)
constexpr uint8_t kCcPage            = 1;   // 0=Up·Main, 1=Center·Shape, 2=Down·Presets
constexpr uint8_t kCcPreset          = 2;   // 0..126 preset index, 127=custom/edited
constexpr uint8_t kCcFlags           = 3;   // bit0=engaged, bit1=leftLED, bit2=rightLED, bit3=hold/freeze, bit4=picker
constexpr uint8_t kCcCpuPct          = 4;   // 0..100 CPU load %
constexpr uint8_t kCcPickedMask      = 5;   // bits 0..5 = knob 1..6 caught/picked on active page
constexpr uint8_t kCcPickerCandidate = 6;   // 0..26 candidate slot while holding both footswitches
constexpr uint8_t kCcPhysKnobBase    = 10;  // CC 10..15: live hardware knob 1..6 positions (0..127)
constexpr uint8_t kCcParamBase       = 20;  // CC 20..37: 18 active sound params (Page0 0..5, Page1 6..11, Page2 12..17)
constexpr uint8_t kCcSwitchBase      = 40;  // CC 40..45: 6 toggle switches (0..2)
constexpr uint8_t kCcBpmLow          = 46;  // BPM & 0x7F (0 = none)
constexpr uint8_t kCcBpmHigh         = 47;  // (BPM >> 7) & 0x03
constexpr uint8_t kCcFootLeft        = 48;  // Host -> Pedal: >=64 pressed, <64 released
constexpr uint8_t kCcFootRight       = 49;  // Host -> Pedal: >=64 pressed, <64 released
constexpr uint8_t kCcDeepIndex       = 50;  // Host -> Pedal: which deep setting (0..126)
constexpr uint8_t kCcDeepValue       = 51;  // Host -> Pedal: that setting, scaled 0..127
constexpr uint8_t kCcEnterBootloader = 117; // Host -> Pedal: 127 = reboot into Daisy DFU bootloader (hands-free flashing; <120 so libDaisy parses as ControlChange)
constexpr uint8_t kCcRequestSync     = 118; // Host -> Pedal: 1 = send full state snapshot
constexpr uint8_t kCcHeartbeat       = 119; // Pedal -> Host: kProtocolVersion

constexpr uint8_t kFlagEngaged = 1u << 0;
constexpr uint8_t kFlagLeftLed = 1u << 1;
constexpr uint8_t kFlagRightLed = 1u << 2;
constexpr uint8_t kFlagHold    = 1u << 3;
constexpr uint8_t kFlagPicker  = 1u << 4;

// Compact wire-ready state snapshot for any Hothouse effect or bundle slot.
struct LiveState {
    uint8_t slot = 0;
    uint8_t page = 0;
    uint8_t preset = 0; // 127 = custom/edited
    uint8_t flags = kFlagEngaged;
    uint8_t cpuPct = 0;
    uint8_t pickedMask = 0;
    uint8_t pickerCandidate = 0;
    uint8_t physKnobs[6]{};
    uint8_t params[18]{};
    uint8_t switches[6]{};
    uint16_t bpm = 0;
};

inline uint8_t toMidi7(float v) {
    if (!std::isfinite(v)) return 0;
    const float c = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    const int n = int(std::lround(c * 127.0f));
    return uint8_t(n < 0 ? 0 : (n > 127 ? 127 : n));
}

inline float fromMidi7(uint8_t v) {
    return float(v > 127 ? 127 : v) / 127.0f;
}

// Lock-free single-producer (audio callback) / single-consumer (main loop) snapshot via seqlock.
struct LiveMailbox {
    std::atomic<uint32_t> seq{0};
    LiveState state{};

    void publish(const LiveState& s) {
        const uint32_t v = seq.load(std::memory_order_relaxed);
        seq.store(v + 1, std::memory_order_release); // odd = write in progress
        state = s;
        seq.store(v + 2, std::memory_order_release); // even = stable
    }

    bool read(LiveState& out) const {
        for (int tries = 0; tries < 4; ++tries) {
            const uint32_t a = seq.load(std::memory_order_acquire);
            if (a & 1u) continue;
            const LiveState copy = state;
            const uint32_t b = seq.load(std::memory_order_acquire);
            if (a == b) {
                out = copy;
                return true;
            }
        }
        return false;
    }
};

// Remote commands sent from Phone / iPad / Mac back to the pedal.
enum class RemoteOp : uint8_t {
    None = 0,
    RequestSync,
    SelectSlot,
    RecallPreset,
    SetEngaged,
    SetParam,
    SetSwitch,
    SetFootswitch,
    SetDeepIndex,
    SetDeepValue,
    EnterBootloader,
};

struct RemoteCommand {
    RemoteOp op = RemoteOp::None;
    uint8_t index = 0; // param/switch index or slot/preset
    uint8_t value = 0; // 0..127
};

// Single-entry atomic command queue (main loop -> audio thread) for instant remote preset/param updates.
struct RemoteQueue {
    static constexpr size_t kCap = 64;
    RemoteCommand ring[kCap]{};
    std::atomic<uint32_t> head{0};
    std::atomic<uint32_t> tail{0};

    bool push(RemoteCommand cmd) {
        const uint32_t h = head.load(std::memory_order_relaxed);
        const uint32_t next = (h + 1) % kCap;
        if (next == tail.load(std::memory_order_acquire)) return false;
        ring[h] = cmd;
        head.store(next, std::memory_order_release);
        return true;
    }

    bool pop(RemoteCommand& out) {
        const uint32_t t = tail.load(std::memory_order_relaxed);
        if (t == head.load(std::memory_order_acquire)) return false;
        out = ring[t];
        tail.store((t + 1) % kCap, std::memory_order_release);
        return true;
    }
};

inline RemoteCommand parseIncomingMidi(uint8_t status, uint8_t data0, uint8_t data1) {
    const uint8_t type = status & 0xF0;
    const uint8_t ch = status & 0x0F;
    // Accept Program Change on Channel 1 or Channel 16 for easy preset recall from any controller
    if (type == 0xC0 && (ch == 0 || ch == kChannel)) {
        return {RemoteOp::RecallPreset, uint8_t(data0 & 0x7F), 0};
    }
    if (type != 0xB0 || ch != kChannel) return {};

    const uint8_t cc = data0 & 0x7F;
    const uint8_t val = data1 & 0x7F;
    if (cc == kCcRequestSync && val > 0) return {RemoteOp::RequestSync, 0, val};
    if (cc == kCcSlot)                   return {RemoteOp::SelectSlot, val, 0};
    if (cc == kCcPreset && val < 127)    return {RemoteOp::RecallPreset, val, 0};
    if (cc == kCcFlags)                  return {RemoteOp::SetEngaged, 0, uint8_t(val >= 64 ? 1 : 0)};
    if (cc >= kCcParamBase && cc < kCcParamBase + 18) {
        return {RemoteOp::SetParam, uint8_t(cc - kCcParamBase), val};
    }
    if (cc >= kCcSwitchBase && cc < kCcSwitchBase + 6) {
        return {RemoteOp::SetSwitch, uint8_t(cc - kCcSwitchBase), uint8_t(val > 2 ? 2 : val)};
    }
    if (cc == kCcFootLeft || cc == kCcFootRight) {
        return {RemoteOp::SetFootswitch, uint8_t(cc - kCcFootLeft), uint8_t(val >= 64 ? 1 : 0)};
    }
    if (cc == kCcDeepIndex) return {RemoteOp::SetDeepIndex, 0, val};
    if (cc == kCcDeepValue) return {RemoteOp::SetDeepValue, 0, val};
    if (cc == kCcEnterBootloader && val == 127) return {RemoteOp::EnterBootloader, 0, val};
    return {};
}

// Delta-encoded MIDI CC transmitter. Emits only changed values; supports forced full sync & heartbeat.
// Remembers when a phone/desktop editor last sent anything. Open editors send
// CC 118 = 0 ("still here") every 2 s, so silence for windowMs means no app is open.
struct HostPresence {
    bool heard = false;
    uint32_t lastMs = 0;
    void note(uint32_t nowMs) { heard = true; lastMs = nowMs; }
    bool active(uint32_t nowMs, uint32_t windowMs = 5000) const {
        return heard && (nowMs - lastMs) < windowMs;
    }
};

class TelemetrySender {
public:
    void reset() {
        hasSent_ = false;
        syncPending_ = true;
        heartbeatMs_ = 0;
    }

    void requestFullSync() {
        syncPending_ = true;
    }

    template <typename EmitFn>
    void emit(const LiveState& s, uint32_t nowMs, EmitFn&& sendCC) {
        const bool force = syncPending_ || !hasSent_;
        auto emitIf = [&](uint8_t cc, uint8_t curr, uint8_t& prev) {
            if (force || curr != prev) {
                sendCC(kStatusCC, cc, curr & 0x7F);
                prev = curr;
            }
        };

        emitIf(kCcSlot,            s.slot,            last_.slot);
        emitIf(kCcPage,            s.page,            last_.page);
        emitIf(kCcPreset,          s.preset,          last_.preset);
        emitIf(kCcFlags,           s.flags,           last_.flags);
        emitIf(kCcPickedMask,      s.pickedMask,      last_.pickedMask);
        emitIf(kCcPickerCandidate, s.pickerCandidate, last_.pickerCandidate);

        // Quantize CPU to 2% steps so minor jitter does not spam USB
        const uint8_t qCpu = uint8_t((s.cpuPct > 100 ? 100 : s.cpuPct) & ~1u);
        emitIf(kCcCpuPct, qCpu, last_.cpuPct);

        for (uint8_t i = 0; i < 6; ++i) {
            emitIf(uint8_t(kCcPhysKnobBase + i), s.physKnobs[i], last_.physKnobs[i]);
        }
        for (uint8_t i = 0; i < 18; ++i) {
            emitIf(uint8_t(kCcParamBase + i), s.params[i], last_.params[i]);
        }
        for (uint8_t i = 0; i < 6; ++i) {
            emitIf(uint8_t(kCcSwitchBase + i), s.switches[i], last_.switches[i]);
        }

        const uint8_t bpmLo = uint8_t(s.bpm & 0x7F);
        const uint8_t bpmHi = uint8_t((s.bpm >> 7) & 0x03);
        uint8_t prevLo = uint8_t(last_.bpm & 0x7F);
        uint8_t prevHi = uint8_t((last_.bpm >> 7) & 0x03);
        if (force || bpmLo != prevLo || bpmHi != prevHi) {
            sendCC(kStatusCC, kCcBpmLow, bpmLo);
            sendCC(kStatusCC, kCcBpmHigh, bpmHi);
            last_.bpm = s.bpm;
        }

        if (force || (nowMs - heartbeatMs_) >= 1000u) {
            sendCC(kStatusCC, kCcHeartbeat, kProtocolVersion);
            heartbeatMs_ = nowMs;
        }

        hasSent_ = true;
        syncPending_ = false;
    }

private:
    LiveState last_{};
    bool hasSent_ = false;
    bool syncPending_ = true;
    uint32_t heartbeatMs_ = 0;
};

// ============================================================================
// C++17 Introspection Helpers for all 26 Hothouse Controls structs
// ============================================================================
namespace detail {

template <typename T, typename = void> struct HasSoundKnobs : std::false_type {};
template <typename T> struct HasSoundKnobs<T, std::void_t<decltype(std::declval<const T&>().sound.knobs[0][0])>> : std::true_type {};

template <typename T, typename = void> struct HasDirectKnobs : std::false_type {};
template <typename T> struct HasDirectKnobs<T, std::void_t<decltype(std::declval<const T&>().knobs[0][0])>> : std::true_type {};

template <typename T, typename = void> struct HasSoundMainShape : std::false_type {};
template <typename T> struct HasSoundMainShape<T, std::void_t<decltype(std::declval<const T&>().sound.main[0]), decltype(std::declval<const T&>().sound.shape[0])>> : std::true_type {};

template <typename T, typename = void> struct HasSoundSwitches : std::false_type {};
template <typename T> struct HasSoundSwitches<T, std::void_t<decltype(std::declval<const T&>().sound.switches[0])>> : std::true_type {};

template <typename T, typename = void> struct HasDirectSwitches : std::false_type {};
template <typename T> struct HasDirectSwitches<T, std::void_t<decltype(std::declval<const T&>().switches[0])>> : std::true_type {};

template <typename T, typename = void> struct HasPicked : std::false_type {};
template <typename T> struct HasPicked<T, std::void_t<decltype(std::declval<const T&>().picked[0])>> : std::true_type {};

template <typename T, typename = void> struct HasEngaged : std::false_type {};
template <typename T> struct HasEngaged<T, std::void_t<decltype(std::declval<const T&>().engaged)>> : std::true_type {};

template <typename T, typename = void> struct HasFreeze : std::false_type {};
template <typename T> struct HasFreeze<T, std::void_t<decltype(std::declval<const T&>().freeze)>> : std::true_type {};

template <typename T, typename = void> struct HasHoldActive : std::false_type {};
template <typename T> struct HasHoldActive<T, std::void_t<decltype(std::declval<const T&>().holdActive)>> : std::true_type {};

template <typename T, typename = void> struct HasHold : std::false_type {};
template <typename T> struct HasHold<T, std::void_t<decltype(std::declval<const T&>().hold)>> : std::true_type {};

template <typename T, typename = void> struct HasTapTempo : std::false_type {};
template <typename T> struct HasTapTempo<T, std::void_t<decltype(std::declval<const T&>().hasTapTempo), decltype(std::declval<const T&>().tapSeconds)>> : std::true_type {};

template <typename T, typename = void> struct HasRecall : std::false_type {};
template <typename T> struct HasRecall<T, std::void_t<decltype(std::declval<T&>().recall(0))>> : std::true_type {};

template <typename T, typename = void> struct HasPresetField : std::false_type {};
template <typename T> struct HasPresetField<T, std::void_t<decltype(std::declval<const T&>().preset)>> : std::true_type {};

template <typename T, typename = void> struct HasPageField : std::false_type {};
template <typename T> struct HasPageField<T, std::void_t<decltype(std::declval<const T&>().page)>> : std::true_type {};

template <typename Arr>
constexpr size_t arrayLen(const Arr&) {
    return sizeof(Arr) / sizeof(std::declval<Arr>()[0]);
}

} // namespace detail

#if defined(__GNUC__)
#define FB_LIVEMIDI_NOINLINE __attribute__((noinline))
#else
#define FB_LIVEMIDI_NOINLINE
#endif

inline FB_LIVEMIDI_NOINLINE void copyLiveKnobsAndSwitches(
    LiveState& out,
    const float* k0, const float* k1, const float* k2,
    const int* sw, size_t swCount)
{
    const float* banks[3] = {k0, k1 ? k1 : k0, k2 ? k2 : k0};
    for (int b = 0; b < 3; ++b) {
        if (!banks[b]) continue;
        for (int k = 0; k < 6; ++k) out.params[b * 6 + k] = toMidi7(banks[b][k]);
    }
    auto clampSw = [](int v) -> uint8_t { return uint8_t(v < 0 ? 0 : (v > 2 ? 2 : v)); };
    if (sw && swCount >= 6) {
        for (int i = 0; i < 6; ++i) out.switches[i] = clampSw(sw[i]);
    } else if (sw && swCount >= 4) {
        out.switches[0] = out.switches[2] = out.switches[4] = clampSw(sw[0]);
        out.switches[1] = clampSw(sw[1]);
        out.switches[3] = clampSw(sw[2]);
        out.switches[5] = clampSw(sw[3]);
    }
}

inline FB_LIVEMIDI_NOINLINE void applyRemoteKnobOrSwitch(
    const RemoteCommand& cmd,
    float* k0, float* k1, float* k2,
    bool* picked, int* sw, size_t swCount, int* preset)
{
    if (cmd.op == RemoteOp::SetParam && cmd.index < 18) {
        const size_t bank = cmd.index / 6;
        const size_t k    = cmd.index % 6;
        if (picked) picked[k] = false;
        float* target = (bank == 0) ? k0 : (bank == 1 ? k1 : k2);
        if (target) {
            target[k] = fromMidi7(cmd.value);
            if (preset) *preset = -1;
        }
    } else if (cmd.op == RemoteOp::SetSwitch && cmd.index < 6 && sw) {
        const int v = cmd.value > 2 ? 2 : int(cmd.value);
        if (swCount >= 6) {
            sw[cmd.index] = v;
        } else if (swCount >= 4) {
            if (cmd.index == 0 || cmd.index == 2 || cmd.index == 4) sw[0] = v;
            else if (cmd.index == 1) sw[1] = v;
            else if (cmd.index == 3) sw[2] = v;
            else if (cmd.index == 5) sw[3] = v;
        }
        if (preset) *preset = -1;
    }
}

template <typename Ctrl>
void readControlsLive(const Ctrl& c, LiveState& out) {
    if constexpr (detail::HasPageField<Ctrl>::value) {
        const int pg = c.page < 0 ? 0 : (c.page > 2 ? 2 : c.page);
        out.page = uint8_t(pg);
    }
    if constexpr (detail::HasPresetField<Ctrl>::value) {
        out.preset = (c.preset >= 0 && c.preset < 127) ? uint8_t(c.preset) : 127;
    } else {
        out.preset = 127;
    }

    bool eng = true;
    if constexpr (detail::HasEngaged<Ctrl>::value) eng = c.engaged;
    if (eng) out.flags |= kFlagEngaged;
    else     out.flags &= uint8_t(~kFlagEngaged);

    bool hold = false;
    if constexpr (detail::HasFreeze<Ctrl>::value)     hold = hold || c.freeze;
    if constexpr (detail::HasHoldActive<Ctrl>::value) hold = hold || c.holdActive;
    if constexpr (detail::HasHold<Ctrl>::value)       hold = hold || c.hold;
    if (hold) out.flags |= kFlagHold;
    else      out.flags &= uint8_t(~kFlagHold);

    uint8_t mask = 0;
    if constexpr (detail::HasPicked<Ctrl>::value) {
        for (int i = 0; i < 6; ++i) {
            if (c.picked[i]) mask |= uint8_t(1u << i);
        }
    }
    out.pickedMask = mask;

    const float *k0 = nullptr, *k1 = nullptr, *k2 = nullptr;
    if constexpr (detail::HasSoundKnobs<Ctrl>::value) {
        constexpr size_t banks = sizeof(c.sound.knobs) / sizeof(c.sound.knobs[0]);
        k0 = c.sound.knobs[0];
        k1 = banks > 1 ? c.sound.knobs[1] : k0;
        k2 = banks > 2 ? c.sound.knobs[2] : k0;
    } else if constexpr (detail::HasDirectKnobs<Ctrl>::value) {
        constexpr size_t banks = sizeof(c.knobs) / sizeof(c.knobs[0]);
        k0 = c.knobs[0];
        k1 = banks > 1 ? c.knobs[1] : k0;
        k2 = banks > 2 ? c.knobs[2] : k0;
    } else if constexpr (detail::HasSoundMainShape<Ctrl>::value) {
        k0 = c.sound.main;
        k1 = c.sound.shape;
        k2 = c.sound.main;
    }

    const int* sw = nullptr;
    size_t swCount = 0;
    if constexpr (detail::HasSoundSwitches<Ctrl>::value) {
        sw = c.sound.switches;
        swCount = sizeof(c.sound.switches) / sizeof(c.sound.switches[0]);
    } else if constexpr (detail::HasDirectSwitches<Ctrl>::value) {
        sw = c.switches;
        swCount = sizeof(c.switches) / sizeof(c.switches[0]);
    }
    copyLiveKnobsAndSwitches(out, k0, k1, k2, sw, swCount);

    if constexpr (detail::HasTapTempo<Ctrl>::value) {
        if (c.hasTapTempo && c.tapSeconds > 0.05f) {
            const int b = int(std::lround(60.0f / c.tapSeconds));
            out.bpm = uint16_t(b < 0 ? 0 : (b > 511 ? 511 : b));
        } else {
            out.bpm = 0;
        }
    }
}

// Guards physical knobs when the phone/iPad edits a parameter remotely so a stationary
// physical knob never fights or snaps back the phone's value. Releases automatically as
// soon as the musician physically twists that knob by >= 3%.
struct RemoteKnobGuard {
    bool held[6]{};
    float anchor[6]{};

    void reset() {
        for (int i = 0; i < 6; ++i) { held[i] = false; anchor[i] = 0.0f; }
    }

    void holdKnob(int k, float currentPhys) {
        if (k >= 0 && k < 6) {
            held[k] = true;
            anchor[k] = currentPhys;
        }
    }

    void holdAll(const float currentPhys[6]) {
        for (int i = 0; i < 6; ++i) {
            held[i] = true;
            anchor[i] = currentPhys[i];
        }
    }

    void filter(float knobs[6]) {
        for (int i = 0; i < 6; ++i) {
            if (!held[i]) continue;
            if (std::fabs(knobs[i] - anchor[i]) >= 0.03f) {
                held[i] = false;
            } else {
                knobs[i] = anchor[i];
            }
        }
    }
};

template <typename Ctrl>
void applyControlsRemote(Ctrl& c, const RemoteCommand& cmd) {
    if (cmd.op == RemoteOp::RecallPreset) {
        if constexpr (detail::HasRecall<Ctrl>::value) {
            c.recall(int(cmd.index));
        }
        return;
    }
    if (cmd.op == RemoteOp::SetEngaged) {
        if constexpr (detail::HasEngaged<Ctrl>::value) {
            c.engaged = (cmd.value != 0);
        }
        return;
    }

    float *k0 = nullptr, *k1 = nullptr, *k2 = nullptr;
    if constexpr (detail::HasSoundKnobs<Ctrl>::value) {
        constexpr size_t banks = sizeof(c.sound.knobs) / sizeof(c.sound.knobs[0]);
        k0 = c.sound.knobs[0];
        k1 = banks > 1 ? c.sound.knobs[1] : nullptr;
        k2 = banks > 2 ? c.sound.knobs[2] : nullptr;
    } else if constexpr (detail::HasDirectKnobs<Ctrl>::value) {
        constexpr size_t banks = sizeof(c.knobs) / sizeof(c.knobs[0]);
        k0 = c.knobs[0];
        k1 = banks > 1 ? c.knobs[1] : nullptr;
        k2 = banks > 2 ? c.knobs[2] : nullptr;
    } else if constexpr (detail::HasSoundMainShape<Ctrl>::value) {
        k0 = c.sound.main;
        k1 = c.sound.shape;
    }

    bool* picked = nullptr;
    if constexpr (detail::HasPicked<Ctrl>::value) picked = c.picked;

    int* sw = nullptr;
    size_t swCount = 0;
    if constexpr (detail::HasSoundSwitches<Ctrl>::value) {
        sw = c.sound.switches;
        swCount = sizeof(c.sound.switches) / sizeof(c.sound.switches[0]);
    } else if constexpr (detail::HasDirectSwitches<Ctrl>::value) {
        sw = c.switches;
        swCount = sizeof(c.switches) / sizeof(c.switches[0]);
    }

    int* presetPtr = nullptr;
    if constexpr (detail::HasPresetField<Ctrl>::value) presetPtr = &c.preset;

    applyRemoteKnobOrSwitch(cmd, k0, k1, k2, picked, sw, swCount, presetPtr);
}

} // namespace livemidi
} // namespace fb
