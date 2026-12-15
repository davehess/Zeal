# Add opt-in `/pipemelee`: melee hits and misses on the named pipe

Branch: `pr/pipe-melee` (4 commits on upstream `e0063d2`).

## What and why
With `/pipemelee on`, each melee swing the player makes, and each melee hit or miss on the player, is sent over the
named pipe as a `melee` message (type 11), with attacker, target, damage, skill type, a result word (hit, miss, block,
parry, riposte, dodge, invulnerable) and which hand swung. It carries what the combat chat already prints, in a form an
external overlay can read without parsing the log. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> pipe_melee = {false, "Zeal", "PipeMelee", false};` in `named_pipe.h`.
  Also a "Pipe melee" checkbox on the options window General tab.
- **Cost when off:** one boolean test inside the pipe's existing packet callback (`pipe_melee.get() && is_connected()`);
  nothing is parsed, built or written. No files are created.
- **Self-contained:** `named_pipe.cpp`/`.h`, `ui_options.cpp` and the two `EQUI_Tab_General.xml` files.
- **No automation of game actions:** read-only; it only observes the damage and animation packets the client already
  processes.
- **Nothing beyond what the client shows:** damage, who and result are the combat-chat contents. The hand is inferred
  from the swing animation, or from the equipped weapons when no animation matches.

## Commands and settings added
- `/pipemelee [on|off]` (no argument toggles); setting `PipeMelee` in `zeal.ini` (default off); options window checkbox.
- Pipe type 11 `melee`: `source_id`, `target_id`, `source`, `target`, `direction` (`in`/`out`), `skill_type`, `damage`,
  `result`, `miss`, `hand`, `hand_src`, `anim`, `t`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/pipemelee` (bare) | "pipe melee is now on"; `PipeMelee=TRUE` in `zeal.ini` | PASSED (P1, round 1) |
| 2 | Stand next to a training dummy for 30 s with it on, then `/pipemelee off` for 15 s | On: type 11 for every hit and miss on the player, `direction":"in"`, with `result` hit/miss/dodge. Off: none | PASSED (P1, round 2: 29 messages in 30 s, 20 hit, 8 miss, 1 dodge; 0 with it off while the chat showed 16 lines) |
| 3 | Melee-class character attacks a mob | Type 11 with `direction":"out"`, the hand named, misses included | UNTESTED: the only test character was a caster and never swung (P1 outgoing) |
| 4 | Dual wield: off-hand swings | `hand":"secondary"` | UNTESTED: needs a dual-wielding character |
| 5 | Options window checkbox matches `/pipemelee` and prints the same chat line | Same state both ways | UNTESTED: in-game clicks could not be driven in the automated run (OPT) |

Known limits: with "my misses" hidden in the chat filters the server sends no miss packets, so misses are then absent.
The branch has no README or CHANGELOG text for the new message; add before posting.
