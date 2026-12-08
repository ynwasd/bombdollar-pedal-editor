# BombDollar Pedal Editor

29 effects and a matching editor for Cleveland Music Co.’s Hothouse pedal. Pick an effect, change its settings over USB, and save favorite presets. Each effect has a particle scene that follows its controls. [BombDollar](https://bombdollar.com/)

This repository contains the source for the Hothouse edition. The iPhone editor has been tested with a Hothouse running the existing workbench bundle. The public 29-effect firmware has been built and still needs its first physical installation and recovery test. The FunBox edition is in development.

## What’s here

- [Hothouse firmware source](software/HothouseBundle/) for the 29-effect bundle.
- [Browser editor](editor/index.html) and [printable Hothouse controls](editor/hothouse-control-guide.pdf).
- [Signal Flow](docs/signal-flow.md) for all 29 Hothouse effects.
- [iPhone app source](ios/), which uses Apple’s USB MIDI connection.
- [Developer build notes](BUILD.md) and [public launch plan](LAUNCH.md).

## Try the preview

Open the browser editor to look through effects and presets without a pedal. Preview mode changes the pictures and settings on screen. The pedal plays the sound.

Mac and Windows use Chrome or Edge. Android uses Chrome with a USB data adapter. For Lightning iPhones, use a USB data cable and a Lightning adapter that supports USB data, such as a compatible camera adapter. A USB-C data cable with a data-capable Lightning adapter worked with a Hothouse and an iPhone 13 Pro Max using Hothouse Screen. Keep the pedal on its normal 9V supply. If iOS says the accessory needs too much power, first try a known-good USB data cable. If the alert continues, plug a charger into the Lightning to USB 3 Camera Adapter before reconnecting. For an adapter without a charging port, use a powered USB hub. [Apple’s adapter guide](https://support.apple.com/en-gb/111811). Follow the matching board instructions when the first public release goes live.

## License and credits

Original editor and effects work © 2026 Steve Barry / BombDollar. The pedal firmware is [GPL‑3.0](LICENSE) and the editor is [MIT](editor/LICENSE). [Copyright and credits](COPYRIGHT.md) covers the license for each part and the people whose work this project builds on.
