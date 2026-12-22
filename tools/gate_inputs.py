#!/usr/bin/env python3
"""Which files of the repository a gate reads, and one key for their contents (tools/run_gates.py skips a gate whose key has passed before).

    python3 tools/gate_inputs.py GATE [GATE ...]     lists the files that decide whether the gate runs again

A gate names where to start (INPUTS in tools/run_gates.py: files, folders, globs). From there the list grows by itself: a C++ file brings
what it includes, a Python file the tools it imports and the repository files and folders its strings name (of a tool that is only imported:
those under tools/, for the shared ones name half the tree and a gate uses a few lines of them). release_check runs every gate every time.
"""
import fnmatch
import hashlib
import os
import re
import subprocess
import sys

CODE = (".c", ".cc", ".cpp", ".h", ".hpp", ".inc", ".mm", ".m")
INCLUDE = re.compile(r'^\s*#\s*(?:include|import)\s*[<"]([^>"]+)[>"]', re.M)
IMPORT = re.compile(r"^\s*(?:import|from)\s+([\w., ]+)", re.M)
STRING = re.compile(r"""["']([\w./+-]+)["']""")
JOIN = re.compile(r"""["']\s*,\s*["']""")
# a folder this broad in a string is an include path or a root, not an input: a gate that reads all of it says so in INPUTS
BROAD = {"src", "tools", "tests", "launcher", "docs", "third_party", "android", "internal", "examples", "site", "game", "src/game", "tests/tools", "tools/tests"}


class Tree:
    """The files of one checkout: the tracked ones and the new ones git does not ignore."""

    def __init__(self, root):
        self.root = root
        out = subprocess.run(["git", "ls-files", "-co", "--exclude-standard", "-z"], cwd=root, capture_output=True, check=True).stdout
        self.files = {f for f in out.decode("utf-8", "surrogateescape").split("\0") if f and os.path.isfile(os.path.join(root, f))}
        self.folders, self.by_name = {}, {}
        for f in self.files:
            self.by_name.setdefault(f.rsplit("/", 1)[-1], []).append(f)
            d = os.path.dirname(f)
            while d:
                self.folders.setdefault(d, []).append(f)
                d = os.path.dirname(d)
        self._next, self._hash = {}, {}

    def named(self, spec):
        """The files a path, a folder or a glob stands for."""
        if spec in self.files:
            return [spec]
        if spec.rstrip("/") in self.folders:
            return self.folders[spec.rstrip("/")]
        return fnmatch.filter(self.files, spec) if "*" in spec else []

    def bytes(self, f):
        with open(os.path.join(self.root, f), "rb") as h:
            return h.read()

    def _included(self, f, name):
        for base in (os.path.dirname(f), "src", "launcher"):
            p = os.path.normpath(os.path.join(base, name)).replace(os.sep, "/")
            if p in self.files:
                return [p]
        return [p for p in self.by_name.get(name.rsplit("/", 1)[-1], ()) if p.endswith("/" + name.lstrip("./"))]

    def brings(self, f, run):
        """{file: run} that file `f` reads or names; `run`: it is started itself, not only imported, and so are the scripts it names."""
        if (f, run) in self._next:
            return self._next[f, run]
        out = {}
        if f.endswith(CODE):
            for name in INCLUDE.findall(self.bytes(f).decode("utf-8", "replace")):
                out.update(dict.fromkeys(self._included(f, name), False))
        elif f.endswith(".py"):
            text = self.bytes(f).decode("utf-8", "replace")
            for names in IMPORT.findall(text):
                for mod in re.findall(r"\w+", names):
                    for base in (os.path.dirname(f), "tools"):
                        if "%s/%s.py" % (base, mod) in self.files:
                            out["%s/%s.py" % (base, mod)] = False
            # "a/b.cpp" as it stands, and os.path.join(ROOT, "a", "b.cpp")
            for name in set(STRING.findall(text)) | set(STRING.findall(JOIN.sub("/", text))):
                if "/" in name and name.rstrip("/") not in BROAD and (run or name.startswith("tools/")):
                    out.update(dict.fromkeys(self.named(name), run))
        self._next[f, run] = out
        return out

    def inputs(self, specs):
        """Every file that `specs` lead to ("=file": that file alone, not what it brings)."""
        todo = [(f, True) for s in specs if s[0] != "=" for f in self.named(s)]
        seen = set(todo) | {(f, None) for s in specs if s[0] == "=" for f in self.named(s[1:])}
        while todo:
            for step in self.brings(*todo.pop()).items():
                if step not in seen:
                    seen.add(step)
                    todo.append(step)
        return sorted({f for f, _ in seen})

    def key(self, specs, *also):
        """One checksum of the contents (and names) of the inputs and of the strings `also`."""
        h = hashlib.sha256("\0".join(also).encode())
        for f in self.inputs(specs):
            if f not in self._hash:
                self._hash[f] = hashlib.sha256(self.bytes(f)).digest()
            h.update(f.encode("utf-8", "surrogateescape") + b"\0" + self._hash[f])
        return h.hexdigest()[:32]


def main():
    import run_gates
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    tree = Tree(root)
    gates = {g[0]: g for g in run_gates.split_unit_tests(run_gates.GATES, root)}
    for name in sys.argv[1:] or sys.exit(__doc__):
        if name not in gates:
            sys.exit("no gate %s: python3 tools/run_gates.py --set merge --list" % name)
        specs = run_gates.INPUTS.get(name)
        print("\n".join(tree.inputs(specs)) if specs else "%s: runs every time" % name)


if __name__ == "__main__":
    main()
