#!/usr/bin/env python3
"""Headless check of tools/update.py for a source install (no network, no game): python3 tools/update_source_check.py

Builds a fake v1 install folder and v1 / v2 source zips by hand, serves them through a monkeypatched latest() and
download(), and checks: check says newer; apply with the right checksum replaces, adds and removes files and keeps build/,
generated/, deps/ and the player's own files; a missing or wrong checksum, an unsafe zip (../, absolute path, symlink,
a file the list doesn't name), a failure halfway and RecompLauncher's mode change nothing; a git clone and a Windows release
folder behave as before; latest() takes the highest version, not the first in GitHub's list.
The Windows bundle (RELEASE.json "platform": "windows-source", tools/release.py --platform windows-source) is a source
install too: it updates from the -source.zip (never its own -windows-source.zip), keeps python/ and deps/, says when deps/
is stale; and the bundle's staging (release_windows_source, Python and libraries faked) has no launcher exe.
"""
import contextlib
import hashlib
import io
import json
import os
import shutil
import stat
import sys
import tempfile
import unittest
import zipfile
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import toolchain as tc  # noqa: E402
import release  # noqa: E402
import update  # noqa: E402

REPO = tc.RELEASE_REPOSITORY


def v1_files():
    return {"VERSION": "1.0.0\n", "start.sh": "#!/bin/sh\necho v1\n", "tools/a.py": "a1\n", "tools/old.py": "old\n",
            "src/main.cpp": "int main(){}\n"}


def v2_files():
    return {"VERSION": "2.0.0\n", "start.sh": "#!/bin/sh\necho v2\n", "tools/a.py": "a2\n", "tools/new.py": "new\n",
            "src/main.cpp": "int main(){}\n"}  # old.py gone, new.py added, a.py changed, main.cpp the same


def make_zip(path, version, files, extra=(), release=None, listed=None, platform="source"):
    """A source zip as tools/release.py writes it: one folder, the files, RELEASE.json (files + RELEASE.json)."""
    top = "GTA-Stories-Recompiled-%s-source/" % version
    names = sorted(files) + ["RELEASE.json"]
    manifest = {"version": version, "repository": REPO, "commit": "", "platform": platform,
                "files": sorted(files) + ["RELEASE.json"] if listed is None else listed}
    manifest.update(release or {})
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for n in names:
            info = zipfile.ZipInfo(top + n, (2026, 1, 1, 0, 0, 0))
            body = json.dumps(manifest) if n == "RELEASE.json" else files[n]
            info.external_attr = (0o100755 if n.endswith(".sh") else 0o100644) << 16
            z.writestr(info, body)
        for name, body, attr in extra:
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            info.external_attr = attr << 16
            z.writestr(info, body)
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def write_tree(root, files):
    for n, body in files.items():
        p = os.path.join(root, *n.split("/"))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, "w", encoding="utf-8", newline="") as f:
            f.write(body)


def snapshot(root):
    """Every file under root except the update's own scratch folder: {relative path: bytes}."""
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            p = os.path.join(d, f)
            rel = os.path.relpath(p, root).replace(os.sep, "/")
            if not rel.startswith("build/update/"):
                with open(p, "rb") as fh:
                    out[rel] = fh.read()
    return out


class SourceUpdate(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="vcs-update-check-")
        self.root = os.path.join(self.tmp, "install")
        self.zips = os.path.join(self.tmp, "zips")
        os.makedirs(self.zips)
        self.install(v1_files(), "1.0.0")
        self.mine = None
        self.patches = [
            mock.patch.object(tc, "ROOT", self.root),
            mock.patch.object(update, "RELEASE_JSON", os.path.join(self.root, "RELEASE.json")),
            mock.patch.object(update, "UPDATE_DIR", os.path.join(self.root, "build", "update")),
            mock.patch.dict(os.environ, {"VCS_PROGRESS": "json"}),
            mock.patch.object(update, "download", self.fake_download),
            mock.patch.object(update, "fetch_digest", self.fake_digest),
            mock.patch.object(update.deps, "check", self.fake_deps_check),
        ]
        self.deps_result = []  # what tools/deps.py check would say about deps/ against the new source's pins
        self.deps_asked = []
        os.environ.pop("RECOMPLAUNCHER", None)
        for p in self.patches:
            p.start()
        self.served = {}  # url -> path of a zip; digests: url -> hex text
        self.digests = {}
        self.found = None

    def tearDown(self):
        for p in reversed(self.patches):
            p.stop()
        shutil.rmtree(self.tmp, ignore_errors=True)

    # the install folder: v1's files, RELEASE.json for it, and what a player has: a build, generated code, deps, own files
    def install(self, files, version, platform="source"):
        write_tree(self.root, files)
        with open(os.path.join(self.root, "RELEASE.json"), "w", encoding="utf-8") as f:
            json.dump({"version": version, "repository": REPO, "commit": "", "platform": platform,
                       "files": sorted(files) + ["RELEASE.json"]}, f)
        write_tree(self.root, {"build/release/game.bin": "BUILT", "generated/g.cpp": "GEN", "generated-lcs/g.cpp": "GENL",
                               "deps/lib/x.h": "DEP", "python/python.exe": "PY", ".vcs-build-dir": "D:/b\n",
                               "launcher.ini": "[x]\n", "my game.iso": "ISO", "GTAStoriesLauncher.exe": "EXE",
                               "notes.txt": "mine\n", "tools/my_extra.py": "mine too\n"})

    def fake_deps_check(self, folder, platform=None):
        self.deps_asked.append(platform)
        return self.deps_result

    def fake_download(self, url, out):
        os.makedirs(os.path.dirname(out), exist_ok=True)
        shutil.copyfile(self.served[url], out)

    def fake_digest(self, url):
        text = self.digests.get(url, "")
        want = update.parse_digest(text)
        if not want:
            tc.fail("the release's .sha256 file is empty or not a SHA-256 digest: nothing was changed", "network")
        return want

    def offer(self, path, digest="auto", version="2.0.0"):
        """Serve `path` as the newest source release; digest: hex text, "auto" (its own), or None (no .sha256 asset)."""
        url = "https://example.invalid/" + os.path.basename(path)
        self.served[url] = path
        sha = ""
        if digest is not None:
            sha = url + ".sha256"
            self.digests[sha] = (update.file_digest(path) + "  x\n") if digest == "auto" else digest
        self.found = {"version": version, "url": "https://example.invalid/r", "zip": url, "sha256": sha}
        return mock.patch.object(update, "latest", lambda repo, suffix=None: self.found if suffix == update.SOURCE_SUFFIX else None)

    def run_tool(self, fn, *args, **kw):
        """(exit text or None, events, stdout) of a call that may stop with tc.fail."""
        out = io.StringIO()
        error = None
        with contextlib.redirect_stdout(out):
            try:
                fn(*args, **kw)
            except SystemExit as e:
                error = str(e.code)
        events = [json.loads(line[len(tc.EVENT_PREFIX):]) for line in out.getvalue().splitlines()
                  if line.startswith(tc.EVENT_PREFIX)]
        return error, events, out.getvalue()

    def v2_zip(self, name="v2.zip", **kw):
        path = os.path.join(self.zips, name)
        make_zip(path, "2.0.0", kw.pop("files", v2_files()), **kw)
        return path

    # ---- tests

    def test_check_says_newer(self):
        with self.offer(self.v2_zip()):
            err, events, _ = self.run_tool(update.check)
        self.assertIsNone(err)
        last = events[-1]
        self.assertTrue(last["newer"])
        self.assertEqual((last["current"], last["latest"]), ("1.0.0", "2.0.0"))

    def test_check_up_to_date(self):
        with self.offer(self.v2_zip(), version="1.0.0"):
            _, events, _ = self.run_tool(update.check)
        self.assertFalse(events[-1]["newer"])

    def test_apply_good(self):
        zp = self.v2_zip()
        before = snapshot(self.root)
        with self.offer(zp):
            err, events, text = self.run_tool(update.apply)
        self.assertIsNone(err, text)
        after = snapshot(self.root)
        self.assertEqual(after["tools/a.py"], b"a2\n")
        self.assertEqual(after["tools/new.py"], b"new\n")
        self.assertEqual(after["VERSION"], b"2.0.0\n")
        self.assertNotIn("tools/old.py", after)  # listed by v1, not by v2
        self.assertEqual(json.loads(after["RELEASE.json"])["version"], "2.0.0")
        for kept in ("build/release/game.bin", "generated/g.cpp", "generated-lcs/g.cpp", "deps/lib/x.h", "python/python.exe",
                     ".vcs-build-dir", "launcher.ini", "my game.iso", "GTAStoriesLauncher.exe", "notes.txt",
                     "tools/my_extra.py", "src/main.cpp"):
            self.assertEqual(after[kept], before[kept], kept)
        self.assertTrue(os.access(os.path.join(self.root, "start.sh"), os.X_OK) or os.name == "nt")
        done = events[-1]
        self.assertEqual((done["version"], done["restart"], done["rebuild_launcher"]), ("2.0.0", False, True))
        self.assertIn("Run start-windows.bat (or ./start.sh) to rebuild the launcher, then Update the build in the launcher.",
                      text)
        self.assertFalse(os.path.exists(os.path.join(self.root, "build", "update", "stage")))

    # ---- the Windows bundle (platform "windows-source")

    def bundle(self):
        # release.py lists the bundle's THIRD_PARTY_LICENSES.txt (python/'s and deps/' licences) in RELEASE.json; the
        # plain -source.zip has none
        self.install(dict(v1_files(), **{"THIRD_PARTY_LICENSES.txt": "licences\n"}), "1.0.0", platform="windows-source")

    def test_windows_source_updates_from_source_zip(self):
        self.bundle()
        zp = self.v2_zip()
        before = snapshot(self.root)
        with self.offer(zp):
            _, events, _ = self.run_tool(update.check)
            err, events, text = self.run_tool(update.apply)
        self.assertIsNone(err, text)
        after = snapshot(self.root)
        self.assertEqual(after["tools/a.py"], b"a2\n")
        self.assertNotIn("tools/old.py", after)
        for kept in ("python/python.exe", "deps/lib/x.h", "build/release/game.bin", "generated/g.cpp", "my game.iso",
                     "GTAStoriesLauncher.exe", "launcher.ini", "notes.txt", "THIRD_PARTY_LICENSES.txt"):
            self.assertEqual(after.get(kept), before[kept], kept)
        release_json = json.loads(after["RELEASE.json"])
        self.assertEqual((release_json["version"], release_json["platform"]), ("2.0.0", "windows-source"))
        self.assertTrue(events[-1]["rebuild_launcher"])
        self.assertFalse(events[-1]["restart"])
        self.assertFalse(events[-1]["deps_stale"])
        self.assertEqual(self.deps_asked, ["windows"])  # the bundle's deps are Windows', whatever runs the update

    def test_windows_source_check_asks_for_source_zip(self):
        self.bundle()
        asked = []

        def latest(repo, suffix=None):
            asked.append(suffix)
            return {"version": "2.0.0", "url": "u", "zip": "z", "sha256": ""}

        with mock.patch.object(update, "latest", latest):
            _, events, _ = self.run_tool(update.check)
        self.assertEqual(asked, [update.SOURCE_SUFFIX])
        self.assertTrue(events[-1]["newer"])
        with open(os.path.join(self.root, "RELEASE.json"), encoding="utf-8") as f:
            self.assertTrue(update.source_install(json.load(f)))

    def test_windows_source_stale_deps_message(self):
        self.bundle()
        self.deps_result = ["SDL3 release-3.2.0 missing or at another pin", "ffmpeg.zip missing"]
        with self.offer(self.v2_zip()):
            err, events, text = self.run_tool(update.apply)
        self.assertIsNone(err, text)
        self.assertTrue(events[-1]["deps_stale"])
        for out in (text, events[-1]["message"]):
            self.assertIn("start-windows.bat will fetch the missing libraries", out)
            self.assertIn("needs git", out)
            self.assertIn("SDL3", out)
        self.assertEqual(snapshot(self.root)["deps/lib/x.h"], b"DEP")  # told, not touched

    def test_no_deps_folder_no_message(self):
        self.bundle()
        shutil.rmtree(os.path.join(self.root, "deps"))
        self.deps_result = ["would be stale"]
        with self.offer(self.v2_zip()):
            err, events, _ = self.run_tool(update.apply)
        self.assertIsNone(err)
        self.assertFalse(events[-1]["deps_stale"])
        self.assertEqual(self.deps_asked, [])

    def test_windows_source_zip_is_not_an_update(self):
        """A -windows-source.zip (python/, deps/) given as the update is refused: its RELEASE.json is not a source archive's."""
        self.bundle()
        self.refused(self.v2_zip("ws.zip", platform="windows-source"), expect="not a source archive")

    def test_windows_source_git_clone_is_not_applied(self):
        self.bundle()
        os.makedirs(os.path.join(self.root, ".git"))
        before = snapshot(self.root)
        with self.offer(self.v2_zip()):
            err, _, _ = self.run_tool(update.apply)
            _, events, _ = self.run_tool(update.check)
        self.assertIn("git pull", err)
        self.assertFalse(events[-1]["newer"])
        self.assertEqual(snapshot(self.root), before)

    def test_latest_skips_windows_source_zip(self):
        releases = [{"tag_name": "v0.5.0", "html_url": "u", "assets": [  # the bundle listed before the update archive
            {"name": "GTA-Stories-Recompiled-0.5.0-windows-source.zip", "browser_download_url": "wsz"},
            {"name": "GTA-Stories-Recompiled-0.5.0-windows-source.zip.sha256", "browser_download_url": "wss"},
            {"name": "GTA-Stories-Recompiled-0.5.0-source.zip", "browser_download_url": "sz"},
            {"name": "GTA-Stories-Recompiled-0.5.0-source.zip.sha256", "browser_download_url": "ss"}]},
            {"tag_name": "v0.6.0", "assets": [  # a release with only the bundle has no update archive
                {"name": "GTA-Stories-Recompiled-0.6.0-windows-source.zip", "browser_download_url": "wsz6"}]}]

        class Reply(io.BytesIO):
            def __enter__(self):
                return self

            def __exit__(self, *a):
                return False

        with mock.patch.object(update.urllib.request, "urlopen", lambda *a, **k: Reply(json.dumps(releases).encode())):
            found = update.latest(REPO, update.SOURCE_SUFFIX)
        self.assertEqual((found["version"], found["zip"], found["sha256"]), ("0.5.0", "sz", "ss"))

    def test_apply_already_newest(self):
        before = snapshot(self.root)
        with self.offer(self.v2_zip(), version="1.0.0"):
            err, events, _ = self.run_tool(update.apply)
        self.assertIsNone(err)
        self.assertEqual(snapshot(self.root), before)
        self.assertNotIn("rebuild_launcher", events[-1])

    def test_apply_no_source_zip_published(self):
        # the releases before the first -source.zip (0.3.2 and older): nothing to update, not an error
        before = snapshot(self.root)
        with mock.patch.object(update, "latest", lambda repo, suffix=None: None):
            err, events, text = self.run_tool(update.apply)
        self.assertIsNone(err, text)
        self.assertEqual(events[-1]["result"], "ok")
        self.assertIn("nothing to update", text)
        self.assertEqual(snapshot(self.root), before)

    def refused(self, zp, digest="auto", expect=None):
        before = snapshot(self.root)
        with self.offer(zp, digest):
            err, _, _ = self.run_tool(update.apply)
        self.assertIsNotNone(err, "should have refused")
        if expect:
            self.assertIn(expect, err)
        self.assertEqual(snapshot(self.root), before, "the folder changed")

    def test_missing_checksum_asset(self):
        self.refused(self.v2_zip(), digest=None, expect="no .sha256")

    def test_empty_checksum(self):
        self.refused(self.v2_zip(), digest="", expect="empty or not")
        self.refused(self.v2_zip(), digest="   \n", expect="empty or not")

    def test_malformed_checksum(self):
        self.refused(self.v2_zip(), digest="not-a-digest  file.zip\n", expect="empty or not")

    def test_wrong_checksum(self):
        self.refused(self.v2_zip(), digest="0" * 64 + "  x\n", expect="checksum doesn't match")

    def test_unsafe_zips(self):
        top = "GTA-Stories-Recompiled-2.0.0-source/"
        cases = {
            "dotdot": [(top + "../evil.txt", "x", 0o100644)],
            "dotdot-deep": [(top + "tools/../../evil.txt", "x", 0o100644)],
            "absolute": [("/etc/evil.txt", "x", 0o100644)],
            "backslash": [(top + "..\\evil.txt", "x", 0o100644)],
            "drive": [("C:/evil.txt", "x", 0o100644)],
            "symlink": [(top + "tools/link", "/etc/passwd", 0o120777)],
            "other top": [("other/file.txt", "x", 0o100644)],
            "unlisted": [(top + "tools/unlisted.py", "x", 0o100644)],
        }
        for label, extra in cases.items():
            with self.subTest(label):
                self.refused(self.v2_zip(label + ".zip", extra=extra))
        self.assertFalse(os.path.exists(os.path.join(self.tmp, "evil.txt")))
        self.assertFalse(os.path.exists(os.path.join(self.root, "evil.txt")))

    def test_list_names_unsafe_or_missing_file(self):
        base = sorted(v2_files()) + ["RELEASE.json"]
        self.refused(self.v2_zip("list-dotdot.zip", listed=base + ["../evil.txt"]), expect="unsafe path")
        self.refused(self.v2_zip("list-missing.zip", listed=base + ["tools/ghost.py"]), expect="doesn't match")

    def test_wrong_platform_or_repository(self):
        self.refused(self.v2_zip("plat.zip", platform="windows"), expect="not a source archive")
        self.refused(self.v2_zip("repo.zip", release={"repository": "someone/else"}), expect="not a GTA Stories")

    def test_protected_names_in_zip_are_skipped(self):
        files = dict(v2_files(), **{"build/evil.txt": "x", "deps/evil.txt": "x", "launcher.ini": "overwritten\n"})
        with self.offer(self.v2_zip("prot.zip", files=files)):
            err, _, text = self.run_tool(update.apply)
        self.assertIsNone(err, text)
        after = snapshot(self.root)
        self.assertNotIn("build/evil.txt", after)
        self.assertNotIn("deps/evil.txt", after)
        self.assertEqual(after["launcher.ini"], b"[x]\n")

    def test_old_release_listing_protected_is_not_removed(self):
        with open(os.path.join(self.root, "RELEASE.json"), encoding="utf-8") as f:
            data = json.load(f)
        data["files"] += ["deps/lib/x.h", "launcher.ini", "my game.iso", "build/release/game.bin"]
        with open(os.path.join(self.root, "RELEASE.json"), "w", encoding="utf-8") as f:
            json.dump(data, f)
        with self.offer(self.v2_zip()):
            err, _, _ = self.run_tool(update.apply)
        self.assertIsNone(err)
        after = snapshot(self.root)
        for kept in ("deps/lib/x.h", "launcher.ini", "my game.iso", "build/release/game.bin"):
            self.assertIn(kept, after)

    def test_failure_halfway_restores(self):
        zp = self.v2_zip()
        before = snapshot(self.root)
        real = os.replace
        calls = []

        def flaky(src, dst, *a, **k):
            calls.append(dst)
            if len(calls) == 3:
                raise PermissionError("held open")
            return real(src, dst, *a, **k)

        with self.offer(zp), mock.patch.object(os, "replace", flaky):
            err, _, _ = self.run_tool(update.apply)
        self.assertGreaterEqual(len(calls), 3)
        self.assertIsNotNone(err)
        self.assertIn("as it was", err)
        self.assertEqual(snapshot(self.root), before)

    def test_zip_with_sha256_by_hand(self):
        zp = self.v2_zip()
        want = update.file_digest(zp)
        before = snapshot(self.root)
        err, _, _ = self.run_tool(update.apply, zp)  # no checksum given
        self.assertIsNotNone(err)
        self.assertIn("checksum", err)
        err, _, _ = self.run_tool(update.apply, zp, None, "f" * 64)
        self.assertIsNotNone(err)
        err, _, _ = self.run_tool(update.apply, zp, None, "xyz")
        self.assertIsNotNone(err)
        self.assertEqual(snapshot(self.root), before)
        err, events, text = self.run_tool(update.apply, zp, None, want.upper())
        self.assertIsNone(err, text)
        self.assertEqual(snapshot(self.root)["tools/a.py"], b"a2\n")
        self.assertFalse(events[-1]["restart"])

    def test_zip_no_checksum_flag(self):
        err, events, text = self.run_tool(update.apply, self.v2_zip(), None, None, True)
        self.assertIsNone(err, text)
        self.assertTrue(events[-1]["rebuild_launcher"])

    def test_managed_refuses_first(self):
        before = snapshot(self.root)
        with mock.patch.dict(os.environ, {"RECOMPLAUNCHER": "1"}), self.offer(self.v2_zip()):
            err, _, _ = self.run_tool(update.apply)
            _, events, _ = self.run_tool(update.check)
        self.assertIn("RecompLauncher", err)
        self.assertFalse(events[-1]["newer"])
        self.assertEqual(snapshot(self.root), before)

    def test_git_clone_behaves_as_before(self):
        os.remove(os.path.join(self.root, "RELEASE.json"))
        os.makedirs(os.path.join(self.root, ".git"))
        err, _, _ = self.run_tool(update.apply)
        self.assertIn("git pull", err)
        _, events, _ = self.run_tool(update.check)
        self.assertIn("git pull", events[-1]["message"])
        # even a stray source RELEASE.json inside a clone is never applied over it
        self.install(v1_files(), "1.0.0")
        before = snapshot(self.root)
        with self.offer(self.v2_zip()):
            err, _, _ = self.run_tool(update.apply)
            _, events, _ = self.run_tool(update.check)
        self.assertIn("git pull", err)
        self.assertFalse(events[-1]["newer"])
        self.assertEqual(snapshot(self.root), before)

    def legacy_folder(self, platform):
        """An install made from a prebuilt download: the Windows zip (no "platform"), a DMG's or an AppImage's folder."""
        self.install(v1_files(), "1.0.0", platform=platform)
        path = os.path.join(self.root, "RELEASE.json")
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
        if platform is None:
            del data["platform"]
        with open(path, "w", encoding="utf-8") as f:
            json.dump(data, f)
        return data

    def test_legacy_installs_are_told_to_move_to_source(self):
        """Prebuilt installs (Windows zip, DMG, AppImage) are not offered anything: check says how to move to a source
        install (docs link included), apply refuses with the same words and changes nothing."""
        for platform in (None, "macos", "linux", "windows"):
            data = self.legacy_folder(platform)
            self.assertFalse(update.source_install(data), platform)
            before = snapshot(self.root)
            for is_windows, is_macos in ((True, False), (False, True), (False, False)):
                with mock.patch.object(tc, "IS_WINDOWS", is_windows), mock.patch.object(tc, "IS_MACOS", is_macos), \
                        self.offer(self.v2_zip()):
                    _, events, text = self.run_tool(update.check)
                    err, _, _ = self.run_tool(update.apply)
                self.assertFalse(events[-1]["newer"], platform)
                self.assertTrue(events[-1]["legacy_install"], platform)
                for words in ("source", "start.sh", "start-windows.bat", "MANUAL_INSTALL.md", REPO):
                    self.assertIn(words, events[-1]["message"])
                self.assertIn("MANUAL_INSTALL.md", err)
                self.assertEqual(snapshot(self.root), before)

    def test_legacy_check_does_not_ask_github(self):
        self.legacy_folder("linux")

        def latest(repo, suffix=None):
            raise AssertionError("a legacy install must not look for a prebuilt file")

        with mock.patch.object(update, "latest", latest):
            _, events, _ = self.run_tool(update.check)
        self.assertTrue(events[-1]["legacy_install"])

    def test_source_install_on_every_system_updates_from_source_zip(self):
        """macOS / Linux source installs (./start.sh) and Windows ones all update from -source.zip, whatever system runs."""
        for is_windows, is_macos in ((True, False), (False, True), (False, False)):
            self.install(v1_files(), "1.0.0")
            with mock.patch.object(tc, "IS_WINDOWS", is_windows), mock.patch.object(tc, "IS_MACOS", is_macos), \
                    self.offer(self.v2_zip()):
                _, events, _ = self.run_tool(update.check)
                err, events2, text = self.run_tool(update.apply)
            self.assertTrue(events[-1]["newer"])
            self.assertIsNone(err, text)
            self.assertTrue(events2[-1]["rebuild_launcher"])
            self.assertEqual(snapshot(self.root)["VERSION"], b"2.0.0\n")

    def test_windows_release_folder_with_explicit_zip_still_applies(self):
        """Legacy, not offered: nothing is downloaded for a prebuilt Windows folder, but a zip given by hand still goes in."""
        data = self.legacy_folder(None)
        # apply on "Windows": the zip of a release is put in place as before (restart=True, no rebuild_launcher)
        top = "GTA-Stories-Recompiled-2.0.0-windows/"
        zp = os.path.join(self.zips, "win.zip")
        with zipfile.ZipFile(zp, "w") as z:
            z.writestr(top + "VERSION", "2.0.0\n")
            z.writestr(top + "tools/a.py", "a2\n")
            z.writestr(top + "RELEASE.json", json.dumps({"version": "2.0.0", "repository": REPO,
                                                         "files": ["VERSION", "tools/a.py", "RELEASE.json"]}))
        with mock.patch.object(tc, "IS_WINDOWS", True), mock.patch.object(tc, "IS_MACOS", False):
            err, events, text = self.run_tool(update.apply, zp)
        self.assertIsNone(err, text)
        self.assertTrue(events[-1]["restart"])
        self.assertNotIn("rebuild_launcher", events[-1])
        self.assertNotIn("tools/old.py", snapshot(self.root))

    def test_latest_takes_highest_version(self):
        releases = [
            {"tag_name": "v0.2.0", "html_url": "u2", "assets": [
                {"name": "GTA-Stories-Recompiled-0.2.0-source.zip", "browser_download_url": "z2"},
                {"name": "GTA-Stories-Recompiled-0.2.0-source.zip.sha256", "browser_download_url": "s2"}]},
            {"tag_name": "android-v0.9.0-1", "assets": [{"name": "GTA-Stories-Recompiled-9-source.zip",
                                                         "browser_download_url": "no"}]},
            {"tag_name": "v0.10.0", "html_url": "u10", "assets": [
                {"name": "GTA-Stories-Recompiled-0.10.0-source.zip", "browser_download_url": "z10"},
                {"name": "GTA-Stories-Recompiled-0.10.0-source.zip.sha256", "browser_download_url": "s10"}]},
            {"tag_name": "v0.11.0", "prerelease": True, "assets": [
                {"name": "GTA-Stories-Recompiled-0.11.0-source.zip", "browser_download_url": "no"}]},
            {"tag_name": "v0.12.0", "assets": [  # no source zip: not qualifying for a source install
                {"name": "GTA-Stories-Recompiled-0.12.0-windows.zip", "browser_download_url": "w12"}]},
            {"tag_name": "v0.13.0", "assets": [
                {"name": "VCS-Recomp-0.13.0-source.zip", "browser_download_url": "upstream"}]},
        ]

        class Reply(io.BytesIO):
            def __enter__(self):
                return self

            def __exit__(self, *a):
                return False

        with mock.patch.object(update.urllib.request, "urlopen", lambda *a, **k: Reply(json.dumps(releases).encode())):
            found = update.latest(REPO, update.SOURCE_SUFFIX)
            win = update.latest(REPO, "-windows.zip")
        self.assertEqual((found["version"], found["zip"], found["sha256"]), ("0.10.0", "z10", "s10"))
        self.assertEqual(win["version"], "0.12.0")

    def test_verified_download_other_kinds_empty_digest(self):
        """The IndexError on an empty .sha256 is a clear refusal for every kind."""
        zp = self.v2_zip()
        url = "https://example.invalid/w.zip"
        self.served[url] = zp
        self.digests[url + ".sha256"] = ""
        err, _, _ = self.run_tool(update.verified_download, {"zip": url, "sha256": url + ".sha256"},
                                  os.path.join(self.root, "build", "update", "w.zip"))
        self.assertIn("empty or not", err)


class WindowsBundle(unittest.TestCase):
    """tools/release.py --platform windows-source with Python and the libraries faked (no network): one top folder, no
    launcher exe, RELEASE.json says windows-source, python/ and deps/ and the licences are in, the guard ran."""

    def make(self, with_exe=False, stray=None):
        tmp = tempfile.mkdtemp(prefix="vcs-winsrc-")
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        dist = os.path.join(tmp, "dist")

        def fake_python(stage, version):
            os.makedirs(os.path.join(stage, "python"))
            for n in ("python.exe", "python312.dll", "LICENSE.txt"):
                with open(os.path.join(stage, "python", n), "w") as f:
                    f.write("py " + n)

        def fake_deps(stage, platform="windows"):
            os.makedirs(os.path.join(stage, "deps", "sdl"))
            with open(os.path.join(stage, "deps", "sdl", "LICENSE.txt"), "w") as f:
                f.write("zlib licence")
            with open(os.path.join(stage, "deps", "manifest.json"), "w") as f:
                f.write("{}")

        def fake_copy_source(stage, ref, worktree):
            files = {"VERSION": "9.9.9\n", "start-windows.bat": "@echo off\n", "tools/a.py": "a\n",
                     "recomplauncher.json": json.dumps({"format": 1, "repo": tc.RELEASE_REPOSITORY})}
            if with_exe:
                files["GTAStoriesLauncher.exe"] = "MZ"
            if stray:
                files[stray] = "MZ"
            write_tree(stage, files)

        args = type("A", (), {"worktree": True, "launcher": None, "python": "3.12.0", "out": os.path.join(tmp, "out")})()
        with mock.patch.object(release, "DIST", dist), mock.patch.object(release, "bundle_python", fake_python), \
                mock.patch.object(release, "bundle_deps", fake_deps), mock.patch.object(release, "copy_source", fake_copy_source):
            with contextlib.redirect_stdout(io.StringIO()):
                release.release_windows_source(args, "HEAD", "9.9.9")
        return args.out

    def test_bundle(self):
        out = self.make()
        zp = os.path.join(out, "GTA-Stories-Recompiled-9.9.9-windows-source.zip")
        self.assertTrue(os.path.isfile(zp))
        with open(zp + ".sha256", encoding="utf-8") as f:
            self.assertEqual(f.read().split()[0], update.file_digest(zp))
        with zipfile.ZipFile(zp) as z:
            top = "GTA-Stories-Recompiled-9.9.9-windows-source/"
            names = z.namelist()
            self.assertTrue(all(n.startswith(top) for n in names))
            rel = {n[len(top):] for n in names}
            for need in ("start-windows.bat", "VERSION", "recomplauncher.json", "python/python.exe", "deps/manifest.json",
                         "THIRD_PARTY_LICENSES.txt", "RELEASE.json"):
                self.assertIn(need, rel)
            self.assertFalse([n for n in rel if n.lower().endswith("gtastorieslauncher.exe")])
            data = json.loads(z.read(top + "RELEASE.json"))
            self.assertEqual((data["platform"], data["version"]), ("windows-source", "9.9.9"))
            self.assertEqual(set(data["files"]), rel)
            self.assertIn("zlib licence", z.read(top + "THIRD_PARTY_LICENSES.txt").decode())
            self.assertEqual({i.date_time for i in z.infolist()}.__len__(), 1)

    def test_exe_is_refused(self):
        with self.assertRaises(SystemExit):
            self.make(with_exe=True)

    def test_other_program_is_refused(self):
        with self.assertRaises(SystemExit):
            self.make(stray="tools/helper.exe")

    def test_bundle_deps_drops_programs(self):
        # libdwarf's test/testobjLE32PE.exe was in the 053b657 bundle (Windows test 2026-12-01)
        tmp = tempfile.mkdtemp(prefix="vcs-deps-")
        self.addCleanup(shutil.rmtree, tmp, ignore_errors=True)
        write_tree(os.path.join(tmp, "cache", "deps"), {"manifest.json": "{}", "libdwarf/test/testobjLE32PE.exe": "MZ",
                                                        "libdwarf/test/a.c": "x", "libdwarf/LICENSE": "l"})
        stage = os.path.join(tmp, "stage")
        with mock.patch.object(release, "CACHE", os.path.join(tmp, "cache")),                 mock.patch.object(release.deps, "check", lambda d, p=None: []):
            release.bundle_deps(stage)
        got = sorted(os.path.relpath(os.path.join(d, f), stage).replace(os.sep, "/") for d, _, fs in os.walk(stage) for f in fs)
        self.assertEqual(got, ["deps/libdwarf/LICENSE", "deps/libdwarf/test/a.c", "deps/manifest.json"])


class UnpackHelpers(unittest.TestCase):
    def test_unsafe_name(self):
        for bad in ("", "/a", "a/../b", "../a", "a//b", "a\\b", "C:/a", "./a", "a/."):
            self.assertIsNotNone(update.unsafe_name(bad), bad)
        for good in ("a", "tools/a.py", "docs/x y.md", ".gitignore"):
            self.assertIsNone(update.unsafe_name(good), good)

    def test_protected(self):
        for p in ("build/x", "generated/x", "generated-lcs/a/b", "deps/x", "python/python.exe", ".vcs-build-dir",
                  "launcher.ini", "Game.ISO", "GTAStoriesLauncher.exe", "GTAStoriesLauncher", "GTAStoriesLauncher.app/Contents/x",
                  "tools/launcher.ini"):
            self.assertTrue(update.protected(p), p)
        for p in ("tools/update.py", "start.sh", "launcher/main.cpp", "docs/x.md"):
            self.assertFalse(update.protected(p), p)


if __name__ == "__main__":
    unittest.main(verbosity=2)
