// SPDX-FileCopyrightText: 2026 Steve Barry / BombDollar
// SPDX-License-Identifier: GPL-3.0-only

#include <atomic>
#include <cstring>
#include "../HothouseBloom/board.h"
#include "../Bundle/knob-conditioner.h"
#include "../Bundle/store.h"
#include "../shared/live-midi-daisy.h"
#include "picker.h"
#include "slots.h"
#include "voice.h"

namespace {

HothouseBoard hw;
bundle::KnobConditioner knobCond{1000.f}; // 48-sample blocks at 48 kHz
hhbundle::Picker picker;
hhbundle::voice::Voice voice;
hhbundle::voice::Pack voicePack;
fb::livemidi::DaisyUsbBridge usbMidi;
fb::livemidi::LiveMailbox liveBox;
fb::livemidi::RemoteQueue remoteQueue;
fb::livemidi::RemoteKnobGuard knobGuard;
bool remoteFoot[2]{};

alignas(16) uint8_t DSY_SDRAM_BSS sharedSdram[hhbundle::kSharedSdramBytes];
alignas(16) uint8_t DSY_SDRAM_BSS voiceSdram[hhbundle::voice::kMaxPackBytes];
alignas(16) uint8_t __attribute__((section(".heap"))) slotArena[hhbundle::kSlotArenaBytes];

hhbundle::Slot* activeSlot = nullptr;
int activeIndex = 0;

// Cross-thread switch request: audio callback or USB MIDI asks main loop to rebuild slot & save to QSPI.
std::atomic<int> pendingLoad{-1};
std::atomic<bool> switching{false};
// Names are spoken only for footswitch steps with no editor app open (the app shows the name).
std::atomic<bool> appConnected{false};

// QSPI wrapper for bundle::SelectionStore (reuses proven 0x7FE000 append-only store).
struct SeedQspiFlash {
    bool read(uint32_t offset, void* dst, size_t n) {
        if (offset + n > bundle::kForbiddenStart) return false;
        const auto* base = static_cast<const uint8_t*>(hw.seed.qspi.GetData(offset));
        std::memcpy(dst, base, n);
        return true;
    }
    bool write(uint32_t offset, const void* src, size_t n) {
        if (offset + n > bundle::kForbiddenStart) return false;
        return hw.seed.qspi.Write(offset, n, const_cast<uint8_t*>(static_cast<const uint8_t*>(src)))
               == daisy::QSPIHandle::Result::OK;
    }
    bool eraseSector(uint32_t offset) {
        if (offset + bundle::kStoreBytes > bundle::kForbiddenStart) return false;
        return hw.seed.qspi.EraseSector(offset) == daisy::QSPIHandle::Result::OK;
    }
};

// Copies the spoken names from QSPI (stored after the program) into SDRAM before
// audio starts, so later QSPI writes (saving the chosen effect) can't disturb playback.
void loadVoicePack() {
    using namespace hhbundle::voice;
    const auto* src = static_cast<const uint8_t*>(hw.seed.qspi.GetData(kVoicePackQspiOffset));
    const size_t bytes = packBytes(src);
    if (bytes == 0) return;
    std::memcpy(voiceSdram, src, bytes);
    if (parse(voiceSdram, bytes, hhbundle::kSlotCount, voicePack)) voice.attach(&voicePack);
}

void initHothouseBoost() {
    using namespace daisy;
    hw.seed.Configure();
    hw.seed.Init(true); // 480 MHz boost clock
    hw.seed.SetAudioBlockSize(48);
    hw.load.Init(hw.seed.AudioSampleRate(), 48);
    const Pin kp[] = {seed::D16, seed::D17, seed::D18, seed::D19, seed::D20, seed::D21};
    AdcChannelConfig cfg[6];
    for (int i = 0; i < 6; ++i) cfg[i].InitSingle(kp[i]);
    hw.seed.adc.Init(cfg, 6);
    for (int i = 0; i < 6; ++i) hw.knob[i].Init(hw.seed.adc.GetPtr(i), hw.seed.AudioCallbackRate());
    const Pin sp[] = {seed::D25, seed::D26, seed::D9, seed::D10, seed::D7, seed::D8, seed::D5, seed::D6};
    for (int i = 0; i < 8; ++i) hw.sw[i].Init(sp[i]);
    hw.led[0].Init(seed::D22, false, hw.seed.AudioCallbackRate());
    hw.led[1].Init(seed::D23, false, hw.seed.AudioCallbackRate());
    hw.seed.adc.Start();
}

void loadSlot(int idx) {
    if (!hhbundle::slotAvailable(idx)) idx = 0;
    if (activeSlot) {
        activeSlot->~Slot();
        activeSlot = nullptr;
    }
    activeIndex = idx;
    activeSlot = hhbundle::createSlot(idx, slotArena, sizeof(slotArena),
                                      sharedSdram, sizeof(sharedSdram),
                                      hw.seed.AudioSampleRate());
}

void audioCallback(daisy::AudioHandle::InputBuffer in, daisy::AudioHandle::OutputBuffer out, size_t count) {
    fb::ControlInput input = hw.controls();
    if (hw.safety(in, out, count)) {
        fb::livemidi::LiveState st{};
        st.slot = uint8_t(activeIndex);
        st.cpuPct = 100;
        liveBox.publish(st);
        return;
    }
    for (int i = 0; i < 6; ++i) input.knobs[i] = knobCond.process(i, input.knobs[i]);

    const float sr = hw.seed.AudioSampleRate();
    const float dt = float(count) / sr;
    const auto ev = picker.update(input, dt);

    if (ev.speakCandidate && !appConnected.load(std::memory_order_relaxed)) {
        voice.say(ev.slotIndex);
    }
    if (ev.confirmLoad && ev.slotIndex != activeIndex) {
        pendingLoad.store(ev.slotIndex, std::memory_order_release);
    }

    const bool dryOnly = picker.isPicking() || switching.load(std::memory_order_acquire) || !activeSlot;
    if (dryOnly) {
        for (size_t i = 0; i < count; ++i) {
            out[0][i] = in[0][i];
            out[1][i] = in[1][i];
        }
        voice.mix(out[0], out[1], count, sr);
        for (size_t i = 0; i < count; ++i) {
            out[0][i] = fb::safe(out[0][i]);
            out[1][i] = fb::safe(out[1][i]);
        }
    } else {
        fb::ControlInput slotIn = input;
        fb::livemidi::RemoteCommand cmd{};
        while (remoteQueue.pop(cmd)) {
            if (cmd.op == fb::livemidi::RemoteOp::SetFootswitch && cmd.index < 2) {
                remoteFoot[cmd.index] = (cmd.value != 0);
                continue;
            }
            if (cmd.op == fb::livemidi::RemoteOp::SetParam && cmd.index < 18) {
                knobGuard.holdKnob(int(cmd.index % 6), input.knobs[cmd.index % 6]);
            } else if (cmd.op == fb::livemidi::RemoteOp::RecallPreset) {
                knobGuard.holdAll(input.knobs);
            }
            activeSlot->applyRemote(cmd);
        }
        knobGuard.filter(slotIn.knobs);
        slotIn.down[0] = slotIn.down[0] || remoteFoot[0];
        slotIn.down[1] = slotIn.down[1] || remoteFoot[1];
        if (picker.suppressSlotFootswitches()) {
            slotIn.down[0] = slotIn.down[1] = false;
        }
        activeSlot->process(slotIn, in[0], in[1], out[0], out[1], count, sr, daisy::System::GetNow());
        voice.mix(out[0], out[1], count, sr);
        for (size_t i = 0; i < count; ++i) {
            out[0][i] = fb::safe(out[0][i]);
            out[1][i] = fb::safe(out[1][i]);
        }
    }

    float lLed = activeSlot ? activeSlot->leftLight() : 0.f;
    float rLed = activeSlot ? activeSlot->rightLight() : 0.f;
    picker.overrideLights(lLed, rLed);
    hw.lights(lLed > 0.25f, rLed > 0.25f);

    if (!switching.load(std::memory_order_acquire)) {
        fb::livemidi::LiveState st{};
        st.slot = uint8_t(activeIndex);
        st.pickerCandidate = uint8_t(picker.candidate);
        st.cpuPct = uint8_t(std::min(100.0f, std::max(0.0f, hw.load.GetAvgCpuLoad() * 100.0f)));
        for (int i = 0; i < 6; ++i) st.physKnobs[i] = fb::livemidi::toMidi7(input.knobs[i]);
        if (activeSlot) activeSlot->readLiveState(st);
        if (lLed > 0.25f) st.flags |= fb::livemidi::kFlagLeftLed;
        if (rLed > 0.25f) st.flags |= fb::livemidi::kFlagRightLed;
        if (picker.isPicking()) st.flags |= fb::livemidi::kFlagPicker;
        liveBox.publish(st);
    }
}

} // namespace

int main() {
    initHothouseBoost();
    usbMidi.init();

    SeedQspiFlash flash;
    bundle::SelectionStore<SeedQspiFlash> store(flash);
    uint32_t savedSlot = 5; // Default to Prism Wake (slot 5) if QSPI is blank
    if (!store.load(savedSlot) || !hhbundle::slotAvailable(int(savedSlot))) {
        savedSlot = 5;
    }

    picker.init(int(savedSlot));
    loadSlot(int(savedSlot));
    loadVoicePack();

    hw.seed.StartAudio(audioCallback);

    while (true) {
        usbMidi.pollRx([](const fb::livemidi::RemoteCommand& cmd) {
            if (cmd.op == fb::livemidi::RemoteOp::EnterBootloader) {
                hw.seed.StopAudio();
                daisy::System::Delay(10);
                daisy::System::ResetToBootloader(daisy::System::BootloaderMode::DAISY_INFINITE_TIMEOUT);
            } else if (cmd.op == fb::livemidi::RemoteOp::SelectSlot) {
                if (hhbundle::slotAvailable(cmd.index) && int(cmd.index) != activeIndex) {
                    pendingLoad.store(int(cmd.index), std::memory_order_release);
                }
            } else {
                remoteQueue.push(cmd);
            }
        });

        appConnected.store(usbMidi.hostActive(daisy::System::GetNow()), std::memory_order_relaxed);

        const int next = pendingLoad.exchange(-1, std::memory_order_acq_rel);
        if (hhbundle::slotAvailable(next) && next != activeIndex) {
            switching.store(true, std::memory_order_release);
            daisy::System::Delay(5); // let any in-flight audio block finish cleanly
            loadSlot(next);
            knobGuard.reset();
            remoteFoot[0] = remoteFoot[1] = false;
            picker.init(next);
            // Save choice to QSPI while audio is in dry passthrough (BOOT_SRAM runs from SRAM)
            store.save(uint32_t(next));
            hw.resetLoad();
            switching.store(false, std::memory_order_release);
            usbMidi.requestFullSync();
        }

        fb::livemidi::LiveState snap{};
        if (liveBox.read(snap)) {
            usbMidi.pollTx(snap, daisy::System::GetNow());
        }
        daisy::System::Delay(15);
    }
}
