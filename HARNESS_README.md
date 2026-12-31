# Zeal test harness builds

> **Not for Project Quarm.** Harness builds are for private test servers only: a server you run yourself, on
> loopback or your own LAN. Never put one in a client that connects to Project Quarm or any other public server.
> Use the official Zeal release there.

A harness build is a normal Zeal test release with the command pipe compiled in (`ZEAL_CMD_PIPE`). The pipe lets
an automated tester send chat commands to a local test client without taking keyboard focus. Every other build
leaves it out entirely. The pipe also refuses to open unless every server in `eqhost.txt` is loopback or a private
IPv4 address and the world is not a live server. See the README section "Test harness command pipe".

## What gets built

`.github/workflows/build-harness.yml` runs every hour (and when this folder or the workflow changes). For each
target release it assembles, on branch `harness/<name>`:

1. the release's own commit, from its rolling tag (`test-all-alpha-build`, `wolfpack-beta`, ...);
2. merged with upstream `CoastalRedwood/Zeal` `main`, so new upstream releases and fixes come in on their own;
3. merged with `feat/cmd-pipe`, the command pipe. This is the only place the pipe code lives.

Then it compiles with `/DZEAL_CMD_PIPE` and publishes the zip as a prerelease:

| Release | Harness prerelease |
|---|---|
| `test-all-alpha-build` (everything) | `test-harness-build` (the name the test tools already use) |
| any other `test-<x>-build` | `test-<x>-harness` |
| `wolfpack-beta` | `wolfpack-beta-harness` |

Targets are every `test-*-build` tag updated in the last 30 days, plus the changes in `targets.txt`.

A target is rebuilt only when something it is made of changes: the release commit, upstream `main`, `feat/cmd-pipe`,
this folder or the workflow. The fingerprint is stored in the release notes.

## When a merge fails

- The one expected conflict is solved automatically: both the release and the pipe add entries to
  `pipe_data_type` in `Zeal/named_pipe.h`. `resolve_named_pipe.py` keeps the release's enum and appends
  `command_result` (14, or the next free value).
- Any other conflict, or a failed compile, stops that target only. Its previous harness release stays untouched,
  and the run summary says which merge stopped and why. Fix it on the release branch or on `feat/cmd-pipe`, and the
  next run picks it up.

## Changing the pipe

Commit to `feat/cmd-pipe` (base: the upstream release it was written on). Every harness build picks it up on the
next run. Releases that are not harness builds never contain it.
`archive/v4-cmdpipe-2026-12-12` holds an earlier, separate version of the pipe with requests not yet ported
(spawns, ops, navigation).
