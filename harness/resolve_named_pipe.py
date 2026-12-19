"""Resolve the one expected merge conflict when feat/cmd-pipe is merged into a test release.

Both sides add entries to `enum struct pipe_data_type` in Zeal/named_pipe.h: the release adds its own
pipe messages (melee, cast, aa, ...), the command pipe adds `command_result` inside `#ifdef ZEAL_CMD_PIPE`.
This keeps the release's file and enum as they are and appends the harness-only entry:
  command_result = 14 when the release's enum stops at 13 or below (the value the test tools read),
  otherwise the next free value.
Anything else (another conflicted file, an enum it can't read) exits non-zero so the build stops.

Usage (inside a merge that stopped on conflicts): python resolve_named_pipe.py
"""

import re
import subprocess
import sys

PATH = "Zeal/named_pipe.h"


def git(*args):
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def main():
    conflicted = [p for p in git("diff", "--name-only", "--diff-filter=U").split() if p]
    if conflicted != [PATH]:
        print(f"conflicts outside {PATH}: {conflicted}; not resolving", file=sys.stderr)
        return 1

    ours = git("show", f":2:{PATH}")  # The release's version.
    match = re.search(r"enum struct pipe_data_type\s*\{(.*?)\};", ours, re.S)
    if not match:
        print("pipe_data_type enum not found in the release's named_pipe.h", file=sys.stderr)
        return 1
    body = match.group(1)
    if "command_result" in body:
        print("release already has command_result; not resolving", file=sys.stderr)
        return 1

    # Count entries, honouring explicit "= N" values. Preprocessor lines and comments are ignored.
    text = re.sub(r"//[^\n]*|/\*.*?\*/", "", body, flags=re.S)
    text = "\n".join(line for line in text.splitlines() if not line.strip().startswith("#"))
    value = -1
    for entry in (e.strip() for e in text.split(",")):
        if not entry:
            continue
        name, _, explicit = entry.partition("=")
        value = int(explicit.strip(), 0) if explicit.strip() else value + 1
    command_result = max(14, value + 1)

    new_body = (
        body.rstrip()
        + "\n#ifdef ZEAL_CMD_PIPE\n  ,\n"
        + f"  command_result = {command_result}  // Harness build only: reply to a command sent on the command pipe.\n"
        + "#endif\n"
    )
    resolved = ours[: match.start(1)] + new_body + ours[match.end(1):]
    with open(PATH, "w", encoding="utf-8", newline="") as f:
        f.write(resolved)
    git("add", PATH)
    print(f"{PATH}: kept the release's enum and added command_result = {command_result} for the harness")
    return 0


if __name__ == "__main__":
    sys.exit(main())
