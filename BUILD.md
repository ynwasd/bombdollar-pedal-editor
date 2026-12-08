# Building the private preview

## Hothouse

The pinned library revisions are recorded as Git submodules. Use the recursive checkout so the Daisy hardware headers and libraries are available. Build libDaisy and DaisySP with the ARM GNU toolchain, then build the Hothouse bundle.

```sh
git submodule update --init --recursive
make -C libDaisy
make -C DaisySP
make -C software/HothouseBundle
```

The private build was checked with Arm GNU 15.2.1. If the compiler is outside your shell’s path, pass its binary directory as `GCC_PATH` to the Make commands. The output is `software/HothouseBundle/build/bombdollar_hothouse_29.bin`. It uses Daisy Bootloader’s SRAM application mode. Retain the current firmware and test reinstalling it before writing the preview to a physical pedal.

The Hothouse preview is a separate hardware build. It preserves the existing effect numbers and reserves slot 3. A FunBox image needs its own hardware mapping.

## iPhone

Place the browser editor and printable guide into the app resources, then generate the Xcode project with XcodeGen.

```sh
cp editor/index.html ios/Resources/hothouse-screen.html
cp editor/hothouse-control-guide.pdf ios/Resources/hothouse-control-guide.pdf
(cd ios && xcodegen generate)
```

Open the generated project in Xcode. To install on a development phone, select your own Apple signing team and a development bundle identifier you control. USB MIDI runs through CoreMIDI. A public iPhone install link needs a public distribution build.

## Editor

`editor/index.html` is the self-contained editor used in the preview and the offline iPhone build. It includes the controls catalog, effect scenes, and bundled fonts. The PDF and its print-ready HTML companion use the same 29-effect control catalog. Keep the guide adjacent to the HTML to retain the editor’s Controls link.

## Lessons

- Keep the phone’s dial drag target round and confined to the dial so labels and panel space remain available for scrolling.
- At phone widths, keep the particle display at its normal size and bring the physical knobs into the first screen by compacting controls and moving the parameter scope below the dials.
- Read the full approved commit from its work copy before comparing it with the remote branch.
