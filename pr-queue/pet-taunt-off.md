> **Not for posting (recommended).** It sends pet commands for the player. It stays in the fork build.

# Add opt-in `/petauto`: standing orders for a new pet (taunt off, hold, dismiss a familiar)

Branch: `pr/pet-taunt-off` (7 commits on upstream `e0063d2`). **Open question for the maintainer: see the automation line below. The branch name predates the scope; it started as taunt-off only.**

## What and why
Summoned pets are created taunting, and every pet-class player turns taunt off by hand each time a pet is summoned or comes
back after a zone. `/petauto notaunt on` sends the "taunt off" order about a second after the pet appears, and again after each
zone-in. Two more orders ride the same mechanism: `hold` (sends hold; the server only honours it with the Pet Discipline AA) and
`famdismiss` (sends "get lost" to a wizard familiar, only while a familiar buff is up so it never dismisses another pet). All
off by default and saved per character.

## How it meets the conditions
- **Opt-in, off by default:** `AutoPetTauntOff`, `AutoPetHold`, `AutoPetFamiliarDismiss` are `{false, "Zeal", ..., true}` (per
  character).
- **Cost when off:** the main-loop callback reads the player's pet id; with all three off it marks the pet done and returns,
  so a pet costs one comparison once. No files.
- **Self-contained:** new `pet_auto.cpp`/`.h`, project file entries, `zeal.cpp`/`.h`, README.
- **No automation of game actions: not met as written, flagged for the maintainer.** The point of the feature is that Zeal
  sends the player's pet command for them, once per pet, without a keypress. It sends only the three commands above, only
  when the player has turned the matching setting on, and the commands are ones the client's own pet window can send.
  If automation is out of scope, this PR should not be posted.
- **Nothing beyond what the client shows:** it uses the client's own pet id and buff list.

## Commands and settings added
- `/petauto`: bare shows the state; `notaunt|hold|famdismiss [on|off]` (no argument toggles).
- Settings (per character): `AutoPetTauntOff`, `AutoPetHold`, `AutoPetFamiliarDismiss`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/petauto` | "Pet auto: notaunt OFF, hold OFF, famdismiss OFF" | PASSED (T1) |
| 2 | `/petauto notaunt on`; a pet is given to a caster | The pet says "No longer taunting attackers, Master." about a second later with no input | PASSED (T1, GM-made pet) |
| 3 | Per-character storage with `/zeal charfile on`: one character on, a second off | Second character reads notaunt OFF; only the first character's file holds `AutoPetTauntOff` | PASSED (C1, round 2; needs the char-settings-files PR for this row) |
| 4 | Zone with a pet | The order is sent again after the zone-in | UNTESTED |
| 5 | `hold` with and without the Pet Discipline AA; charmed pet; `famdismiss` with a wizard familiar | As described in the README | UNTESTED: needs a person with those characters |
