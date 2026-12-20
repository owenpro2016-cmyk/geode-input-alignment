# Input Alignment

Experimental Geode mod for Geometry Dash 2.2091 (Android arm64).

## What this first implementation does

When **Enable input buffering** is enabled, calls to `GJBaseGameLayer::handleButton` are queued and replayed in order immediately before the next `GJBaseGameLayer::update`. Both press and release edges are preserved. If the queue reaches its configured safety limit, the next edge is passed through immediately instead of being dropped.

The setting is disabled by default. Enable it from the mod's settings page.

## Important limitations

This is a frame-boundary buffering prototype, **not** a true physics-subtick scheduler. It does not currently:
- place press/release edges at arbitrary fractions of a physics tick;
- synthesize reaffirmation pulses;
- randomize timing or create attempt seeds;
- inspect collision geometry or guarantee orb/portal-specific timing;
- implement dedicated pause, death, or mode-transition policies.

Those features require additional verified hooks into the game's physics/update pipeline. This prototype intentionally avoids claiming that ordinary frame updates expose exact internal physics-tick boundaries.

## Build

The GitHub Actions workflow builds the Android arm64 package using the Geode SDK version declared in `mod.json`.

Open **Actions → Build Geode mod** in this repository and download the `Input-Alignment-Android64` artifact from a successful run.

For a local build, install the Geode SDK and CLI for the matching game version, set `GEODE_SDK`, then run:

```sh
cmake -B build
cmake --build build --config Release
```
