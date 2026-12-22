# Add `map_rings` to the pipe's player message

Branch: `pr/pipe-map-ring` (1 commit on upstream `e0063d2`). Independent of `pr/map-ring-auto`.

## What and why
An external map that reads the pipe can already place the player. This adds the radii of the rings `/map ring` is drawing, so that map can
draw the same circles.

## How it meets the conditions
- **Opt-in, off by default:** the key is sent only while the player has a ring on, and rings are off until `/map ring` is used.
- **Cost when off:** one check of an empty list while building the player message. No files, no new setting.
- **Self-contained:** `named_pipe.cpp` (8 lines), a one-line accessor in `zone_map.h`, README.
- **No automation of game actions:** read-only.
- **Nothing beyond what the client shows:** the same numbers the in-game map draws.

## Commands and settings added
None. New `map_rings` field (array of game-unit radii) in the `player` message.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/map ring 500`, read the player message | `map_rings` is `[500]` | UNTESTED |
| 2 | `/map ring off` | `map_rings` is absent | UNTESTED |
| 3 | `/map ring heading` with no ring | `map_rings` is absent | UNTESTED |
