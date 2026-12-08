#pragma once
#include "daisy_seed.h"
#include "hid/midi.h"
#include "live-midi.h"

namespace fb {
namespace livemidi {

// Thin Daisy Seed USB-MIDI driver wrapper for main-loop telemetry & remote commands.
// Call init() once after seed.Init(), and poll() every 10-20 ms inside while(true) (never in audio callback!).
class DaisyUsbBridge {
public:
    void init() {
        daisy::MidiUsbHandler::Config cfg;
        cfg.transport_config.periph = daisy::MidiUsbTransport::Config::INTERNAL;
        cfg.transport_config.tx_retry_count = 30; // Wait up to 3 ms per 64-byte USB frame (runs off audio thread)
        midi_.Init(cfg);
        midi_.StartReceive();
        sender_.reset();
    }

    void requestFullSync() {
        sender_.requestFullSync();
    }

    // Drains incoming USB MIDI events from phone/iPad/Mac and passes parsed commands to onCommand.
    template <typename CmdFn>
    void pollRx(CmdFn&& onCommand) {
        midi_.Listen();
        while (midi_.HasEvents()) {
            const auto ev = midi_.PopEvent();
            host_.note(daisy::System::GetNow());
            uint8_t status = 0;
            if (ev.type == daisy::ControlChange) {
                status = uint8_t(0xB0 | (ev.channel & 0x0F));
            } else if (ev.type == daisy::ProgramChange) {
                status = uint8_t(0xC0 | (ev.channel & 0x0F));
            } else {
                continue;
            }
            const auto cmd = parseIncomingMidi(status, ev.data[0], ev.data[1]);
            if (cmd.op == RemoteOp::RequestSync) {
                sender_.requestFullSync();
            } else if (cmd.op != RemoteOp::None) {
                onCommand(cmd);
            }
        }
    }

    // True while a phone/desktop editor has sent anything in the last 5 s.
    bool hostActive(uint32_t nowMs) const { return host_.active(nowMs); }

    // Emits only changed MIDI CC telemetry frames, batched up to 16 CCs (48 MIDI bytes = 64-byte USB packet) per transfer.
    void pollTx(const LiveState& state, uint32_t nowMs) {
        uint8_t batch[48];
        size_t len = 0;
        auto flush = [&]() {
            if (len > 0) {
                midi_.SendMessage(batch, len);
                len = 0;
            }
        };
        sender_.emit(state, nowMs, [&](uint8_t status, uint8_t cc, uint8_t val) {
            if (len + 3 > sizeof(batch)) {
                flush();
            }
            batch[len++] = status;
            batch[len++] = cc;
            batch[len++] = val;
        });
        flush();
    }

private:
    daisy::MidiUsbHandler midi_;
    TelemetrySender sender_;
    HostPresence host_;
};

} // namespace livemidi
} // namespace fb
