# Add `run_speed` to the pipe's player message (with `/pipeverbose on`)

Branch: `pr/pipe-run-speed` (2 commits on upstream `e0063d2`).

## What and why
The map's "Add speed text" option already shows the player's movement speed as a percentage. This adds the same number to
the `player` message (type 3) as `run_speed`, so an overlay can show or react to it (for example to see Spirit of Wolf
fall off) without reading the map text. It is sent only while `/pipeverbose` is on, which is off by default.

## How it meets the conditions
- **Opt-in, off by default:** rides the existing `/pipeverbose` setting (`PipeVerbose`, default off). No new setting.
- **Cost when off:** nothing runs; the field is inside the existing `if (pipe_verbose.get())` branch. No files.
- **Self-contained:** `named_pipe.cpp` (8 lines), README and CHANGELOG.
- **No automation of game actions:** read-only.
- **Nothing beyond what the client shows:** the same value, rounded the same way, as the map's speed text (the mount's
  speed while riding, relative to the 0.7 base run speed).

## Commands and settings added
None. New `run_speed` field (whole-number percent) in the `player` message while `/pipeverbose` is on.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/pipeverbose` on, read the player message while standing | `run_speed` is 0 | PASSED (P4: 0) |
| 2 | Hold a movement key for 2.5 s | 100 with no run buffs; higher with a run-speed buff | PASSED (P4: 130 with the character's Innate Run Speed 3; 155 with Spirit of Wolf; -96 walking backwards) |
| 3 | `/pipeverbose` off | `run_speed` is absent | PASSED (P4) |
| 4 | Ride a mount | The mount's speed is reported | UNTESTED: no mount in the test environment |
