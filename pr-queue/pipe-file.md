# Add opt-in `/pipefile`: a once-a-second snapshot of the pipe's data in `Logs/`

Branch: `pr/pipe-file` (5 commits on upstream `e0063d2`).

## What and why
A web page cannot open a named pipe, but Chrome and Edge can read a folder the player picks. With `/pipefile on`, Zeal
mirrors what the pipe already sends into one JSON file, `Logs/zeal_live_<CharacterName>.json` (latest `player`, `raid`,
`group`, `gauges` and `labels`, plus the last 40 death, item, spell and consider events), so a browser overlay needs no helper
program. Chat and log lines are never included. Off by default.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> pipe_file = {false, "Zeal", "PipeFile", false};` and `PipeFileFast`
  (default off). Also a "Pipe to file" checkbox on the General tab.
- **Cost when off:** nothing is built or written and **no file is created**; `/pipefile off` and camping to character select
  delete the file. When on, it writes only when something changed, at most once a second (`fast`: 4 a second); the file is
  held open, flagged temporary and rewritten in place without a flush, so Windows keeps it in cache where it can. Turning it
  on prints the most it could write in an hour, and warns if the EverQuest drive is a hard disk (seek-penalty query, no
  admin rights). A failed write is not retried for 10 seconds.
- **Self-contained:** `named_pipe.cpp`/`.h`, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files, README and CHANGELOG.
  It creates nothing but the one file, and only inside an existing `Logs` folder (if there is none it says so once and writes
  nothing).
- **No automation of game actions:** read-only.
- **Nothing beyond what the client shows:** the same data the pipe already sends; chat and log lines (types 0 and 4) are
  left out.

## Commands and settings added
- `/pipefile [on|fast|off]` (no argument toggles); `PipeFile` and `PipeFileFast` in `zeal.ini` (default off); options window
  checkbox.
- File `Logs/zeal_live_<name>.json`: `v, zeal, character, at, seq, player, raid, group, gauges, labels, events`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | Fresh install, `Logs` folder absent, `/pipefile on` | "pipe file is on, once a second", then one line "Pipe file: no Logs folder yet..."; no folder or file created; line not repeated | PASSED (PF1, round 2) |
| 2 | Create `Logs`, wait | File appears within a second; "Pipe file on: Logs/zeal_live_<name>.json, about 16 MB an hour at most..." | PASSED (PF1, round 2); no hard-disk warning on an NVMe drive, as intended |
| 3 | Read the file repeatedly while standing still | Valid JSON every read; `seq` rises about 1 a second; about 5.5 KB; keys `at, character, events, gauges, group, labels, player, raid, seq, v, zeal` | PASSED (PF2: 0 parse errors, seq 11 to 31 in 20 s) |
| 4 | `/pipefile fast`, then `/pipefile on` | 4 writes a second, then back to 1 | PASSED (PF2: 60 changes in 15 s) |
| 5 | `/pipefile off` | File deleted; `on` recreates it | PASSED (PF4) |
| 6 | Camp to character select, enter another character | First file deleted at character select; the second character's file appears; never both | PASSED (PF4, round 2: deleted 09:34:40, new file 09:34:59) |
| 7 | Physical disk writes over a minute (Resource Monitor, eqgame.exe) | Small and flat | UNTESTED: needs a person at the Windows GUI (PF3). A proxy showed the file at about 7 KB and at most 0.44 MB a minute of logical writes |
| 8 | Hard disk drive warning | Chat warns about stutter | UNTESTED: no spinning disk available (PF1 ran on an NVMe SSD) |
| 9 | A web page reads the file through the folder picker | Page updates live | UNTESTED: needs a person (PF5); the file's validity was checked in row 3 |
| 10 | Options window checkbox | Matches the command | UNTESTED (PF6) |
| 11 | Unload Zeal / exit the game | File deleted | UNTESTED |
