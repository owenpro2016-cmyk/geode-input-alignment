# Input Alignment
Geometry Dash 2.2091 · Android arm64 · Geode SDK 6.1.0

## Version 0.5.0 — short-tap preservation

### New setting: Preserve short taps
If a press and its matching release are both captured between the same two eligible physics callbacks, the mod delivers the press at the current callback and defers the release until the next eligible callback. This avoids collapsing that tap into a press and release delivered in the same callback.

This is a targeted hold/tap handling experiment, not a guaranteed input-latency reduction. It can add up to one eligible physics callback of delay to the release. Turn the setting OFF to compare against the previous FIFO behavior.

### What the mod changes
Input Alignment captures press and release edges and replays them at a selected `GJBaseGameLayer::processCommands(float, bool, bool)` callback. It does **not** change gravity, jump force, horizontal speed, velocity, collision boxes, hitboxes or arbitrary sub-tick timestamps.

### Settings
- **Enable input buffering** — enables capture and replay.
- **Maximum queued edges (8–256)** — limits pending and deferred press/release edges.
- **Flush queue on overflow** — replay queued events before accepting more, or pass through the newest edge.
- **Preserve short taps** — defers a release if its press was delivered in the same flush. May make a short hold last one extra eligible physics callback.
- **Wait for full-tick callback** — skips callbacks marked as half-tick.
- **Wait for last physics callback** — waits until the callback's `isLastTick` flag is true.
- **Show floating diagnostics button** — opens runtime measurements.
- **Show runtime statistics** — includes callback counts, queue depth and measured queue age.
- **Log queue flushes** — logs each replay batch and its age.

The two tick-wait options can be combined, but may defer inputs longer. The default is to leave both OFF.

### Controlled test
1. Start with buffering ON, queue size 8, both tick-wait options OFF.
2. Keep **Preserve short taps ON** and test repeated short taps and longer holds in a practice level.
3. Repeat the same section with **Preserve short taps OFF**, changing only that setting.
4. Check for delayed, duplicated or missing presses/releases. Disable buffering if those occur.
5. Compare with buffering OFF as a baseline. This mod does not promise lower latency.
6. If you notice a release feeling late, turn off Preserve short taps.

### Build and install
Open Actions → Build Geode mod, then download the Input-Alignment-Android64 artifact from a successful run. Install the `.geode` file through Geode.

### Development safeguards
- Verify hook signatures against the exact 2.2091 bindings.
- Preserve press/release FIFO ordering.
- Do not mistake render/update calls for physics ticks.
- Do not claim sub-tick precision or guaranteed latency reduction.
- Check the first fatal compiler error before changing unrelated code.
