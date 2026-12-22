#!/usr/bin/env python3
"""[fork] Takes your user name, home folder and disc path out of a text before it goes into a report a player attaches to
a public issue (tools/report.py, tools/setup_report.py). Standard library only, Python 3.8+. The rules are the San Andreas
port's (gta-sa-ps2-recomp tools/bugreport.py scrub_text / scrub_ini and tools/report.py scrub_task_log), so both projects
hide the same things:

- the home folder (every spelling: as given, resolved, with / for \\) becomes ~
- any user folder, even another user's: /Users/<name> (macOS), /home/<name> (Linux), C:\\Users\\<name> (Windows, any
  drive, either slash, any case, the 8.3 short form ALICE~1 too) becomes ~
- the user name on its own (3 letters or more, not inside a longer word: "malice" stays) becomes <user>
- the disc image's path (the iso= values of the ini files, and any other path ending in .iso / .bin) becomes <disc image>
- the phone's file locations (content://, /storage, /sdcard, the app's /data folders) and e-mail addresses
- token= / password= / passwd= fields (nothing logs one; if anything did, it is gone)

Self-test: python3 tools/scrub_check.py
"""
import getpass
import json
import os
import re


def home_dirs(home=None):
    """The spellings of the home folder that may appear in a log, longest first."""
    home = home if home is not None else os.path.expanduser("~")
    out = set()
    if home and home not in ("~", "/"):
        out.add(home.rstrip("/\\"))
        out.add(os.path.realpath(home).rstrip("/\\"))
        out.add(home.replace("\\", "/").rstrip("/"))
        out.add(home.replace("\\", "\\\\").rstrip("\\"))  # as JSON writes a Windows path
    return sorted((h for h in out if len(h) > 1), key=len, reverse=True)


_USER_PATHS = [
    re.compile(r"/Users/[^/\s\"']+"),                                         # macOS
    re.compile(r"/home/[^/\s\"']+"),                                          # Linux
    re.compile(r"[A-Za-z]:[\\/]+Users[\\/]+[^\\/\s\"']+", re.IGNORECASE),     # Windows (C:\Users\alice, C:\\Users\\ALICE~1)
]

# the phone's: file locations the app can see, document links, e-mail addresses (SA: DeviceReport.java, src/debug/scrub.cpp)
_PHONE_RULES = [
    (re.compile(r"content://\S+"), "content://<file>"),
    (re.compile(r"/storage/[^\s:;,)]+"), "/storage/<file>"),
    (re.compile(r"/sdcard/[^\s:;,)]+"), "/sdcard/<file>"),
    (re.compile(r"/data/(?:user|data)/\d*/?[^\s/]+"), "<app>"),
    (re.compile(r"/data/app/[^\s:;,)]+"), "<apk>"),
    (re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}"), "<email>"),
]

_SECRET_FIELD = re.compile(r"(?i)\b(?:token|password|passwd)\b[\"']?\s*[:=]\s*[\"']?[^\s\"',;&]+")

# any other path to a disc image (a drive letter or a slash first, up to .iso / .bin)
_DISC_PATH = re.compile(r"(?:\b[A-Za-z]:)?[\\/][^\s\"'=]*?\.(?:iso|ISO|bin|BIN)\b")

# iso=, lcs_iso=, vcs_iso= ...: an ini line naming a disc image
_ISO_LINE = re.compile(r"(?im)^[ \t]*[a-z_]*iso[ \t]*=[ \t]*(\S.*?)[ \t\r]*$")


def user_name():
    try:
        return getpass.getuser()
    except Exception:  # noqa: BLE001 - no user name: nothing to replace
        return ""


def iso_paths_from(text):
    """The iso= (lcs_iso= ...) values of an ini."""
    return [m.group(1).strip().strip('"') for m in _ISO_LINE.finditer(text)]


def scrub_text(text, home=None, user=None, iso_paths=()):
    """`text` with the home folder as ~, the user name as <user>, the disc image's path as <disc image>, and the phone's
    file locations, document links, e-mail addresses and secret fields replaced."""
    user = user if user is not None else user_name()
    isos = set()
    for iso in iso_paths:
        if iso:
            isos.add(iso)
            isos.add(iso.replace("\\", "\\\\"))  # as a JSON file holds it (C:\\Users\\...)
            isos.add(json.dumps(iso)[1:-1])  # the same with non-ASCII letters as \\uXXXX
    for iso in sorted(isos, key=len, reverse=True):
        text = text.replace(iso, "<disc image>")
    text = _DISC_PATH.sub("<disc image>", text)
    for h in home_dirs(home):
        text = text.replace(h, "~")
    for rx in _USER_PATHS:
        text = rx.sub("~", text)
    if user and len(user) >= 3:
        # any case: Windows' user names are, and USERNAME's spelling can differ from the folder's
        text = re.sub(r"(?<![A-Za-z0-9])" + re.escape(user) + r"(?![A-Za-z0-9])", "<user>", text, flags=re.IGNORECASE)
    for rx, repl in _PHONE_RULES:
        text = rx.sub(repl, text)
    return _SECRET_FIELD.sub("<secret removed>", text)


def scrub_ini(text, home=None, user=None, iso_paths=()):
    """vcs.ini (launcher.ini): the iso= lines stay, as iso=<disc image> (a report should still show a disc was chosen);
    everything else scrubbed as scrub_text."""
    return scrub_text(text, home=home, user=user, iso_paths=list(iso_paths) + iso_paths_from(text))


# a task / setup log: device serials and ids, tokens, keys (SA tools/report.py _DEVICE_RX). Not for the build and game
# logs: the 40-hex rule would also take git commit ids.
_DEVICE_RX = [
    (re.compile(r"(--serial|--udid|--device|--id|-s)([ =])([^\s\"']+)"), r"\1\2<device>"),
    (re.compile(r"(\"(?:serial|udid|identifier|deviceid|device_id|ecid)\"\s*:\s*\")([^\"]+)(\")", re.IGNORECASE), r"\1<device>\3"),
    (re.compile(r"\b[0-9A-Fa-f]{8}-[0-9A-Fa-f]{16}\b"), "<device>"),
    (re.compile(r"\b[0-9a-f]{40}\b"), "<device>"),
    (re.compile(r"\b[0-9A-Fa-f]{8}(?:-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}\b"), "<device>"),
    (re.compile(r"^([A-Za-z0-9._:\-]{6,})(\s+)(device|unauthorized|offline|authorizing|no permissions)\b", re.MULTILINE), r"<device>\2\3"),
    (re.compile(r"((?:token|secret|password|passwd|passphrase|api[_-]?key|storepass|keypass|authorization)[\"']?\s*[:=]\s*[\"']?(?!Bearer\s))([^\s\"',]+)",
                re.IGNORECASE), r"\1<redacted>"),
    (re.compile(r"(Bearer\s+)\S+", re.IGNORECASE), r"\1<redacted>"),
    (re.compile(r"\bgh[pousr]_[A-Za-z0-9]{20,}\b"), "<redacted>"),
]


def scrub_task_log(text, **kw):
    """scrub_text, then device serials and ids and anything that looks like a token or a key."""
    text = scrub_text(text, **kw)
    for rx, sub in _DEVICE_RX:
        text = rx.sub(sub, text)
    return text


def is_binary(data):
    """A NUL in the first 8 KB: not a text, left as it is."""
    return b"\0" in data[:8192]


def scrub_bytes(data, ini=False, **kw):
    """A file's bytes, scrubbed when it is a text (UTF-8, odd bytes kept as they are); a binary file is returned
    untouched."""
    if is_binary(data):
        return data
    text = data.decode("utf-8", "surrogateescape")
    text = scrub_ini(text, **kw) if ini else scrub_text(text, **kw)
    return text.encode("utf-8", "surrogateescape")
