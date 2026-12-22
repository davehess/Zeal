> **Not for posting (recommended).** It destroys or bags an item without a click, which goes against "no automation of game actions".
> `/keepsize` was split out on 2026-12-15 and has its own branch and body (`keepsize.md`); text about it below is history.
> The filter stays in the fork build.

# Add opt-in `/summonfilter` and `/keepsize`

Branch: `pr/summon-filter` (3 commits on upstream `e0063d2`). **Open question for the maintainer: see the automation line below.**

## What and why
Two small quality-of-life options, both off by default and both in the options window.
- `/summonfilter` (`/sf`): summoned food, drink and rods (Summoned: Black Bread, Globe of Water, Rod of Mystical
  Transvergance, Summoned: Modulating Rod, plus any item id the player adds) are destroyed, or put in a bag, as they reach
  the cursor, so a mage's or enchanter's summoning spam does not pile up on the cursor.
- `/keepsize`: a size change aimed at your own character (another player's Shrink or Grow, or a server size change) is
  ignored by your client, so you keep seeing your own character at its normal size.

## How it meets the conditions
- **Opt-in, off by default:** `SummonFilter` and `KeepMySize` are `{false, "Zeal", ...}` settings; the destroy-or-bag choice
  and the food/drink/rod switches only matter once the filter is on. Checkboxes on the General tab.
- **Cost when off:** each packet callback returns on a boolean test (the summoned-item opcode, and the appearance/size
  opcode); the main-loop callback does nothing with an empty pending list. No files.
- **Self-contained:** new `summon_filter.cpp`/`.h`, plus the project file entries, `ui_options.cpp`, the two
  `EQUI_Tab_General.xml` files, and 6 lines in `looting.cpp` to ask whether an item is `/protect`ed.
- **No automation of game actions: not fully met, and flagged for the maintainer.** `/keepsize` only drops a size change
  to the local view of your own character. `/summonfilter` does destroy or bag an item the player has not clicked, without a click, once the
  player has turned it on. It acts only on a fixed list of item ids the player can see (`/sf` prints it) and never on a
  `/protect`ed item. If that is out of scope, the PR can be reduced to `/keepsize` alone.
- **Nothing beyond what the client shows:** it reads the item arriving on the client's own cursor.

## Commands and settings added
- `/summonfilter` (`/sf`): `on|off`, `destroy|bag`, `food|drink|water|rod on|off`, `add|remove [<item id>]` (no id uses the
  item on the cursor), `list`. Bare command prints the state and item ids.
- `/keepsize [on|off]`; bare command prints the state.
- Settings in `zeal.ini`: `SummonFilter`, `SummonFilterDestroy`, `SummonFilterFood`, `SummonFilterDrink`, `SummonFilterRod`,
  `SummonFilterItemIds`, `SummonFilterItemNames`, `KeepMySize`. Six checkboxes on the General tab.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/sf` | "Summon filter is on (destroy summoned items as they reach your cursor)." with food 13078, drink 13079, rods 3426 and 6346 listed | PASSED (SF1, the test install had it on) |
| 2 | A Summoned: Black Bread arrives on the cursor | "Destroying Summoned: Black Bread" in the same second; cursor empty; none in the inventory | PASSED (SF1, via a GM item grant) |
| 3 | A real Summon Food spell cast | Same | UNTESTED: the item arrived by a GM command, not a spell |
| 4 | `bag` mode, an item on the `/protect` list, `add`/`remove`/`list`, items queued behind a held item | Bagged / kept / listed as described | UNTESTED |
| 5 | `/keepsize` on, a GM resizes the test character smaller then larger | Own view stays normal size; the pipe's own `target_size` stays 5.0 while the server has 3.0 | PASSED (SF2) |
| 6 | `/keepsize off`, GM resizes to 15 | Size changes to 15.0 at once | PASSED (SF2: "Keep my size is off: ..." then 5.0 to 15.0) |
| 7 | A player-cast Shrink or Grow | Not applied while on | UNTESTED: GM `#castspell` did not take hold; only `#size` was tested |
| 8 | Options window checkboxes | Match the commands | UNTESTED: in-game clicks could not be driven (OPT) |
