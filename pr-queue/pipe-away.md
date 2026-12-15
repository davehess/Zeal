# Add opt-in `/pipeaway`: mark out-of-zone group and raid members on the pipe

Branch: `pr/pipe-away` (1 commit on upstream `e0063d2`).

## What and why
The pipe's `group` message leaves out a member who is not in the zone, so a consumer cannot tell a member who zoned from
one who left the group. With `/pipeaway on`, such a member is sent as `{"name": ..., "in_zone": false}`, and every `group`
and `raid` entry carries `in_zone`. With it off the output is exactly what it is today.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> pipe_away = {false, "Zeal", "PipeAway", false};`. Also a "Pipe out-of-zone"
  checkbox on the General tab.
- **Cost when off:** one boolean test in the loops that already build the `group` and `raid` messages. No files.
- **Self-contained:** `named_pipe.cpp`/`.h`, `ui_options.cpp`, the two `EQUI_Tab_General.xml` files, README and CHANGELOG.
- **No automation of game actions:** read-only.
- **Nothing beyond what the client shows:** group and raid windows already list these members; the entry carries only
  the name and the in-zone flag.

## Commands and settings added
- `/pipeaway [on|off]` (no argument toggles); `PipeAway` in `zeal.ini` (default off); options window checkbox.
- `in_zone` field on `group` (type 6) and `raid` (type 5) entries while on.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | Default: group with a member in another zone | Group message omits that member (unchanged) | PASSED (P3: with it off the group message was `[]`) |
| 2 | `/pipeaway on`, group with a second character, send it to another zone | Next group message holds `{"in_zone":false,"name":"<member>"}`; while in zone the entry has `in_zone:true` | PASSED (P3) |
| 3 | `/pipeaway off` | "pipe out-of-zone members is now off"; group message returns to omitting the member | PASSED (P3) |
| 4 | Raid of several players, a member zones out | Raid entry keeps its roster fields and gains `in_zone:false` | UNTESTED: no raid was available (the run used a two-character group) |
| 5 | Options window checkbox | Matches the command | UNTESTED: in-game clicks could not be driven (OPT) |

Observation, probably unrelated to this change: while the member was in the zone its `zone_id` read 0 (expected 77). Not
changed here.
