# Cold Archive Seed 1.2 edition sources

- Behaviour: the same as Cold Archive (`../ColdArchive/SOURCES.md`): Discomfort Designs Iceland Spar manual, shop page, maker and third-party videos, Daisy forum post. Catalog SRC-067…073. No code from the maker; none is published.
- Code shared, unchanged: `../ColdArchive/engine.h` (types, modes and helpers; this edition includes it and does not edit it).
- Code reused in reduced form: Valley Audio's Dattorro tank and one-pole filters (ValleyRackFree at 86f02e431136a7f5c96a872b99b7115b7e133e05, GPL-3.0; catalog SRC-039). `drift-reverb.h` is a port of the investigation's measurement copy `../ColdArchive/perf/valley-real.inc` (lean build): float or double samples, 32-bit positions, memory from a caller pool, paths Cold Archive never uses removed. In double it matches the original sample for sample; in float the difference is about −119 to −125 dBFS (`compare.cpp`).
- Speed-up designs: `../ColdArchive/PERFORMANCE.md` (options 1–6, 9) and its prototypes in `../ColdArchive/perf/`.
- Everything else (the restructured Refract loop, the Refract trade-off styles, the reverb memory placement) is new code written for this project.
