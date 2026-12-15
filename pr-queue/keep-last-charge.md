# Add opt-in `/keepcharge`: do not spend the last charge of a multi-charge item by accident

Branch: `pr/keep-last-charge` (6 commits on upstream `e0063d2`). **Scope is larger than the core idea; the owner may want it trimmed before posting.**

## What and why
Clicking a multi-dose potion or expendable item one time too many uses up the last charge and the item is gone. With
`/keepcharge on`, an item click that would spend the last of 2 or more charges does nothing and prints "Kept the last charge
of <item> (<reason>)." Single-charge items are never held back. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `KeepLastCharge` (potions) and `KeepLastChargeExpendable` are `{false, "Zeal", ...}`; the item
  list is empty by default.
- **Cost when off:** the item-click hook reads the item's charge bytes and returns before consulting any setting unless the
  click is on the last of 2 or more charges; with the settings off and no listed item nothing is blocked. No files.
- **Self-contained:** new `keep_charge.cpp`/`.h`, project file entries, 7 lines in `looting.cpp` (so `/protect expendable`
  can reuse the list), `zeal.cpp`/`.h`, README.
- **No automation of game actions:** it never performs an action. It only declines the player's own click, the way the
  existing `/protect` guards do.
- **Nothing beyond what the client shows:** it reads the item's own charge count and item type.

## Commands and settings added
- `/keepcharge`: bare or `list` shows the settings and listed items; `on|off`, `potions [on|off]`, `expendable [on|off]`,
  `cursor [on|off]`, `add|remove [<item id | item link>]`. `/protect expendable <item id | item link | cursor>` toggles an
  item on the same list.
- Settings: `KeepLastCharge`, `KeepLastChargeExpendable`, `KeepLastChargeItemIds`, `KeepLastChargeItemNames`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/keepcharge on`; click a 1-charge Potion of Serious Healing | Used normally (single-charge items are never held) | PASSED (K1) |
| 2 | Click a 5 Dose Blood of the Wolf five times | Four casts, then the fifth prints "Kept the last charge of 5 Dose Blood of the Wolf (potion: /keepcharge off to use it)." and nothing happens | PASSED (K1) |
| 3 | `/keepcharge off`, click again | The last charge is used | PASSED (K1) |
| 4 | A normal `/cast 1` right after | Casts normally | PASSED (K1) |
| 5 | `expendable`, `add`/`remove`, `cursor`, `/protect expendable`, listing by item link, persistence across a restart | As described in the README | UNTESTED: only the potion path was run |
