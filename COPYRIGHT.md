# Copyright and licenses

Copyright © 2026 Steve Barry / BombDollar for the original contributions to the pedal firmware, editor interface, effect designs and presets.

- **Pedal firmware.** The Hothouse bundle and BombDollar’s original code in `software/` are released under the [GNU General Public License, version 3](LICENSE). Keep the existing notices on third-party source. See [BUILD.md](BUILD.md) for how to rebuild the firmware and which library revisions are included.
- **Editor.** BombDollar’s original browser editor and control guide in `editor/` use the [MIT license](editor/LICENSE). The original native iPhone editor code in `ios/` uses the [MIT license](ios/LICENSE) too. The packaged browser editor carries its MIT notice in the HTML.
- **Fonts and branding.** Syne and Geist Mono use their included [Syne Open Font License](editor/OFL-syne.txt) and [Geist Mono Open Font License](editor/OFL-geistmono.txt). BombDollar’s name and logo identify the official build. The software licenses grant permission to reuse the code and do not grant permission to present a modified version as an official BombDollar release.

## Upstream credits

- Cleveland Music Co. created the [Hothouse platform](https://github.com/clevelandmusicco/HothouseExamples). BombDollar used the documented Hothouse pin map for its [board adapter](software/HothouseBloom/board.h).
- Keith Bloemer / GuitarML created FunBox. Its original [MIT notice](LICENSE.txt) is retained.
- Electrosmith created [libDaisy](https://github.com/electro-smith/libDaisy) and [DaisySP](https://github.com/electro-smith/DaisySP). The recorded library revisions include their license files.
- Valley Audio’s reverb code powers Longspan. The [original license](software/Longspan/upstream/LICENSE.md) and [source notes](software/Longspan/SOURCES.md) are included.
- Émilie Gillet’s Beads and stmlib code power Drift Loom. See the [source notes](software/HothouseDriftLoom/SOURCES.md) and copyright notices in the vendored files.
- FuzzyLotus’s Phantasmagoria code underlies Bloom and Phantasmagoria. The upstream [license](software/Phantasmagoria/upstream/LICENSE) and [README](software/Phantasmagoria/upstream/README.md) accompany the code.
- Farmer2K5’s DaisyFarm reverb code contributes a mixing matrix to Fracture Hall. Its [source record](software/FractureHall/upstream/SOURCE.json) and [upstream license declaration](software/FractureHall/upstream/README.md) are included.

Additional sources and individual notices are recorded next to the relevant effects.
