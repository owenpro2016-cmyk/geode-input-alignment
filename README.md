# Input Alignment

Geometry Dash 2.2091 · Android arm64 · Geode SDK 6.1.0

## Version 0.4.0 — physics callback scheduling

### What the mod actually changes

Input Alignment captures press and release edges and replays them at a selected GJBaseGameLayer::processCommands(float, bool, bool) callback. It does **not** change player physics values such as gravity, jump force, horizontal speed, velocity, collision boxes or hitboxes. It also does not schedule arbitrary sub-tick timestamps.

### Settings

- **Enable input buffering** — enables capture and replay.
- **Maximum queued edges (8–256)** — limits pending press/release edges.
- **Flush queue on overflow** — replay the existing queue before accepting more, or immediately pass through the newest edge.
- **Wait for full-tick callback** — skips callbacks marked as half-tick.
- **Wait for last physics callback** — waits until the callback's isLastTick flag is true.
- **Show floating diagnostics button** — opens runtime measurements.
- **Show runtime statistics** — includes callback counts and measured queue age.
- **Log queue flushes** — logs each replay batch and its age.

The two tick-wait options can be combined. Doing so may defer inputs longer. The default is to leave both OFF so the queue is replayed at the first available physics-command callback.

### Why a player may not notice a difference

If the touch event already arrives just before a physics-command callback, replaying it at that callback can feel identical to normal input. The feature is a scheduling experiment, not a guaranteed latency reduction. The diagnostics show whether events are actually queued and how many update cycles they wait.

### Controlled test

1. Start with buffering ON, queue size 8, both tick-wait options OFF.
2. Open the floating diagnostics button during a level. Confirm callback counters increase.
3. Compare the same short section with buffering OFF and ON, changing only that one setting.
4. Check for delayed, duplicated or missing presses. Disable buffering if those occur.
5. Test each tick-wait option separately. They can increase latency, so do not assume they are faster.
6. Use the log option only when diagnosing queue behavior.

### Build and install

Open Actions → Build Geode mod, then download the Input-Alignment-Android64 artifact from a successful run. Install the .geode file through Geode.

### Development safeguards

- Verify hook signatures against the exact 2.2091 bindings.
- Preserve press/release FIFO ordering.
- Do not mistake render/update calls for physics ticks.
- Do not claim sub-tick precision without a verified sub-tick scheduler.
- Check the first fatal compiler error before changing unrelated code.
