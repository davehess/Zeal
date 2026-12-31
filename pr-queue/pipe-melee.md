# Add opt-in `/pipemelee`: melee hits and misses and skill presses on the named pipe

Branch: `pr/pipe-melee` (10 commits on upstream `e0063d2`).

## What and why
With `/pipemelee on`, the named pipe carries a `melee` message (type 11) for:
- each melee swing the player makes, and each melee hit or miss on the player (`event: "damage"`): attacker, target,
  damage, skill type, a result word (hit, miss, block, parry, riposte, dodge, invulnerable, absorbed) and which hand swung.
  Spells, damage shields, falling, drowning and traps are left out.
  Special attacks (kick, flying kick, backstab, bash and the rest) are named by skill and carry `pressed`: true when
  they follow the player's own press of that skill, false when the server added them (Technique of Master Wu extra
  attacks, a riposte kick);
- each skill the player uses (`event: "press"`), whether or not anything shows in chat (feign death, a hide or sneak
  that fails, a taunt), including fishing, `/shield` and disciplines. A press is the moment the skill's reuse timer
  starts, which the log cannot show for skills that print nothing.

It carries what the combat chat already prints, and what the player just did, in a form an external overlay can read
without parsing the log. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> pipe_melee = {false, "Zeal", "PipeMelee", false};` in `named_pipe.h`.
  Also a "Pipe melee" checkbox on the options window General tab.
- **Cost when off:** one boolean test inside the pipe's existing incoming packet callback, and one in a new outgoing
  packet callback (`pipe_melee.get() && is_connected()`); nothing is parsed, built or written. No files are created.
- **Self-contained:** `named_pipe.cpp`/`.h`, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files and the README.
- **No automation of game actions:** read-only. The outgoing callback only looks at requests the player's own
  keypresses already sent and never blocks or changes one.
- **Nothing beyond what the client shows:** damage, who and result are the combat-chat contents; a press is the
  player's own action. The hand is inferred from the swing animation, or from the equipped weapons when no animation
  matches. No success or failure the server keeps from the player is reported.

## Commands and settings added
- `/pipemelee [on|off]` (no argument toggles); setting `PipeMelee` in `zeal.ini` (default off); options window checkbox.
- Pipe type 11 `melee`, `event: "damage"`: `source_id`, `target_id`, `source`, `target`, `direction` (`in`/`out`),
  `skill_type`, `damage`, `result`, `miss`, `hand`, `hand_src`, `special`, `pressed`, `weapon_id`, `weapon_dmg`,
  `weapon_delay`, `anim`, `t`.
- Pipe type 11 `melee`, `event: "press"`: `skill`, `skill_type`, `target_id`, `target`, `t`.
- README section under `/pipemelee`.

## Test criteria
Compile check: see QUEUE.md (fork CI).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/pipemelee` (bare) | "pipe melee is now on"; `PipeMelee=TRUE` in `zeal.ini` | PASSED (P1, round 1) |
| 2 | Stand next to a training dummy for 30 s with it on, then `/pipemelee off` for 15 s | On: type 11 for every hit and miss on the player, `direction":"in"`, with `result` hit/miss/dodge. Off: none | PASSED (P1, round 2: 29 messages in 30 s, 20 hit, 8 miss, 1 dodge; 0 with it off while the chat showed 16 lines) |
| 3 | Melee-class character attacks a mob | Type 11 `event":"damage"`, `direction":"out"`, the hand named, misses included | PASSED (P1, second test client: matched the chat) |
| 4 | Dual wield: off-hand swings | `hand":"secondary"` | PASSED (P1: a club in the off hand, with its damage and delay) |
| 5 | Monk uses flying kick, round kick, tiger claw and eagle strike | One `event":"press"` per use, then one `damage` message each with `special` naming the skill pressed and `pressed":true` | Eagle strike PASSED (10 of 10). The other three FAILED, because the server folds them into shared damage types; fixed in the newest commit, RETEST NEEDED |
| 6 | Monk with Technique of Master Wu (rank 5 forces an extra) uses specials | Extra special messages right after the pressed one, `pressed":false`, no press before them | PASSED (P8) |
| 7 | Monk feign death; non-rogue hide; non-rogue sneak | One `press` message each with `skill` set, even when nothing shows in chat | Feign death and mend PASSED (P9); hide and sneak UNTESTED |
| 8 | Taunt and kick with a target | `press` carries `target_id` and `target` | UNTESTED |
| 8b | Hit a mob that has a damage shield | Type 11 for the swings only, none for the shield's damage | UNTESTED (added 2026-12-31) |
| 8c | A mob hits the player through a rune | `result":"absorbed"` for each blow the rune takes | UNTESTED (added 2026-12-31) |
| 9 | Options window checkbox matches `/pipemelee` and prints the same chat line | Same state both ways | UNTESTED |
| 10 | `/pipemelee off`, use skills and fight | No type 11 messages | PASSED (P10: 73 s, 2,125 other messages, no type 11) |

Known limits: with "my misses" hidden in the chat filters the server sends no miss packets, so misses are then absent.
A press is the request the client sent; the server may still refuse it (a skill not ready yet), so a press is not a
success.
