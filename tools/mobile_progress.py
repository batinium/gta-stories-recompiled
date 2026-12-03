"""[android] The launcher's `@vcs {...}` progress lines for the phone tools (same protocol as tools/toolchain.py: stage,
progress, error, result). Standard library only and no side effects on import, so every phone tool can use it.

With --progress json (or VCS_PROGRESS=json) the tools print one JSON object per line prefixed `@vcs `; people read the
ordinary text between them.

Adapted from gta-sa-ps2-recomp's tools/progress.py (GPL-3.0, same author).
"""
import json
import os
import sys

EVENT_PREFIX = "@vcs "


def json_progress():
    return os.environ.get("VCS_PROGRESS") == "json"


def event(**fields):
    if json_progress():
        print(EVENT_PREFIX + json.dumps(fields), flush=True)


def stage(tag, stage_id, title):
    print("[%s] %s" % (tag, title), flush=True)
    event(stage=stage_id, title=title)


def die(tool, message, code):
    """The error event, then `tool: message` on stderr, exit code 1."""
    event(error=code, message=message)
    print("%s: %s" % (tool, message), file=sys.stderr, flush=True)
    sys.exit(1)
