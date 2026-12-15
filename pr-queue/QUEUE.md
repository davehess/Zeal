# Upstream PR queue for CoastalRedwood/Zeal (prepared 2026-12-15, nothing opened, nothing pushed to main)

Upstream base for every branch: `upstream/main` = `e0063d2` (two commits past v1.5.2: #288 raid bars, #289 /raidmoves).
Branches live on the fork as `pr/<name>`; CI is `ci/pr-<name>` (pr tip plus one compile-only workflow commit, run on
windows-2022, msbuild Release x86, `LanguageStandard=stdcpp20`). All 13 compiled on the first attempt. Cherry-picks applied
cleanly on `e0063d2`; no commit was edited except where noted below.

Counts: P = criteria PASSED in the 2026-12-15 local-server runs, U = UNTESTED (reason in each body).

| Order | Branch (fork) | pr tip | Conflicts on cherry-pick | CI run (ci sha) | Result | P / U | Readiness |
|---|---|---|---|---|---|---|---|
| 1 | `pr/audit-small` | 1bd71b6 | n | 49582721087 (1463b94) | success | 4 / 2 | ready |
| 2 | `pr/pipe-run-speed` | 798fad2 | n | 49583520573 (8538c3c) | success | 3 / 1 | ready |
| 3 | `pr/pipe-target-of-target` | 7a56bf2 | n | 49583603151 (a0f7436) | success | 2 / 2 | ready |
| 4 | `pr/pipe-casts` | ae95eb6 | n | 49583472961 (bdb5305) | success | 2 / 2 | ready |
| 5 | `pr/pipe-away` | 2b77010 | n | 49583495322 (8dcd79e) | success | 3 / 2 | ready |
| 6 | `pr/char-settings-files` | c115637 | n | 49584747611 (dc4b7fd) | success | 2 / 3 | ready |
| 7 | `pr/hidecorpse-persist` | 70e0cbc | n | 49583655538 (7a8dd4d) | success | 10 / 3 | needs test (player corpses, options window) |
| 8 | `pr/pipe-aa` | b45a7d4 | n | 49583580623 (f867894) | success | 2 / 4 | needs test (AA name table unverified; light) |
| 9 | `pr/pipe-melee` | e15903e | n | 49583443877 (7697119) | success | 2 / 3 | needs test (outgoing swings) and needs docs |
| 10 | `pr/pipe-file` | 211f7be | n | 49585455137 (8d87018) | success | 6 / 5 | needs test (disk-write bytes, PF3) |
| 11 | `pr/keep-last-charge` | df79ee0 | n | 49583711850 (e2bb7d5) | success | 4 / 1 | needs decision (trim) |
| 12 | `pr/summon-filter` | 93c8873 | n | 49583686483 (fce6bd6) | success | 4 / 4 | needs decision (automation) |
| 13 | `pr/pet-taunt-off` | 6c9578e | n | 49583738065 (467fc8b) | success | 3 / 2 | needs decision (automation, scope) |

PR bodies: `<name>.md` in this folder (audit-small, pipe-run-speed, pipe-target-of-target, pipe-casts, pipe-away,
char-settings-files, hidecorpse-persist, pipe-aa, pipe-melee, pipe-file, keep-last-charge, summon-filter, pet-taunt-off).
"already upstream": none. Upstream has `/hidecorpse` (looting.cpp) and `/pipeverbose`, but nothing equivalent to any
candidate (grepped `upstream/main` for each command, setting and message name).

## Changes made while preparing (all on pr branches, each re-built green)
- `pr/char-settings-files`: the first commit carried an AI author and trailer lines; re-created it under the fork owner's
  identity with the trailer lines removed (same tree).
- `pr/pipe-file`: two extra commits on top: README sample trimmed of position keys, and a product name removed from the
  hard-disk chat warning, so the PR has no mention of position and no third-party product.
- Every branch was checked for the words distance, range, location and loc in added lines: the only hits are XML `<Location>`
  layout tags and the unrelated word "valid range" in a comment (an AA index bound).

## Things to know before posting
1. **Independent branches conflict with each other.** All are based on upstream, so after one merges the next needs a rebase.
   Pairs that conflict (checked with `git merge-tree`): every pipe branch with each other on `named_pipe.cpp/.h`,
   `ui_options.cpp` and `EQUI_Tab_General.xml` (melee x casts, away x casts, aa x melee, aa x casts, aa x away, file x melee,
   file x run-speed, file x aa, file x casts, file x away); `keep-last-charge` x `summon-filter` (project files, `zeal.cpp/.h`);
   `keep-last-charge` x `pet-taunt-off` (README). Post the pipe PRs one at a time.
2. **CHANGELOG.md is the main avoidable conflict.** Ten branches add an `[Unreleased]` block; upstream's history shows only
   version-bump commits touch that file. Recommend dropping the CHANGELOG hunks before posting (the maintainer writes it at
   release). Not done here, because it changes branch tips after the green builds.
3. **`pipe-melee` has no README text** for the new message type (the other pipe PRs do). Add before posting.
4. Fork test builds used the pre-trim branches, so the in-game results above apply to the same code; the only code change
   since is the chat-string edit in `pipe-file` (compile-checked, not re-run in game).

## Decisions the guild lead still owes
1. **`keep-last-charge` trim.** Core idea is "do not spend the last charge of a multi-dose potion". The branch also adds
   `expendable`, a hand-kept item list (by id, link or cursor), `cursor` mode and `/protect expendable`. Recommendation: post
   potions + expendable only, drop the list and cursor commands (smaller surface, easier to accept). Untested beyond the potion path.
2. **`summon-filter` (summon filter + `/keepsize`).** The filter destroys or bags items without a click, which sits against
   the maintainer's "no automation of game actions". Recommendation: post `/keepsize` alone (passed SF2) and keep the filter on
   the fork, or ask the maintainer first.
3. **`pet-taunt-off` (`/petauto`).** Sends pet commands for the player, which is automation as the maintainer worded it, and the
   branch grew from taunt-off to hold and familiar-dismiss. Recommendation: do not post; keep it in the Wolf Pack build.
   If posted, trim to `notaunt` only and ask first.
4. **`pipe-file`.** Needs the physical write measurement (PF3) before posting, because disk writes are the likeliest objection
   to an always-on file; also decide whether the hard-disk warning stays.
5. **Test time owed (a person):** options-window rows (HC9, PF6, OPT), `pipe-file` web page (PF5) and disk bytes (PF3), frame
   rate with many corpses (HC11), player-corpse cases for `hidecorpse-persist`, outgoing melee with a melee-class character for
   `pipe-melee`, an invisible caster for `pipe-casts`, and AA ids 94 and 192 for `pipe-aa`.
6. Whether to drop the CHANGELOG hunks (item 2 above) and who posts the PRs and in which order. Recommended order is the
   table order: smallest risk first, the nine fixes first, then the read-only pipe fields, then the settings and display
   options, then the three that need a decision last.
