# Signal Flow verification

- **Build** Xcode unsigned iPhone simulator build and byte-for-byte verification of the bundled offline editor screen.
- **Tests** Chromium desktop 1440 and phone 320 widths, and packaged HTML in WebKit at 390. All 29 effect views rendered in each. No unmapped effects or browser errors. Dust Circuit changes feedback route when a different preset is selected.
- **Review** Traced catalog entries against the effect wrappers and engines. Checked the exact match of all 29 editor keys, verified listed source paths, and spot-checked distinct dry paths, post-mix Drift Loom reverb, and Ghost Reel fragments before echo.
- **Ui** Inspected a Chromium capture of the single-path Ghost Reel overview at 390 CSS px and retained the verified two-path Dust Circuit layout. Automated overflow checks included all 29 effects.
- **Package** Unsigned package embeds the same checked HTML and requires no network to display the catalog.
