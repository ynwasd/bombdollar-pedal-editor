# Dust Circuit — sources

Dust Circuit is original code. No manufacturer, Puremagnetik or Lore code is compiled or copied.

| Source | What it gave | How it is used |
|---|---|---|
| [Red Panda Particle 2](https://www.zzounds.com/item--REDPARTICLE2) (retailer copy of Red Panda's description, read Oct 22, 2026) | Mode families (5 delay, 3 pitch), ±1 octave quantized pitch, 0–2.5 s delay, filtered feedback, threshold auto-freeze/stutter | Behavioral model only. The official manual was not inspected; exact control ranges and the original algorithm are unknown. |
| [Puremagnetik Lore](https://github.com/micah-frank-studio/Lore), `Lore Experimental Sound Console/includes/Effects/Particle.orc` at `029cd544a7b43e131ecd0078d82331d132b9726a` | Comparison only | Reviewed, not used. A Csound granulator plus delay with Chop/Stretch/Density/Time/Feedback/Blend and no active pitch control. Licensed CC BY-NC 4.0, so it cannot go into a product that is sold. |
| [Puremagnetik Granule](https://www.sonicstate.com/news/2018/04/17/granule-grain-delay-and-temporal-shifter/) (2018) | Confirms the Particle lineage behind Steve's Lore reference | Background only. |
| `../shared/bounded-ring.h`, `dsp.h`, `clean-level.h`, `control-input.h`, `board.h` | Project's own ring buffer, envelope, tone filter, footswitch gestures, control pages, Daisy board adapter | Shared FunBox code. |
| `../FractureHall/grains.h` | Pattern for windowed grain voices with bounded absolute reads | Same project, re-written for this engine (eight voices, pitch steps, motion modes). |

Catalog records: SRC-PARTICLE-001, -002, -003 in `../references/catalog/sources.json`.
