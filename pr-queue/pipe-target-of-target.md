# Send the target's target (as `/assistbar` shows it) in the pipe's player message

Branch: `pr/pipe-target-of-target` (2 commits on upstream `e0063d2`).

## What and why
The assist bar already works out and shows who the player's target is attacking ("ToT:"). This puts that same answer in the
`player` message (type 3) as `target_target_id` and `target_target_name`, so an overlay can show it without reading the
screen. Nothing new is computed or requested: it is a read-only accessor on the assist bar, and the fields are present only
while the bar is on in assist mode and has a current answer.

## How it meets the conditions
- **Opt-in, off by default:** follows `/assistbar`, which is off by default; no new setting. With the bar off or in defend
  mode the fields are absent and the message is unchanged.
- **Cost when off:** `GetTargetOfTarget()` returns on its first line when the bar is off or in defend mode. No files.
- **Self-contained:** `assist_target.cpp`/`.h` (a const accessor, 13 lines), `named_pipe.cpp` (9 lines), README, CHANGELOG.
- **No automation of game actions:** the accessor sends nothing and changes no state.
- **Nothing beyond what the client shows:** exactly the bar's own "ToT:" answer.

## Commands and settings added
None. New `target_target_id` and `target_target_name` fields in the `player` message. The README notes that an answer for
each new target needs `/assistbar refresh on 0`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/assistbar on`, `/assistbar mode assist`, `/assistbar refresh on 0`; target a groupmate who is targeting an NPC | Player message holds `target_target_id` and `target_target_name` of the NPC | PASSED (P6: id 18, "Soulbinder Gendal") |
| 2 | Same without `/assistbar refresh on 0` | No fields (the bar has no answer for a freshly selected target) | PASSED (P6; documented in the README note) |
| 3 | `/assistbar off`, or `/assistbar mode defend` | Fields absent | UNTESTED: only the first two cases were run |
| 4 | Target yourself | Fields absent | UNTESTED |
