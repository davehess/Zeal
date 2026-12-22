# Add `/map ring auto`: keep the tracking ring on, zone after zone

Branch: `pr/map-ring-auto` (1 commit on upstream `e0063d2`).

## What and why
`/map ring` has to be typed again after every zone, because zoning clears the ring and the tracking distance depends on the zone type.
`/map ring auto` (saved, off by default) shows one ring at your tracking distance at every zone-in and keeps it matched as the skill rises.
A ring set by hand takes over until the next zone.

## How it meets the conditions
- **Opt-in, off by default:** `ZealSetting<bool> setting_ring_auto = {false, "Zeal", "MapRingAuto", false};`.
- **Cost when off:** one boolean test per render pass. When on, one distance calculation every 2 seconds. No files.
- **Self-contained:** `zone_map.cpp`/`.h` and the README. It reuses the existing `get_tracking_distance()` formula.
- **No automation of game actions:** it draws a ring on Zeal's own map. It sends nothing and tracks nothing.
- **Nothing beyond what the client shows:** the same ring `/map ring` already draws. A character without Tracking gets no ring.

## Commands and settings added
`/map ring auto [on|off]` (no argument toggles); setting `MapRingAuto`.

## Test criteria
Compile check: PASSED (fork CI, see QUEUE.md).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | Ranger, druid or bard: `/map ring auto` | A chat line and one ring at the tracking distance | UNTESTED |
| 2 | Zone, outdoors to indoors | The ring is back by itself at the new zone's distance | UNTESTED |
| 3 | `/map ring 500`, wait 5 s, then zone | The 500 ring stays until the zone, then the automatic ring returns | UNTESTED |
| 4 | Character with no Tracking skill | "no Tracking skill, so no ring shows" | UNTESTED |
| 5 | `/map ring auto off`, restart the client | No ring; the setting is kept | UNTESTED |
