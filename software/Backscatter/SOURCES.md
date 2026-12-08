# Backscatter — sources

Backscatter is original code. No manufacturer code is compiled or copied.

| Source | What it gave | How it is used |
|---|---|---|
| [BAKLENGS product page](https://pladaskelektrisk.com/product/baklengs/), read November 5, 2026 | Description, revision note about the DRADD-style modulation | Behavioral reference |
| [BAKLENGS user manual](https://khcdn6e06e6406e.b-cdn.net/wp-content/uploads/2026/10/BAKLENGS-User-Manual-ENG.pdf) | Every control's job; clock range 10–50 kHz; memory 2,700–550 ms; +16 dB volume; 500 ms momentary switches; memory reset rules | Primary reference. Numbers above are the manual's |
| Four audio demos on the product page; videos by sp3ct3rs d3mos, Ambient Endeavors and Ponderer Sounds | Tonal reference only: the demos are dark (bandwidth 6.5 kHz on Guitar 2). The videos have no speech, so transcripts added nothing; one's captions repeat the manual | Measured with earshot. Not stored in this repository |
| `../shared/dsp.h`, `control-input.h`, `board.h`, `../DustCircuit/` | Project's own control pages, Daisy adapter and preset path | Shared FunBox code |

Our assumption, not the maker's: two overlapping read heads, a loop tap at the delay length, the pointer logic for reverse and shuffle, and every preset. The pedal's internals are unpublished.

Catalog records: SRC-BAKLENGS-001, -002 in `../references/catalog/sources.json`.
