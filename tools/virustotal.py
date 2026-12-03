#!/usr/bin/env python3
"""Scan the release files with VirusTotal (API v3) and report. Run BY HAND by the maintainer, after the archives are final.

    python3 tools/virustotal.py [--dir build/dist] [--version X] [--yes] [--no-upload] [--write-notes docs/releases/vX.md] [FILE ...]
    python3 tools/virustotal.py --self-test        # offline, fake HTTP layer, no key

Default files (VERSION or --version): <dir>/GTA-Stories-Recompiled-<v>-source.zip (the one release archive, for every PC system;
no -windows-source.zip bundle since 2026-12-03) and, if present, the APK: <dir>/GTA-Stories-Recompiled-<v>-android.apk, else
build/android/out/GTAStoriesRecompiled-<v>.apk. Explicit FILE arguments replace the default list (any release .zip / .apk,
a self-made -windows-source.zip too: it is scanned, but has no row in the notes).

Per file: sha256, then a LOOKUP (GET /files/<sha256>, nothing leaves this machine). Only when VirusTotal does not know the file is it
UPLOADED, and only with --yes or a "y" at the prompt: an upload gives the file to VirusTotal, which shares it with its security
vendors and shows it to its customers; it cannot be taken back. --no-upload only looks up. A non-interactive run never uploads
without --yes. Files that are not release files (generated/, .iso, .elf, libvcs_game, "personal"; an APK that holds game code) are refused.

The API key: env VT_API_KEY, else the macOS Keychain item "virustotal-api-key". It is never printed, logged or written.
Exit code: 0 all files scanned (detections are reported, a human decides), 2 API / network error, 3 no key, 4 refused file / bad usage.
Needs only the Python 3 standard library. Free tier: 4 requests/minute, 500/day (docs/VIRUSTOTAL.md).
"""
import argparse
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import time
import urllib.error
import urllib.request
import uuid
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
API = "https://www.virustotal.com/api/v3"
GUI = "https://www.virustotal.com/gui/file/"
SMALL = 32 * 1024 * 1024          # above this the upload goes to an upload_url
POLL_EVERY = 15                   # seconds
POLL_MAX = 15 * 60                # seconds
PER_MINUTE = 4                    # free tier
KEYCHAIN_SERVICE = "virustotal-api-key"
FORBIDDEN = ("generated/", "generated\\", ".iso", ".elf", "libvcs_game", "personal", "slus_")
APK_FORBIDDEN = ("libvcs_game.so", "lossless.dll", ".iso", "slus_", "/generated/")

NOTE = ("A scan result is a snapshot of what the engines said today, not proof that a file is safe (or unsafe); a verdict can change, "
        "the hash does not.")


class VTError(Exception):
    pass


class Refused(Exception):
    pass


# ---------------------------------------------------------------- HTTP layer (replaced in the self-test)

def real_http(method, url, headers, body=None):
    """(status, parsed JSON or None). Never puts the headers into an error message."""
    req = urllib.request.Request(url, data=body, method=method, headers=headers)
    try:
        with urllib.request.urlopen(req, timeout=300) as r:
            status, data = r.status, r.read()
    except urllib.error.HTTPError as e:
        status, data = e.code, e.read()
    except (urllib.error.URLError, OSError) as e:
        raise VTError("network error: %s" % getattr(e, "reason", type(e).__name__))
    try:
        return status, json.loads(data.decode("utf-8")) if data else None
    except ValueError:
        return status, None


class Client:
    def __init__(self, key, http=real_http, sleep=time.sleep, clock=time.monotonic):
        self._key = key
        self.http, self.sleep, self.clock = http, sleep, clock
        self.stamps = []

    def _pace(self):
        """At most PER_MINUTE requests in any 60 s."""
        now = self.clock()
        self.stamps = [t for t in self.stamps if now - t < 60]
        if len(self.stamps) >= PER_MINUTE:
            wait = 60 - (now - self.stamps[0]) + 0.5
            if wait > 0:
                self.sleep(wait)
        now = self.clock()
        self.stamps = [t for t in self.stamps if now - t < 60]
        self.stamps.append(now)

    def call(self, method, url, body=None, content_type=None):
        headers = {"x-apikey": self._key, "accept": "application/json", "user-agent": "vcs-release-check"}
        if content_type:
            headers["content-type"] = content_type
        delay = 30
        for attempt in range(6):
            self._pace()
            status, data = self.http(method, url, headers, body)
            if status == 429:
                print("  rate limited (429), waiting %d s" % delay)
                self.sleep(delay)
                delay = min(delay * 2, 240)
                continue
            if status in (401, 403):
                raise VTError("VirusTotal refused the key (HTTP %d)" % status)
            return status, data
        raise VTError("still rate limited after 6 tries (free tier: 4/minute, 500/day)")

    def lookup(self, sha):
        status, data = self.call("GET", "%s/files/%s" % (API, sha))
        if status == 404:
            return None
        if status != 200 or not data:
            raise VTError("lookup failed (HTTP %s)" % status)
        a = data["data"]["attributes"]
        stats = a.get("last_analysis_stats") or {}
        if not sum(stats.values()):
            return None  # known but never analysed: treat as unknown
        return {"stats": stats, "results": a.get("last_analysis_results") or {}}

    def upload(self, path):
        size = os.path.getsize(path)
        url = API + "/files"
        if size > SMALL:
            status, data = self.call("GET", API + "/files/upload_url")
            if status != 200 or not data or not data.get("data"):
                raise VTError("could not get an upload URL (HTTP %s)" % status)
            url = data["data"]
        boundary = uuid.uuid4().hex
        name = os.path.basename(path).replace('"', "")
        with open(path, "rb") as f:
            content = f.read()
        body = (("--%s\r\nContent-Disposition: form-data; name=\"file\"; filename=\"%s\"\r\n"
                 "Content-Type: application/octet-stream\r\n\r\n" % (boundary, name)).encode()
                + content + ("\r\n--%s--\r\n" % boundary).encode())
        status, data = self.call("POST", url, body, "multipart/form-data; boundary=" + boundary)
        if status != 200 or not data:
            raise VTError("upload failed (HTTP %s)" % status)
        return data["data"]["id"]

    def wait(self, analysis_id):
        waited = 0
        while True:
            status, data = self.call("GET", "%s/analyses/%s" % (API, analysis_id))
            if status != 200 or not data:
                raise VTError("analysis query failed (HTTP %s)" % status)
            a = data["data"]["attributes"]
            if a.get("status") == "completed":
                return {"stats": a.get("stats") or {}, "results": a.get("results") or {}}
            if waited >= POLL_MAX:
                raise VTError("analysis not finished after %d minutes; look at the permalink later" % (POLL_MAX // 60))
            self.sleep(POLL_EVERY)
            waited += POLL_EVERY


# ---------------------------------------------------------------- files

def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def check_release_file(path):
    """Refuse anything that is not a release file (AGENTS.md rules 1-3). Raises Refused."""
    low = os.path.abspath(path).replace("\\", "/").lower() + "/"
    for bad in FORBIDDEN:
        if bad.replace("\\", "/") in low:
            raise Refused("%s: not a release file (path contains %r)" % (path, bad))
    if not os.path.isfile(path):
        raise Refused("%s: no such file" % path)
    base = os.path.basename(path).lower()
    if not (base.endswith(".zip") or base.endswith(".apk")):
        raise Refused("%s: only the release .zip / .apk files are scanned" % path)
    if base.endswith(".apk"):
        try:
            with zipfile.ZipFile(path) as z:
                for n in z.namelist():
                    l = n.lower()
                    if any(l.endswith(f) or f in l for f in APK_FORBIDDEN) or re.search(r"lib/[^/]+/libstories_\w+\.so$", l):
                        raise Refused("%s: the APK is not runtime-only (%s inside)" % (path, n))
                for n in z.namelist():
                    if re.match(r"lib/[^/]+/libmain\.so$", n) and re.search(rb"FUN_00[0-9a-f]{6}", z.read(n)):
                        raise Refused("%s: the APK holds recompiled game functions (%s)" % (path, n))
        except zipfile.BadZipFile:
            raise Refused("%s: not a valid APK/zip" % path)


def default_files(dist, version):
    out = [os.path.join(dist, "GTA-Stories-Recompiled-%s-source.zip" % version)]
    for apk in (os.path.join(dist, "GTA-Stories-Recompiled-%s-android.apk" % version),
                os.path.join(ROOT, "build", "android", "out", "GTAStoriesRecompiled-%s.apk" % version)):
        if os.path.isfile(apk):
            out.append(apk)
            break
    return out


def kind_of(path):
    b = os.path.basename(path).lower()
    if b.endswith(".apk"):
        return "Android APK"
    if b.endswith("-windows-source.zip"):
        return None  # a self-made Windows folder, not a release file since 2026-12-03: scanned, no notes row
    if b.endswith("-source.zip"):
        return "Source archive"
    return None


# ---------------------------------------------------------------- key

def get_key(environ=os.environ, runner=subprocess.run, platform=sys.platform):
    k = (environ.get("VT_API_KEY") or "").strip()
    if k:
        return k
    if platform == "darwin":
        try:
            r = runner(["security", "find-generic-password", "-s", KEYCHAIN_SERVICE, "-w"], capture_output=True, text=True)
            if r.returncode == 0 and r.stdout.strip():
                return r.stdout.strip()
        except OSError:
            pass
    return None


NO_KEY = ("No VirusTotal API key. Set it once:\n"
          "  macOS Keychain : security add-generic-password -s virustotal-api-key -a \"$USER\" -w     (it asks for the key)\n"
          "  or per run     : export VT_API_KEY=...   (do not put it on a command line or in a file)\n"
          "The free key is under virustotal.com > your account > API key. See docs/VIRUSTOTAL.md.")


# ---------------------------------------------------------------- scanning

def confirm_upload(path, assume_yes, interactive, ask=input):
    if assume_yes:
        return True
    if not interactive:
        return False
    print("\nVirusTotal does not know %s." % os.path.basename(path))
    print("Uploading it sends the file to VirusTotal: it is shared with its security vendors, VirusTotal's customers can see and\n"
          "download it, and this cannot be taken back.")
    return ask("Upload %s? [y/N] " % os.path.basename(path)).strip().lower() in ("y", "yes")


def flagged(results):
    return sorted(n for n, r in results.items() if (r or {}).get("category") in ("malicious", "suspicious"))


def scan(client, files, assume_yes, no_upload, interactive, ask=input):
    """Returns a list of dicts: file, sha, stats, flagged, how ('lookup'|'upload'|'skipped')."""
    out = []
    for path in files:
        sha = sha256_of(path)
        print("%s\n  sha256 %s" % (os.path.basename(path), sha))
        rep = client.lookup(sha)
        how = "lookup"
        if rep is None:
            if no_upload:
                print("  not known to VirusTotal; --no-upload: not uploaded")
                out.append({"file": path, "sha": sha, "stats": None, "flagged": [], "how": "skipped"})
                continue
            if not confirm_upload(path, assume_yes, interactive, ask):
                print("  not known to VirusTotal; not uploaded (no --yes, or answered no)")
                out.append({"file": path, "sha": sha, "stats": None, "flagged": [], "how": "skipped"})
                continue
            print("  uploading ...")
            aid = client.upload(path)
            print("  uploaded; waiting for the analysis ...")
            rep = client.wait(aid)
            how = "upload"
        else:
            print("  already known to VirusTotal: using its report")
        out.append({"file": path, "sha": sha, "stats": rep["stats"], "flagged": flagged(rep["results"]), "how": how})
    return out


def report(rows):
    print("\n==== VirusTotal ====")
    for r in rows:
        print(os.path.basename(r["file"]))
        print("  sha256   %s" % r["sha"])
        if r["stats"] is None:
            print("  result   none (not uploaded)")
        else:
            s = r["stats"]
            print("  result   harmless %d, malicious %d, suspicious %d, undetected %d  (%s)"
                  % (s.get("harmless", 0), s.get("malicious", 0), s.get("suspicious", 0), s.get("undetected", 0), r["how"]))
            if r["flagged"]:
                more = " (+%d more)" % (len(r["flagged"]) - 10) if len(r["flagged"]) > 10 else ""
                print("  flagged  %s%s" % (", ".join(r["flagged"][:10]), more))
        print("  report   %s%s" % (GUI, r["sha"]))
    print("\n" + NOTE)


# ---------------------------------------------------------------- release notes

def rewrite_notes(text, rows):
    """Fill the VirusTotal permalink rows and the 'sha256: <...>' placeholders. Returns (new text, list of changes)."""
    by_kind = {}
    for r in rows:
        k = kind_of(r["file"])
        if k:
            by_kind[k] = r
    changes = []
    lines = text.split("\n")
    for i, line in enumerate(lines):
        m = re.match(r"^(- (Source archive|Android APK): )https://www\.virustotal\.com/gui/file/<[^>]*>\s*$", line)
        if m and m.group(2) in by_kind:
            new = m.group(1) + GUI + by_kind[m.group(2)]["sha"]
            lines[i] = new
            changes.append((line, new))
            continue
        m = re.match(r"^((Source archive|Android APK) sha256: )<([^>]*)>(.*)$", line)
        if m and m.group(2) in by_kind:
            r = by_kind[m.group(2)]
            named = m.group(3)
            if (".zip" in named or ".apk" in named) and os.path.basename(r["file"]) != named:
                continue  # the placeholder names another file: leave it
            new = m.group(1) + r["sha"] + m.group(4)
            lines[i] = new
            changes.append((line, new))
    return "\n".join(lines), changes


def write_notes(path, rows):
    with open(path, encoding="utf-8", newline="") as f:
        text = f.read()
    new, changes = rewrite_notes(text, rows)
    if not changes:
        print("\n%s: no placeholder rows matched; nothing changed" % path)
        return
    with open(path, "w", encoding="utf-8", newline="") as f:
        f.write(new)
    print("\n%s: %d line(s) changed" % (path, len(changes)))
    for old, nw in changes:
        print("  - " + old)
        print("  + " + nw)


# ---------------------------------------------------------------- main

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("files", nargs="*", help="release files (default: the ones in --dir for --version)")
    ap.add_argument("--dir", default=os.path.join("build", "dist"))
    ap.add_argument("--version")
    ap.add_argument("--yes", action="store_true", help="upload files VirusTotal does not know, without asking")
    ap.add_argument("--no-upload", action="store_true", help="only look up; never upload")
    ap.add_argument("--write-notes", metavar="FILE", help="fill the VirusTotal rows / sha256 placeholders of a release notes file")
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    if a.self_test:
        return self_test()
    version = a.version
    if not version:
        with open(os.path.join(ROOT, "VERSION"), encoding="utf-8") as f:
            version = f.read().strip()
    dist = a.dir if os.path.isabs(a.dir) else os.path.join(ROOT, a.dir)
    files = a.files or [f for f in default_files(dist, version) if os.path.isfile(f)]
    if not files:
        print("No release files found in %s for version %s (build them with tools/release.py, or name the files)." % (dist, version))
        return 4
    try:
        for f in files:
            check_release_file(f)
    except Refused as e:
        print("Refused: %s" % e)
        return 4
    key = get_key()
    if not key:
        print(NO_KEY)
        return 3
    interactive = sys.stdin.isatty() and sys.stdout.isatty()
    try:
        rows = scan(Client(key), files, a.yes, a.no_upload, interactive)
    except VTError as e:
        print("VirusTotal error: %s" % e)
        return 2
    report(rows)
    if a.write_notes:
        write_notes(a.write_notes, [r for r in rows if r["stats"] is not None] or rows)
    return 0


# ---------------------------------------------------------------- self-test

def self_test():
    import tempfile

    class Fake:
        def __init__(self):
            self.calls, self.known, self.script429 = [], {}, 0
            self.state = {}

        def __call__(self, method, url, headers, body=None):
            assert headers["x-apikey"] == "KEY"
            self.calls.append((method, url.replace(API, "")))
            if self.script429 and url.endswith("/files/upload_url"):
                self.script429 -= 1
                return 429, None
            p = url.replace(API, "")
            if method == "GET" and p.startswith("/files/upload_url"):
                return 200, {"data": "https://upload.example/big"}
            if method == "GET" and p.startswith("/files/"):
                sha = p.split("/")[-1]
                if sha in self.known:
                    return 200, {"data": {"attributes": {"last_analysis_stats": self.known[sha],
                                                          "last_analysis_results": {"EngineA": {"category": "malicious"},
                                                                                    "EngineB": {"category": "harmless"}}}}}
                return 404, None
            if method == "POST":
                assert b'name="file"' in body
                self.state["posted_to"] = url
                return 200, {"data": {"id": "AN1"}}
            if method == "GET" and p.startswith("/analyses/"):
                n = self.state["polls"] = self.state.get("polls", 0) + 1
                st = "completed" if n >= 2 else "queued"
                return 200, {"data": {"attributes": {"status": st, "stats": {"harmless": 60, "malicious": 0, "suspicious": 0, "undetected": 10},
                                                      "results": {}}}}
            return 500, None

    def mk(fake):
        sleeps = []
        t = [0.0]

        def sleep(s):
            sleeps.append(s)
            t[0] += s
        return Client("KEY", fake, sleep, lambda: t[0]), sleeps

    global SMALL
    with tempfile.TemporaryDirectory() as d:
        w = os.path.join(d, "GTA-Stories-Recompiled-9.9.9-windows-source.zip")
        s = os.path.join(d, "GTA-Stories-Recompiled-9.9.9-source.zip")
        for p, c in ((w, b"win"), (s, b"src")):
            with open(p, "wb") as f:
                f.write(c)
        shaw, shas = sha256_of(w), sha256_of(s)

        # 1 lookup hit: no upload
        fake = Fake()
        fake.known[shaw] = {"harmless": 50, "malicious": 1, "suspicious": 0, "undetected": 9}
        c, _ = mk(fake)
        rows = scan(c, [w], False, False, False)
        assert rows[0]["how"] == "lookup" and rows[0]["flagged"] == ["EngineA"], rows
        assert not any(m == "POST" for m, _ in fake.calls)

        # 2 unknown, non-interactive, no --yes: never uploads; --no-upload too
        fake = Fake()
        c, _ = mk(fake)
        assert scan(c, [s], False, False, False)[0]["how"] == "skipped"
        assert scan(c, [s], True, True, True)[0]["how"] == "skipped"
        assert not any(m == "POST" for m, _ in fake.calls)

        # 3 upload path with --yes (small file), polls until completed
        fake = Fake()
        c, sleeps = mk(fake)
        rows = scan(c, [s], True, False, False)
        assert rows[0]["how"] == "upload" and rows[0]["stats"]["harmless"] == 60, rows
        assert fake.state["posted_to"] == API + "/files" and POLL_EVERY in sleeps

        # 3b interactive prompt: "n" refuses, "y" uploads
        fake = Fake()
        c, _ = mk(fake)
        assert scan(c, [s], False, False, True, ask=lambda q: "n")[0]["how"] == "skipped"
        assert scan(c, [s], False, False, True, ask=lambda q: "y")[0]["how"] == "upload"

        # 4 large file: upload_url path, with a 429 back-off on the way
        fake = Fake()
        fake.script429 = 1
        c, sleeps = mk(fake)
        SMALL = 1
        try:
            rows = scan(c, [s], True, False, False)
        finally:
            SMALL = 32 * 1024 * 1024
        assert fake.state["posted_to"] == "https://upload.example/big", fake.state
        assert 30 in sleeps and rows[0]["how"] == "upload", sleeps

        # 4b pacing: never more than 4 requests inside 60 s
        fake = Fake()
        c, _sl = mk(fake)
        for _ in range(9):
            c.call("GET", API + "/files/x")
        assert len(c.stamps) <= PER_MINUTE and sum(_ for _ in _sl) > 0

        # 5 refusals
        bad = os.path.join(d, "generated")
        os.makedirs(bad)
        for p in (os.path.join(bad, "x.zip"), os.path.join(d, "game.iso"), os.path.join(d, "libvcs_game.so.zip"),
                  os.path.join(d, "personal-build.zip")):
            with open(p, "wb") as f:
                f.write(b"x")
            try:
                check_release_file(p)
            except Refused:
                continue
            raise AssertionError("not refused: " + p)
        apk = os.path.join(d, "ok.apk")
        with zipfile.ZipFile(apk, "w") as z:
            z.writestr("lib/arm64-v8a/libmain.so", b"clean")
        check_release_file(apk)
        apk2 = os.path.join(d, "gamey.apk")
        with zipfile.ZipFile(apk2, "w") as z:
            z.writestr("lib/arm64-v8a/libmain.so", b"xx FUN_00123456 xx")
        try:
            check_release_file(apk2)
            raise AssertionError("game APK not refused")
        except Refused:
            pass
        apk3 = os.path.join(d, "gamey2.apk")
        with zipfile.ZipFile(apk3, "w") as z:
            z.writestr("lib/arm64-v8a/libvcs_game.so", b"x")
        try:
            check_release_file(apk3)
            raise AssertionError("game-lib APK not refused")
        except Refused:
            pass

        # 6 notes rewrite
        notes = os.path.join(d, "v9.9.9.md")
        src = ("Windows bundle sha256: <GTA-Stories-Recompiled-9.9.9-windows-source.zip>\n"   # old row: no longer filled
               "Source archive sha256: <GTA-Stories-Recompiled-9.9.9-source.zip> (attach it)\n"
               "Source archive sha256: <GTA-Stories-Recompiled-0.0.1-source.zip> (other file: untouched)\n"
               "\nVirusTotal (one report per file)\n"
               "- Windows bundle: https://www.virustotal.com/gui/file/<sha256>\n"
               "- Source archive: https://www.virustotal.com/gui/file/<sha256 of the -source.zip>\n"
               "- Android APK: https://www.virustotal.com/gui/file/<sha256>\n"
               "- Something else stays.\n")
        with open(notes, "w", encoding="utf-8") as f:
            f.write(src)
        rows = [{"file": w, "sha": shaw, "stats": {}, "flagged": [], "how": "lookup"},
                {"file": s, "sha": shas, "stats": {}, "flagged": [], "how": "lookup"}]
        write_notes(notes, rows)
        with open(notes, encoding="utf-8") as f:
            got = f.read()
        assert "sha256: %s (attach it)" % shas in got and GUI + shas in got
        assert shaw not in got and kind_of(w) is None                    # windows-source: scanned, but no notes row
        assert "- Windows bundle: https://www.virustotal.com/gui/file/<sha256>" in got
        assert [os.path.basename(f) for f in default_files(d, "9.9.9")] == ["GTA-Stories-Recompiled-9.9.9-source.zip"]
        assert "<GTA-Stories-Recompiled-0.0.1-source.zip>" in got       # other name: untouched
        assert "- Android APK: https://www.virustotal.com/gui/file/<sha256>" in got   # no APK scanned: untouched
        assert got.endswith("- Something else stays.\n")

        # key lookup order
        assert get_key({"VT_API_KEY": " abc "}) == "abc"
        assert get_key({}, platform="linux") is None
    print("self-test ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
