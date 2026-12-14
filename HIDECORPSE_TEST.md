# Persistent /hidecorpse: test sheet

This test build is official Zeal v1.5.2 plus one change: `/hidecorpse auto`. It is off until you turn it on.
Please run the cases below on Project Quarm and report each one as **pass**, **fail** (what you saw), or **skipped**.
A screenshot helps for anything that looks wrong.

## Install
1. Close EverQuest. Back up your `Zeal.asi` and `uifiles` folder.
2. Copy `Zeal.asi` from this zip into your EverQuest folder and merge `uifiles/` over yours.
3. Start EverQuest and log in. `/zeal version` should end in `(hidecorpse-<code>)`.
Going back: restore the backup (or install official Zeal again).

## Commands
- `/hidecorpse auto allbutgroup`: hide every corpse except yours and your group's.
- `/hidecorpse auto all`: hide every corpse, yours included.
- `/hidecorpse auto npc`: hide mob corpses only.
- `/hidecorpse auto off`: stop. Corpses already hidden stay hidden until `/hidecorpses none` or you zone.
- `/hidecorpse auto`: show the current mode.

## Cases

**T0. How the game's own command behaves (no Zeal setting involved, answers a design question)**
With `/hidecorpse auto off`, type the game's own `/hidecorpses allbutgroup`. Then kill a mob, and if you can, watch a
player outside your group die. Does the NEW corpse stay visible, or is it hidden too? Then zone: are corpses visible again?

**T1. Off by default**
On a fresh install, `/hidecorpse auto` prints `off`. Your `zeal.ini` has no `HideCorpseAuto` line. Corpses look exactly
as they did before this build.

**T2. Mob corpses: `/hidecorpse auto npc`**
Mob corpses already in view disappear at once. Kill a mob: its corpse disappears about a second after it dies.
Player corpses stay visible.

**T3. Survives zoning**
With a mode on, zone. Within about 3 seconds of arriving, the corpses already in the new zone are hidden.

**T4. Survives camping**
Camp to character select and log back in (and restart EverQuest once). `/hidecorpse auto` still shows your mode, and
`zeal.ini` has a `HideCorpseAuto` line (1 all, 2 allbutgroup, 3 npc).

**T5. Everyone but my group: `/hidecorpse auto allbutgroup`**
In a group: a groupmate's corpse stays visible, your own stays visible, a player outside the group's corpse is hidden,
mob corpses are hidden. Note whether a new player corpse shows for a moment before it hides, and how long.

**T6. Everything: `/hidecorpse auto all`**
Every corpse is hidden, your own included (so set it back before you need to find yours).

**T7. Turning it off**
`/hidecorpse auto off`, then the game's `/hidecorpses none`: all corpses show again, and new deaths leave visible corpses.

**T8. Many deaths at once (a raid or a busy camp)**
With `allbutgroup` or `all` on, when several players die close together, the chat line the game prints for
`/hidecorpses` should appear at most once every 5 seconds, not once per death.

**T9. Looting still works**
Corpses you need: `/hidecorpse showlast` (unhide the last one Zeal hid), or `/hidecorpse auto off` then
`/hidecorpses none`. Looting a visible corpse works as normal. Zeal's other `/hidecorpse` options (`looted`, `npc`,
`showlast`) still do what they did.

**T10. No slowdown**
Frame rate with the mode off and on looks the same as official Zeal.

## Report back
Your `/zeal version`, then pass / fail / skipped for T0 to T10, with what you saw for any fail.
