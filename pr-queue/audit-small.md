# Fix nine small bugs found in a code audit

Branch: `pr/audit-small` (9 commits on upstream `e0063d2`, one fix each, no behaviour change beyond the fix).

## What and why
Nine small correctness fixes, mostly latent: an off-by-one read in the character output file, a dangling reference,
a vtable hook that restored the wrong bytes, delayed callbacks that could run twice, a pipe connect race that popped an
"Unhandled error" box, and a `/map marker size` command that indexed past its arguments. None adds a feature or a setting.

## Fixes
- `Vec2::operator!=` used `&&` where it needs `||`, so vectors differing in one component compared equal.
- `hook::replace_vtable` saved the slot address instead of the slot's original contents, so unhooking wrote garbage back.
- `CallbackManager::invoke_delayed` ran an entry twice when due exactly now, and called it while iterating a list the
  callback may add to.
- The character output file read one byte past `AAAbilities` (`i <= 227` over 227 entries).
- The map zoom default index clamp allowed one past the end of the 4-entry array.
- `/map marker size` with no value read `args[3]` unchecked; it now prints the usage text.
- The named pipe treated `ERROR_PIPE_CONNECTED` (a client connecting between create and connect) as an unhandled error.
- `DirectX::device` is initialised to `nullptr`.
- Non-const `Vec2::operator[]` returned a reference to a local; it now returns `x` or `y`.

## How it meets the conditions
- **Opt-in, off by default:** not a feature; no setting, command or option is added.
- **Cost when off:** no new work in any path; the changes are corrections to existing code.
- **Self-contained:** seven files, 20 insertions and 17 deletions: `callbacks.cpp`, `directx.h`, `hook_wrapper.cpp`,
  `named_pipe.cpp`, `outputfile.cpp`, `vectors.h`, `zone_map.cpp`.
- **No game automation, nothing beyond what the client shows:** none involved.

## Commands and settings added
None.

## Test criteria
Compile check: the solution builds (Release x86, C++20). PASSED on the fork CI (see QUEUE.md for the run id).

| # | Steps | Expected | Result |
|---|---|---|---|
| 1 | `/map marker size` with no number | Usage lines; no crash | PASSED (F1, 2026-12-15) |
| 2 | `/outputfile inventory` | "Outputting inventory..." and a tab-separated file with header `Location Name ID Count Slots` | PASSED (F1) |
| 3 | Zone in three times and camp once | No chat line or action repeats; no crash | PASSED (F1) |
| 4 | Restart a client while a pipe reader polls every 50 ms, connect during load | Reader connects before the first data; no error box; stays connected 2 minutes | PASSED (F1: connected 26 s before the first data, 120 s with no error, no error box in 22 screenshots) |
| 5 | `Vec2` `!=` and `[]` out of range, `DirectX::device` before init, vtable hook restore on unload | Corrected behaviour | UNTESTED: no in-game path reaches them; verified by reading the diff and the compile check |
| 6 | Map zoom default index loaded from an out-of-range `zeal.ini` value | Clamped to the last default, not one past it | UNTESTED: needs a hand-edited `zeal.ini` |
