# Signal flow in the pedal editor

Steve requested a signal-flow diagram for every BombDollar effect and plugin, with a **Signal Flow** tab in the phone and desktop editors. The shared desktop and iPhone screen includes all 29 effects in the Hothouse bundle.

## What the tab shows

Read from guitar input to output. A diagram shows clean and processed paths, blends, feedback loops, and the controls that change the path. Dust Circuit follows the live pitch mode and feedback route. The other maps label the routes you can choose. Their mode notes describe the alternatives without implying which is active.

The tab reads the selected effect and displays a diagram. Opening it sends no MIDI messages and requires no pedal. The iPhone package embeds the same screen, so the tab works offline. The installed app needs its own verification before release.

## Dust Circuit signal trace

- The input splits into a clean path and a recording path. Each stereo channel has its own recording memory and playback engine.
- The effect reads slices from memory. Delay and motion affect the read position. Pitch and reverse affect playback speed and direction. The slices fade in and out and are combined before the effect’s level is kept in check.
- The repeats feed back through the repeat filter into recording memory. With cascading pitch enabled, the blended slice signal feeds back instead of the normal delay read.
- The processed sound recombines with clean guitar at Mix. The Hothouse wrapper applies Level after the blend. Freeze stops writing to memory. Stutter keeps reading a fixed spot.

Source checked against the [Dust Circuit engine](../software/DustCircuit/engine.h) and the [Hothouse stereo wrapper](../software/HothouseBundle/slots.cpp).

## Coverage plan

1. Hothouse coverage is 29 of 29. The inline `signal-flow-catalog` in `editor/index.html` carries 28 source-linked records by effect folder. The dynamic Dust Circuit record is alongside the renderer. Keep both in the shared offline editor file.
2. Match FunBox and Hothouse variants by engine and wrapper. Share routes that are identical. Document board-specific inputs, outputs, bypass, or control differences.
3. Trace the active BSCORE effect engines against their own source and show the diagrams in the native iPhone/Mac editor. Keep diagram display separate from the editor’s live signal scope.
4. Trace plugin effect, sidechain, feedback, and mix routes at the recorded source revision. Use a distinct route where a plugin differs from its pedal version.

The ZOIA skill reads a saved network of modules and wires. BombDollar’s engines describe the same kinds of routes in source code. Review those routes once against the effect and its wrapper. Keep the diagram tied to the engine revision and update it whenever the routing changes. Avoid declaring an effect covered until its audible branches, mode changes, and control names have been checked.
