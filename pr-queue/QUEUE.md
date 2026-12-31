# Upstream PR queue for CoastalRedwood/Zeal (updated 2026-12-31; nothing posted upstream)

Base for every branch: `upstream/main` = `e0063d2`, still the newest commit on 2026-12-31, so no rebase is owed. Branches live on the fork
as `pr/<name>`; the PR text is `<name>.md` in this folder. The compile check is `ci/pr-<name>` (Release x86, C++20).

| Order | Branch | Tip | Commits | Compile run | State |
|---|---|---|---|---|---|
| 1 | `pr/audit-small` | 1bd71b6 | 9 | 49582721087 | **Ready** |
| 2 | `pr/pipe-run-speed` | 9ed146c | 3 | 49583520573 | **Ready** |
| 3 | `pr/pipe-target-of-target` | b6cd7fa | 3 | 49583603151 | **Ready** |
| 4 | `pr/keepsize` | a631a10 | 1 | 49595471461 | **Ready** |
| 5 | `pr/pipe-casts` | abcc5aa | 4 | 52991959258 | Needs retest: ordinary casts, fishing, dragon breath |
| 6 | `pr/pipe-away` | 5618d3c | 2 | 49583495322 | **Ready** |
| 7 | `pr/char-settings-files` | c115637 | 2 | 49584747611 | **Ready** |
| 8 | `pr/keep-last-charge` | de417cf | 7 | 49595210988 | **Ready** (trimmed to potions and expendables) |
| 9 | `pr/pipe-map-ring` | 4cc61a6 | 1 | 50456655531 | Needs a first in-game test (2 minutes) |
| 10 | `pr/map-ring-auto` | 657e1dc | 1 | 50456469137 | Needs a first in-game test (a tracking class) |
| 11 | `pr/hidecorpse-persist` | 2e58e37 | 10 | 52991980805 | Needs retest: `all` keeps your own corpse, options dropdown, raid pause |
| 12 | `pr/pipe-melee` | 744bff1 | 10 | 52991969351 | Needs retest: rune, damage shield, flying kick, round kick, tiger claw |
| 13 | `pr/pipe-aa` | aedeae5 | 3 | 49583580623 | Needs test: AA ids 94 and 192, off switch |
| 14 | `pr/pipe-file` | 77e51d2 | 6 | 51144835335 | Built and measured. Post last: about 250 MB an hour in `fast` is the likeliest objection |
| - | `pr/summon-filter` | b84e326 | 4 | 49595706483 | Keep on the fork: acts without a click |
| - | `pr/pet-taunt-off` | 9710f51 | 8 | 50497765118 | Keep on the fork: sends pet commands |

Compile runs for 2, 3, 6 and 13 are from before their last commit, which only removes a `CHANGELOG.md` edit.

## Changed on 2026-12-31
- `pipe-casts`: no message for a fishing line, a dragon breath effect or an invalid spell; the text no longer claims an exact match
  with the chat line. **Back from Ready to retest.**
- `pipe-melee`: blows a rune takes are reported as `absorbed`; damage shields, falling, drowning and traps are no longer reported.
- `hidecorpse-persist`: `all` leaves your own corpse visible.
- Test build of the three together: branch `test-pr-fixes`, built with the command pipe on `harness/test-pr-fixes` (the zip is an
  artifact of the run, private test servers only). Not for posting.

## Changed on 2026-12-22
- `pipe-melee`: brought over the fix for flying kick, round kick, tiger claw and Instill Doubt, which was only on `feat/pipe-melee`.
- `pipe-file`: the printed size is now "at its size now", not "at most" (it was about 3.6 times too low), and the missing-folder message no
  longer says `/log` creates the folder.
- Seven branches no longer touch `CHANGELOG.md`; the maintainer writes it at release.
- New text for `keepsize`, `map-ring-auto` and `pipe-map-ring`; `keep-last-charge` rewritten for the trimmed version.
- Results from the second test client (2026-12-15 and 16) added to six files.

## Before posting
1. **One pipe PR at a time.** Most of them change the same lines of `named_pipe.cpp` or the General tab, so the next needs a rebase after a
   merge. `keepsize` and `keep-last-charge` also conflict with each other.
2. Post 1 first: nine fixes, 20 lines, no new feature.
3. The options-window checkboxes have been clicked on none of these branches. The PR texts say so.

## Tests owed (private test server)
- `pipe-casts` rows 3b and 3c, `pipe-melee` rows 5, 8b and 8c, `hidecorpse-persist` rows 2, 11b, 12 and 14, `pipe-map-ring` and `map-ring-auto` all rows, `pipe-aa` rows 3 and 4.
