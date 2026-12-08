# Soft Recall — sources

Soft Recall is original code. No manufacturer code is compiled or copied. The pedal's artwork and the story behind it are NativeAudio's and Mike Trombley's; none of it is used here.

| Source | What it gave | How it is used |
|---|---|---|
| [Sweet Pine product page](https://www.nativeaudio.com/shop/p/sweetpine), read November 5, 2026 | Control descriptions, fragment and sustain ranges | Behavioral reference |
| [SWP-MANUAL-001, firmware v1.0.0](https://static1.squarespace.com/static/61f97f202321c243f475f194/t/6ae94fb06cdb926221ead477/1793675184075/SWP-MANUAL-001.pdf) | Signal path page: fragment ranges, octave pool, predelay 20–80 ms, sustain 5–500 ms with 0.8 Hz wobble 1.1–1.5 ms deep, drift up to 15 cents, equal-power mix 50/50 at 75% | Primary reference. Those numbers are the manual's |
| Videos by Mark Johnston, Emily Hopkins (Harp Lady), ambienttrash and NativeAudio; five sound clips on the product page | How players describe the dynamics and the separate low cut on the micro-loop layer | Transcribed and measured with earshot. Not stored in this repository |
| `../shared/dsp.h`, `control-input.h`, `board.h`, `../DustCircuit/` | Project's own control pages, Daisy adapter and preset path | Shared FunBox code |

Catalog records: SRC-SWEETPINE-001, -002 in `../references/catalog/sources.json`.
