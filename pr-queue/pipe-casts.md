# Add opt-in `/pipecasts`: who began casting, on the named pipe

Branch: `pr/pipe-casts` (3 commits on upstream `e0063d2`).

## What and why
With `/pipecasts on`, the pipe sends a `cast` message (type 12) each time another spawn begins casting: the caster's
spawn id, name and type. It is the same event as the client's "<name> begins to cast a spell." chat line, and like that
line it never says which spell. Overlays can use it to flash a "caster" cue without reading the log. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> pipe_casts = {false, "Zeal", "PipeCasts", false};`. Also a "Pipe casts"
  checkbox on the General tab.
- **Cost when off:** the packet callback returns on its first line (`if (!pipe_casts.get()) return false;`). No files.
- **Self-contained:** `named_pipe.cpp`/`.h`, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files and the README.
- **No automation of game actions:** read-only.
- **Nothing beyond what the client shows:** no spell id, name or cast time is sent. A caster the player cannot see or
  target (invisible without see invisible, untargetable, or a hidden model) is skipped, using the client's own
  `is_targetable` test. The player's own casts are not sent.

## Commands and settings added
- `/pipecasts [on|off]` (no argument toggles); `PipeCasts` in `zeal.ini` (default off); options window checkbox.
- Pipe type 12 `cast` (explicit value, so builds with other optional types agree): `{caster_id, caster_name, caster_type}`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/pipecasts on`; a level 15 caster casts at the test character | Each "begins to cast a spell." line is followed by `{"caster_id":46,"caster_name":"an undead king","caster_type":1}` | PASSED (P2) |
| 2 | `/pipecasts off`; two casts over 15 s | Chat shows 2 casts; 0 type 12 messages; back on afterwards | PASSED (P2) |
| 2b | Casts on, then off, from a second test client | Four messages for four casts; none for three | PASSED (P2) |
| 3 | An invisible caster (no see invisible) | No type 12 message | UNTESTED: needs an invisible NPC caster; covered by the `is_targetable` check only |
| 4 | Options window checkbox matches the command | Same state and chat line | UNTESTED: in-game clicks could not be driven (OPT) |
