# Add opt-in `/pipeaa`: the player's own AA ranks on the named pipe

Branch: `pr/pipe-aa` (2 commits on upstream `e0063d2`).

## What and why
With `/pipeaa on`, the pipe sends an `aa` message (type 13) listing the player's own trained AAs and ranks, as the AA window
shows them. It is checked at most every 5 seconds and sent only when the list changed, when a pipe client connected since
the last send, or when a different character logs in. An overlay can use it to know which abilities the player has
without the player opening the window. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> pipe_aa = {false, "Zeal", "PipeAA", false};` (see `named_pipe.h`). Also a
  "Pipe AA" checkbox on the General tab.
- **Cost when off:** `write_aa()` returns on its first line; with it on, one 226-entry read every 5 s and only while a pipe
  client is connected. No files.
- **Self-contained:** `named_pipe.cpp`/`.h`, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files, README and CHANGELOG.
- **No automation of game actions:** read-only.
- **Nothing beyond what the client shows:** the player's own trained ranks and the AA window's own labels. Reuse timers
  are not included.

## Commands and settings added
- `/pipeaa [on|off]` (no argument toggles); `PipeAA` in `zeal.ini` (default off); options window checkbox.
- Pipe type 13 `aa`: `[{"id", "rank", "name"?}]`, only AAs with a rank.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/pipeaa` (bare) | "pipe aa is now on"; one type 13 message follows at once | PASSED (P5) |
| 2 | Read the message | List of `{id, rank, name}` matching the AA window, e.g. Innate Strength rank 5, Innate Run Speed rank 3 | PASSED (P5) |
| 3 | `/pipeaa off` | Nothing is sent | UNTESTED: only the on path was run |
| 4 | Name table check: id 94 reads "Jam Fest" and id 192 "Ayonae's Tutelage" | Names match | UNTESTED: the name lookup assumes the label table shares `GetAbility`'s index; the names seen in P5 matched, ids 94 and 192 were not looked at (README marks `name` unverified) |
| 5 | Log in a second character | The list is resent for that character | UNTESTED for this message |
| 6 | Options window checkbox | Matches the command | UNTESTED (OPT) |
