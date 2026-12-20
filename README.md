# Input Alignment

Geometry Dash 2.2091 · Android arm64 · Geode SDK 6.1.0

## Current build (0.2.0)

- Press and release edges are stored in a per-game-layer FIFO queue.
- Pending edges are replayed in their original order immediately before the next game-layer update.
- Queue overflow flushes older edges before the newest edge is delivered, preserving chronology.
- Disabling buffering does not silently discard queued edges; they are drained before the next normal update.
- A small floating in-level bubble opens runtime diagnostics.
- Runtime counters track captured/delivered edges, flushes, overflows, peak queue depth, update count and last update delta.
- Settings are grouped into Input Buffer, In-Game Overlay and Diagnostics sections.
- A custom Geode logo and in-game orb sprite are included.

## Important timing limitation

This is still a **frame-boundary input-buffering prototype**. The observed `GJBaseGameLayer::update(float)` call is not proof of an exact internal physics tick. The counters called “game-layer updates” must not be interpreted as physics sub-ticks.

This release does not yet implement:
- arbitrary sub-tick press/release placement;
- reaffirmation pulse synthesis;
- randomized per-attempt timing or attempt seeds;
- collision geometry, orb-consumption or portal-state prediction;
- dedicated pause/death/reset timing policies.

Those require separate, verified hooks and in-game tests. No setting is exposed for a feature that is not implemented.

## Build and install

Open **Actions → Build Geode mod**, then download the `Input-Alignment-Android64` artifact from a successful run. Install the resulting `.geode` file through Geode.

## Development safeguards

Before accepting a change:
1. Check the exact 2.2091 bindings for every hooked method.
2. Include the matching `Geode/modify/ClassName.hpp` header for every `$modify`.
3. Keep `mod.json` compatible with the SDK used by CI.
4. Preserve press/release FIFO ordering on overflow and disable.
5. Inspect the first fatal compiler error, then rerun CI.
6. Do not label update counters as physics ticks without a verified physics-step hook.

## Asset validation

The repository PNG assets are generated as valid RGBA PNG files and must pass Geode's sprite decoder during packaging.


Sprite note: `resources/input_alignment_orb.png` is a generated 128×128 RGBA PNG; its PNG chunks and zlib stream are generated with CRC validation.
