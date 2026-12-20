# Input Alignment

Geometry Dash 2.2091 · Android arm64 · Geode SDK 6.1.0

## Version 0.3.0

This release moves queued input replay from the render/update callback to the verified GJBaseGameLayer::processCommands(float, bool, bool) callback in the 2.2091 bindings.

### Implemented behavior

- Capture press and release edges in a per-game-layer FIFO queue.
- Replay queued edges immediately before the physics command callback.
- Preserve event order.
- Configurable queue capacity (8–256).
- Configurable overflow policy: flush queued events before accepting more, or bypass the queue for the newest event.
- Optional full-tick-only replay mode.
- Floating diagnostics panel with physics callback counts, half/full callback counts, delta time and queue counters.
- Optional Geode log messages for queue flushes.

### Physics timing limits

processCommands(float dt, bool isHalfTick, bool isLastTick) is the physics-command callback used by this build. This is a more meaningful synchronization point than update(float).

This mod does not place events at arbitrary sub-tick timestamps. It also does not modify gravity, jump force, player velocity, collision boxes, game speed or hitboxes. Those would be separate gameplay modifications and are not presented as input alignment.

The Wait for full tick setting defers replay on callbacks marked as half-tick. It may add latency and is intended for controlled comparison, not as a default performance improvement.

## Build and install

Open Actions → Build Geode mod, then download the Input-Alignment-Android64 artifact from a successful run. Install the resulting .geode file through Geode.

## Test protocol

1. Start with buffering enabled, queue size 8, Wait for full tick OFF.
2. Open the floating diagnostics bubble and confirm physics callback counters increase during gameplay.
3. Compare the same short section with buffering ON and OFF.
4. Watch for dropped, duplicated or delayed inputs. If any occur, disable buffering and report the diagnostics values.
5. Test Wait for full tick separately; do not combine multiple setting changes during one comparison.

## Development safeguards

- Verify hook signatures against the exact 2.2091 bindings.
- Keep press/release FIFO ordering.
- Do not call render/update counters physics ticks.
- Do not claim sub-tick precision without a verified sub-tick scheduler.
- Check the first fatal compiler error before changing unrelated code.
