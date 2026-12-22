# Add opt-in `/keepcharge`: do not spend the last charge of a multi-charge item by accident

Branch: `pr/keep-last-charge` (7 commits on upstream `e0063d2`). Trimmed on 2026-12-15 to two switches.

## What and why
Clicking a multi-dose potion one time too many uses up the last charge, and the item is gone. With `/keepcharge on`, an item click that
would spend the last of 2 or more charges does nothing and prints "Kept the last charge of <item> (<reason>)." Single-charge items are
never held back. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `KeepLastCharge` (potions) and `KeepLastChargeExpendable` are both `{false, "Zeal", ...}`.
- **Cost when off:** the check runs only when an item is clicked, reads its charge count and returns. No files.
- **Self-contained:** new `keep_charge.cpp`/`.h`, project file entries, 4 lines at the top of the existing CastSpell hook in
  `player_movement.cpp`, `zeal.cpp`/`.h`, README. No new detour.
- **No automation of game actions:** it never performs an action. It declines the player's own click, as `/protect` does.
- **Nothing beyond what the client shows:** it reads the item's own charge count and type.

## Commands and settings added
- `/keepcharge` (or `list`) shows the settings; `on|off`, `potions [on|off]`, `expendable [on|off]`.
- Settings `KeepLastCharge` and `KeepLastChargeExpendable`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md). Rows 1 to 4 ran before the trim; row 5 ran on the trimmed switches.

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/keepcharge on`; click a 1-charge potion | Used normally | PASSED (K1) |
| 2 | Click a 5 Dose Blood of the Wolf five times | Four casts, then the fifth is refused with the chat line | PASSED (K1) |
| 3 | `/keepcharge off`, click again | The last charge is used | PASSED (K1) |
| 4 | A normal `/cast 1` right after a refused click | Casts normally | PASSED (K1) |
| 5 | `potions` and `expendable` each on, then all off | Each keeps the last charge with its own reason; off uses it | PASSED (K1, second test client) |
| 6 | Restart the client | Both settings kept | UNTESTED |
