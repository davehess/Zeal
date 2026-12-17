# Persistent /hidecorpse: test sheet (round 3)

**What changed since round 2:** `players` now leaves your raid's corpses visible too (round 2 showed them mid-session but
hid them after a camp; they now stay visible both ways). Typing `/hidecorpse auto <mode>` updates an open options window
straight away. Zone-in checks now run at 3, 8, 15 and 30 seconds. Rounds 1 and 2 notes follow.

This test build is official Zeal v1.5.2 plus one change: `/hidecorpse auto`. It is off until you turn it on.
Please run the cases below on Project Quarm and report each one as **pass**, **fail** (what you saw), or **skipped**.
A screenshot helps for anything that looks wrong. Copy the exact chat line Zeal prints when you type a command.

**What changed since round 1:** Zeal now hides the corpses itself (it no longer leans on the game's own `/hidecorpses`
remembering a mode), it checks again 3, 8 and 15 seconds after you zone in, and there is a new `players` mode for
other players' corpses only. A mode name Zeal does not know is now reported ("Not a mode: ...") instead of being
silently ignored.

## Install
1. Close EverQuest. Back up your `Zeal.asi` and `uifiles` folder.
2. Copy `Zeal.asi` from this zip into your EverQuest folder and merge `uifiles/` over yours.
3. Start EverQuest and log in. `/zeal version` should end in `(hidecorpse-<code>)`.
Going back: restore the backup (or install official Zeal again).

## Commands (type the mode word exactly)
- `/hidecorpse auto players`: hide other players' corpses. Yours, your group's, your raid's and all mob corpses stay
  visible.
- `/hidecorpse auto allbutgroup`: hide every corpse except yours and your group's (mobs included).
- `/hidecorpse auto all`: hide every corpse, yours included.
- `/hidecorpse auto npc`: hide mob corpses only.
- `/hidecorpse auto off`: stop. Corpses already hidden stay hidden until `/hidecorpses none` or you zone.
- `/hidecorpse auto`: show the current mode.
- Or Zeal's options window, General tab, "Hide corpses".

## Cases

**T1. Off by default**
On a fresh install, `/hidecorpse auto` prints `off`. Your `zeal.ini` has no `HideCorpseAuto` line. Corpses look exactly
as they did before this build.

**T2. Turning it on: `/hidecorpse auto players`**
Chat says `/hidecorpse auto: players (N hidden now; kept across zones and logins)`. Other players' corpses in view
disappear at once. Your own, your group's, your raid's and mob corpses stay. Camp and come back in a raid: raid
corpses are still visible.

**T3. Survives zoning (the round 1 failure)**
With `players` on, zone somewhere with player corpses. Within about 15 seconds of arriving, other players' corpses
are hidden. Note how long they were visible before hiding.

**T4. Survives camping (the round 1 failure)**
Camp to character select and log back in. Within about 15 seconds chat says
`Hide corpses (auto players) is on: /hidecorpse auto off to stop.` and other players' corpses are hidden.
`zeal.ini` has `HideCorpseAuto=4`. Repeat once after fully restarting EverQuest.

**T5. A new death**
With `players` on, when a player outside your group and raid dies near you, their corpse hides about a second later.
When a groupmate or raid member dies, their corpse stays visible. A mob you kill leaves a visible corpse.

**T6. A wrong word**
`/hidecorpse auto hidebutgroup` is accepted as `allbutgroup`; `/hidecorpse auto banana` prints `Not a mode: banana`
and changes nothing.

**T7. The other modes (optional)**
`allbutgroup`: other players' and mob corpses hidden, yours and your group's visible. `all`: everything hidden, yours
included. `npc`: mob corpses only.

**T8. Turning it off**
`/hidecorpse auto off`, then the game's `/hidecorpses none`: all corpses show again, and new deaths leave visible corpses.

**T9. Options window**
General tab, second column, "Hide corpses": it shows the current mode; choosing "Players only" does the same as
`/hidecorpse auto players`. With the window open, type `/hidecorpse auto npc`: the box changes to match at once.

**T10. Looting and rezzing still work**
Corpses you need: `/hidecorpse showlast` (unhides the last corpse Zeal hid, auto mode included; auto leaves it alone until you zone), or `/hidecorpse auto off` then
`/hidecorpses none`. A cleric can still rez a groupmate (their corpse stays visible in every mode except `all`).

**T11. No slowdown**
Frame rate with the mode off and on looks the same as official Zeal.

## Report back
Your `/zeal version`, then pass / fail / skipped for T1 to T11, with what you saw for any fail.
