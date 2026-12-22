# Add opt-in `/keepsize`: other players' Shrink and Grow do not change you on your own screen

Branch: `pr/keepsize` (1 commit on upstream `e0063d2`). Split out of the summon filter so it can stand alone.

## What and why
Some players want to keep seeing their own character at its normal size in a raid full of Shrink casts. With `/keepsize on`, your
client ignores a size change aimed at your own character. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> setting_enabled = {false, "Zeal", "KeepMySize", false};` and a "Keep my size" checkbox on
  the General tab.
- **Cost when off:** one opcode compare and one boolean test in a packet callback. No files.
- **Self-contained:** new `keep_size.cpp`/`.h`, project file entries, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files,
  `zeal.cpp`/`.h`, README.
- **No automation of game actions:** it sends nothing. It drops one incoming appearance packet (type Size, your own spawn id).
- **Nothing beyond what the client shows:** only your own view changes. The server and everyone else still see the new size.

## Commands and settings added
`/keepsize [on|off]`; the bare command prints the state. Setting `KeepMySize` (default off).

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md). The in-game rows ran on a build where this code sat beside the summon filter.

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/keepsize on`, a GM resizes the character to 15, then 3 | Own view stays at 6.0 | PASSED (SF2, two test rounds) |
| 2 | `/keepsize off`, a GM resizes to 15 | The size changes at once | PASSED (SF2) |
| 3 | Another player casts Shrink or Grow | Not applied while on | UNTESTED: only a GM size change was run |
| 4 | Options window checkbox | Matches the command | UNTESTED |

Known limit: turning it off does not fetch the size the server has now; the next size change or zone does.
