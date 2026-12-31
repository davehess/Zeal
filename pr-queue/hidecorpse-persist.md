# Add opt-in `/hidecorpse auto`: keep a corpse-hiding mode across zones and logins

Branch: `pr/hidecorpse-persist` (10 commits on upstream `e0063d2`).

## What and why
The game's `/hidecorpses` mode is forgotten when you zone or camp, so players re-type it constantly. `/hidecorpse auto <mode>`
saves a mode and re-applies it after each zone-in and as things die. Modes: `players` (other players' corpses only; never
yours, your group's or your raid's), `allbutgroup` (everyone's and mobs', except yours and your group's), `all` (every corpse but yours,
like the game's own `/hidecorpses all`) and `npc` (mob corpses only). Every mode pauses while you are in a raid and brings back what it hid.
Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<int> setting_hide_corpse_auto = {0, "Zeal", "HideCorpseAuto", false};`. `zeal.ini`
  is only written when the player turns a mode on. Also a "Hide corpses" combobox on the General tab.
- **Cost when off:** the zone-in hook and the death-packet callback each return on a single integer compare; no passes are
  scheduled, no files are written. When on, a pass at 3, 8, 15 and 30 s after each zone-in and one entity-list walk per death.
- **Self-contained:** `looting.cpp`/`.h`, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files and the README. Builds
  on the existing `/hidecorpse` command.
- **No automation of game actions:** it only sets the client's own display flag on corpses (the same thing `/hidecorpses`
  does by hand); it sends nothing to the server and does not loot, target or move anything.
- **Nothing beyond what the client shows:** it hides corpses the client already draws. `/hidecorpse showlast` brings back
  the last corpse hidden, including ones the auto mode hid.

## Commands and settings added
- `/hidecorpse auto <players|allbutgroup|all|npc|off>`; `/hidecorpse auto` shows the mode. Aliases such as `hidebutgroup`
  map to `allbutgroup`; an unknown word prints "Not a mode: <word>" and changes nothing.
- Setting `HideCorpseAuto` in `zeal.ini` (default off); options window combobox (Off / All / All but group / NPC only /
  Players only).
- Note for users: the game's own bare `/hidecorpse players` (without `auto`) is the game command that makes every corpse
  visible; the Zeal mode needs the word `auto`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md). In-game rows are from the 2026-12-15 local-server runs (round 2 build for
HC3 and HC10, round 1 for the rest).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | Fresh install: `/hidecorpse auto` | Prints `off`; corpses look as before | PASSED (HC1) |
| 2 | `/hidecorpse auto npc`, `players`, `all`, `allbutgroup` with 4 mob corpses and 10 player corpses nearby | Count lines `npc (4 hidden now; kept across zones and logins)`, `players (9...)`, `all (14...)`, `allbutgroup (13...)`; all = npc + players + own, allbutgroup = all - 1 | PASSED (HC2; counts matched the database), before `all` stopped hiding your own. Now `all` = npc + players' (13 here, the same as `allbutgroup` with no group): RETEST NEEDED |
| 3 | Look at the corpses in each mode | `players`: mob corpses stay; `all`, `allbutgroup`, `npc`: mob corpses gone; `off` + `/hidecorpses none`: back | PASSED (HC visual) |
| 4 | `hidebutgroup`, `butgroup`, `pc`, `banana` | First three map to `allbutgroup`/`allbutgroup`/`players`; `banana` prints "Not a mode: banana", mode stays off | PASSED (HC6) |
| 5 | Mode on: `zeal.ini` | `HideCorpseAuto=3` for `npc` | PASSED (HC ini) |
| 6 | Mode `npc`, zone out and back (GM move), no re-typing | Corpses hidden at +2, +5, +10, +15 s | PASSED (HC3 GM zone, round 2). Round 1 had failed; fixed by running the zone passes on every zone-in |
| 7 | Mode `npc`, walk through a real zone line | Corpses hidden within about 5 s of arrival | PASSED (HC3 walked line, round 2: Lake Rathetear to the arena). Walking out through the arena's own line UNTESTED (its tunnel could not be reached) |
| 8 | Camp to character select and back | Within 15 s: "Hide corpses (auto npc) is on: /hidecorpse auto off to stop." and corpses hidden | PASSED (HC4). A full EverQuest restart UNTESTED |
| 9 | A mob dies near you in `npc` mode / in `players` mode | Corpse hidden within about 3 s / stays visible | PASSED (HC5: gone by +2.8 s; stayed visible at +10 s) |
| 10 | `/hidecorpse showlast` after auto hid one | The corpse comes back and stays | PASSED (HC10, round 2; it prints no chat line). Re-hiding at the next zone-in UNTESTED |
| 11 | `players` mode: a player outside the group dies; a groupmate dies | Outsider's corpse hides in about a second; groupmate's stays | Own-corpse and count cases PASSED (second test client, two deaths, no freeze); an outsider's and a groupmate's death UNTESTED |
| 11b | Mode `all` with your own corpse nearby | Yours stays visible, others hide | UNTESTED (added 2026-12-31) |
| 12 | Options window combobox matches the command | Same mode and chat line | FAILED on the 2026-12-15 build (always showed "All but group"); fixed 2026-12-17, RETEST NEEDED, including that its list no longer covers a label |
| 13 | Frame rate in `all` beside many corpses vs. official Zeal | No visible difference | UNTESTED: no frame counter (HC11) |
| 14 | Join a raid with a mode on, then leave it | Hidden corpses come back with one chat line; hiding resumes after leaving | UNTESTED (added 2026-12-19) |
