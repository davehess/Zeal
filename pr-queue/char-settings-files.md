# Add opt-in `/zeal charfile`: keep per-character settings in `<Name>_zeal.ini`

Branch: `pr/char-settings-files` (2 commits on upstream `e0063d2`).

## What and why
Zeal keeps every character's per-character settings in one `zeal.ini`, in sections named `<Section>_<Name>`. That file grows
with every alt and is awkward to copy between machines. `/zeal charfile on` moves only the settings Zeal already stores per
character into `<Name>_zeal.ini` beside it. Settings shared by all characters stay in `zeal.ini` either way. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `CharacterSettingsFile` in `zeal.ini` is absent/false by default; with it off every read and
  write goes where it does today.
- **Cost when off:** one cached integer test per settings read or write; `zeal.ini` is read as before. **No file is created**
  unless the player turns it on, and the per-character file is created on first use by copying the character's current values
  (old copies are never deleted).
- **Self-contained:** `zeal_settings.cpp`/`.h`, `zeal.cpp` (the command and its chat reply), README.
- **No automation of game actions:** none involved.
- **Nothing beyond what the client shows:** none involved.

## Commands and settings added
- `/zeal charfile [on|off]`; reply "Character settings file (<Name>_zeal.ini) enabled." plus "Only per character settings
  move; shared settings stay in zeal.ini."
- Setting `CharacterSettingsFile` in the `[Zeal]` section of `zeal.ini`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md). In-game rows use `/petauto notaunt` as the per-character setting, so they need
the pet-taunt-off branch (or any other per-character setting) on top.

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | Default install | No `<Name>_zeal.ini`; settings behave as before | UNTESTED as a clean install (the test client had been used with it on) |
| 2 | `/zeal charfile on` | "Character settings file (<Name>_zeal.ini) enabled." and "Only per character settings move; shared settings stay in zeal.ini."; the file is created with `[CharacterSettings] Migrated=TRUE` | PASSED (C1, round 2) |
| 3 | Character A sets a per-character option; character B turns charfile on and reads it | A's file holds the key; B reports the default; shared `zeal.ini` has no key for it | PASSED (C1, round 2: `AutoPetTauntOff=TRUE` only in A's file, B reads OFF) |
| 4 | Shared settings (e.g. hide corpses) while on | Still written to `zeal.ini` | Observed in C1 (round 1: they landed in the shared `[Zeal]` section); that is the documented behaviour, not a separate pass |
| 5 | `/zeal charfile off` after use | Reads and writes return to `zeal.ini`; the character file is kept | UNTESTED |
| 5b | `/zeal charfile on` from a second test client | `<Name>_zeal.ini` holds only the per-character key; `zeal.ini` unchanged | PASSED (C1) |
| 6 | Copy `<Name>_zeal.ini` to another machine | Settings follow the character | UNTESTED |
