# Signal Flow pilot verification

- Build. The Xcode Debug simulator package built with signing disabled, and the packaged HTML matched the browser editor byte for byte.
- Tests. Chromium at 1440 × 1000, 390 × 844 and 320 × 700, plus WebKit at 390 × 844 using the offline app HTML. Verified no drawer or diagram overflow, clean and effect path columns, active preset feedback changes, clearing and restoring a diagram on unsupported and supported pedal messages, switching effects, and return to Controls. No browser script errors.
- UI. Inspected a 390 px Chromium capture of the diagram. Both paths remained visible side by side. The input, output, mix, and feedback return were labeled, and longer stages wrapped inside their cards.
- Review. Compared Dust Circuit and Hothouse source against the displayed paths. The independent Codex review found that the static diagram mislabeled cascading feedback and that an excluded pedal slot retained the previous diagram. Updated the cache and display handling. Browser tests exercised both corrections.
- Package. Built an unsigned simulator package with the exact shared HTML. Physical iPhone, connected pedal, and release verification are pending.
