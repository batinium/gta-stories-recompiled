#!/usr/bin/env python3
"""[offline] Headless tests of the manual-setup route (tools/offline_kit.py, the [offline] hook in tools/toolchain.py).
No network, no game files: everything runs in a temporary folder with a fake pin.

    python tools/offline_check.py
"""
import contextlib
import hashlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest
import urllib.request
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import offline_kit as kit  # noqa: E402
import toolchain as tc  # noqa: E402


def sha(data):
    return hashlib.sha256(data).hexdigest()


def make_zip(path):
    """A zip holding fake-cmake/bin/cmake (a shell script; cmake.exe on Windows, where _download_tool looks for that
    name) the way CMake's archives are laid out. The tests' probe stands in for running it."""
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("fake-cmake/bin/" + tc.exe("cmake"), "#!/bin/sh\necho cmake version 9.9.9\n")
    with open(path, "rb") as f:
        return sha(f.read())


class Generated(unittest.TestCase):
    def test_gen_check(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = kit.main(["gen", "--check"])
        self.assertEqual(code, 0, out.getvalue())

    def test_entries_have_hashes_and_unique_ids(self):
        items = kit.entries()
        ids = [e["id"] for e in items]
        self.assertEqual(len(ids), len(set(ids)))
        for e in items:
            if e["kind"] == "archive":
                # Google's SDK archives (NDK, CMake, platform-tools) have a SHA-1 and no SHA-256 (tools/toolchain_fetch.py SDK_SHA1)
                self.assertTrue(len(e["sha256"]) == 64 or (e["sha256"] == "" and len(e["sha1"]) == 40), e["id"])
                self.assertTrue(e["url"].startswith("https://"), e["id"])

    def test_status_json(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(kit.main(["status", "--platform", "all", "--json"]), 0)
        rows = json.loads(out.getvalue())
        self.assertEqual(len(rows), len(kit.entries()))
        for r in rows:
            self.assertIn(r["state"], ("present", "unpacked", "missing"))


class RoundTrip(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="offline_check_")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.src = os.path.join(self.tmp, "src.zip")
        self.hash = make_zip(self.src)
        self.item = kit._entry("fake", "tools", "Fake", "why", "https://example.invalid/fake.zip", self.hash, 0,
                               ["windows", "macos", "linux-x86_64", "linux-aarch64"], "tools", "fake-cmake")
        self.folders = {"tools": os.path.join(self.tmp, "build-tools")}

    def opener(self, *a, **k):  # stands in for the network: serves the zip
        return open(self.src, "rb")

    def test_make_install_status(self):
        kitdir = os.path.join(self.tmp, "kit")
        # make: the fetch is replaced by a copy (tools/toolchain_fetch.download is the network part)
        orig = kit._fetch_file
        kit._fetch_file = lambda e, dest, out=print, opener=None: shutil.copyfile(self.src, dest) or dest
        try:
            done = kit.make(kitdir, "all", "all", True, out=lambda *_: None, items=[self.item])
        finally:
            kit._fetch_file = orig
        self.assertEqual([d["id"] for d in done], ["fake"])
        self.assertTrue(os.path.isfile(os.path.join(kitdir, "KIT.json")))
        # a file with the wrong hash is skipped, the right one installed
        with open(os.path.join(kitdir, "other.zip"), "wb") as f:
            f.write(b"x")
        bad = dict(self.item, id="bad", filename="other.zip", sha256="0" * 64)
        lines = []
        inst, skipped = kit.install(kitdir, out=lines.append, folders=self.folders, items=[self.item, bad])
        self.assertEqual(inst, ["fake"])
        self.assertEqual(skipped, ["bad"])
        dest = os.path.join(self.folders["tools"], "fake.zip")
        self.assertTrue(os.path.isfile(dest))
        self.assertEqual(kit.state_of(self.item, True, self.folders), "present")
        with open(dest, "ab") as f:
            f.write(b"!")
        self.assertEqual(kit.state_of(self.item, True, self.folders), "wrong-hash")
        self.assertEqual(kit.state_of(self.item, False, self.folders), "present")
        # install again over the damaged file puts the right one back
        kit.install(kitdir, out=lambda *_: None, folders=self.folders, items=[self.item])
        self.assertEqual(kit.state_of(self.item, True, self.folders), "present")

    def test_unpacked_state(self):
        os.makedirs(os.path.join(self.folders["tools"], "fake-cmake"))
        self.assertEqual(kit.state_of(self.item, True, self.folders), "unpacked")


class ToolchainHook(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="offline_hook_")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.saved = (tc.TOOLS_DIR, tc.download_platform, urllib.request.urlopen)
        tc.TOOLS_DIR = os.path.join(self.tmp, "build-tools")
        os.makedirs(tc.TOOLS_DIR)
        tc.download_platform = lambda: "testplat"
        self.calls = []

        def no_network(*a, **k):
            self.calls.append(a)
            raise OSError("network is off in this test")
        urllib.request.urlopen = no_network
        self.addCleanup(self.restore)

    def restore(self):
        tc.TOOLS_DIR, tc.download_platform, urllib.request.urlopen = self.saved

    def run_tool(self, h):
        downloads = {"testplat": ("https://example.invalid/fake.zip", h, "fake-cmake")}
        with contextlib.redirect_stdout(io.StringIO()) as out, contextlib.redirect_stderr(io.StringIO()):
            try:
                path = tc._download_tool("Fake", downloads, lambda p: (9, 9), (1, 0), ["cmake"])
            except SystemExit as e:
                return None, str(e), out.getvalue()
        return path, "", out.getvalue()

    def test_saved_archive_is_used_without_network(self):
        archive = os.path.join(tc.TOOLS_DIR, "fake.zip")
        h = make_zip(archive)
        path, err, out = self.run_tool(h)
        self.assertEqual(self.calls, [], "the network was touched")
        self.assertTrue(path and os.path.isfile(path), err)
        self.assertIn("by hand", out)

    def test_wrong_archive_is_ignored_and_download_runs(self):
        archive = os.path.join(tc.TOOLS_DIR, "fake.zip")
        make_zip(archive)
        path, err, out = self.run_tool("0" * 64)  # the pin differs from the saved file
        self.assertIsNone(path)
        self.assertEqual(len(self.calls), 1, "the download should have been tried once")
        self.assertIn("ignored", out)
        self.assertIn("Manual setup", err)  # the failure names the manual route

    def test_sha256_file(self):
        p = os.path.join(self.tmp, "x")
        with open(p, "wb") as f:
            f.write(b"abc")
        self.assertEqual(tc._sha256_file(p), sha(b"abc"))
        self.assertEqual(tc._sha256_file(p + ".none"), "")


if __name__ == "__main__":
    unittest.main(verbosity=2)
