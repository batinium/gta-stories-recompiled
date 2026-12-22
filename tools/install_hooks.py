#!/usr/bin/env python3
"""Install the merge gates (tools/hooks/pre-merge-gates.sh) as git hooks of one checkout.

    python3 tools/install_hooks.py PATH                  pre-commit + pre-merge-commit hooks of the checkout at PATH
    python3 tools/install_hooks.py PATH --status         what is installed, in EVERY worktree of that repository: installed / old / missing
                                                         (exit 1 when any hook is not "installed"; 0 when all are)
    python3 tools/install_hooks.py PATH --uninstall      remove them (a hook that was there before comes back)
    python3 tools/install_hooks.py PATH --worktree-local a linked worktree: hooks for THAT worktree only
    python3 tools/install_hooks.py PATH --shared         a linked worktree: into the common hooks folder anyway
    ... --hooks pre-commit                               only some hooks;  --dry-run: print, change nothing

pre-commit runs the "commit" gate set (fast; the "merge" set when it concludes a merge with conflicts), pre-merge-commit the "merge" set (every gate; tools/run_gates.py). The pre-push
hook is never touched (the push rules live there). A checkout whose tree has no tools/hooks/pre-merge-gates.sh (an older
branch) is never blocked: the wrapper says so and lets the commit through; a branch with an older gates script runs what that
script has.

The hook is a small wrapper: it runs tools/hooks/pre-merge-gates.sh of the checkout being committed (so a branch
always runs its own gates). A hook that already exists under the same name is kept as <name>.pre-sa-gates and runs
first. Linked worktrees share ONE hooks folder with the main checkout (git rev-parse --git-common-dir), so a plain
install there would change every checkout: the tool refuses, and offers
  --worktree-local  sets core.hooksPath for that worktree only (git config --worktree; needs
                    `git config extensions.worktreeConfig true` once, which the tool does not do for you) to a private
                    hooks folder in the worktree's git dir; every other hook of the common folder (pre-push ...) gets a
                    forwarding stub there, so the push rules keep running;
  --shared          the common folder (the main checkout and every worktree get the gates).
"""
import os
import stat
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cliargs  # noqa: E402

MARK = "sa-gates"
WRAPPER_VERSION = "v2"  # a wrapper without it is "old" (--status): installed before the commit / merge sets
NEVER_TOUCH = ("pre-push",)
BACKUP = ".pre-sa-gates"
DEFAULT_HOOKS = ("pre-commit", "pre-merge-commit")
LOCAL_DIR = "hooks-sa-gates"

WRAPPER = """#!/bin/sh
# {mark} {version}: installed by tools/install_hooks.py; runs the merge gates of the checkout being committed
here=$(dirname "$0")
if [ -x "$here/{name}{backup}" ]; then
    "$here/{name}{backup}" "$@" || exit $?
fi
top=$(git rev-parse --show-toplevel) || exit 1
if [ ! -f "$top/tools/hooks/pre-merge-gates.sh" ]; then
    echo "{mark}: $top/tools/hooks/pre-merge-gates.sh not found (an older branch): gates NOT run, nothing blocked"
    exit 0
fi
exec sh "$top/tools/hooks/pre-merge-gates.sh" --hook {name}
"""

FORWARD = """#!/bin/sh
# {mark}: forwards to the common hook (this worktree's core.hooksPath points at its own folder)
exec "{target}" "$@"
"""


def git(path, *args):
    r = subprocess.run(["git", "-C", path] + list(args), capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("git %s failed in %s: %s" % (" ".join(args), path, r.stderr.strip()))
    return r.stdout.strip()


def git_opt(path, *args):
    r = subprocess.run(["git", "-C", path] + list(args), capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else ""


def absdir(path, p):
    return os.path.normpath(p if os.path.isabs(p) else os.path.join(path, p))


def layout(path):
    """-> dict: top, git_dir, common_dir, hooks (where git runs hooks from now), linked, local_hooks_path"""
    top = git(path, "rev-parse", "--show-toplevel")
    gd = absdir(top, git(top, "rev-parse", "--git-dir"))
    cd = absdir(top, git(top, "rev-parse", "--git-common-dir"))
    return {"top": top, "git_dir": gd, "common_dir": cd, "hooks": absdir(top, git(top, "rev-parse", "--git-path", "hooks")),
            "linked": os.path.realpath(gd) != os.path.realpath(cd),
            "worktree_hooks_path": git_opt(top, "config", "--worktree", "--get", "core.hooksPath")}


def is_ours(p):
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            return MARK in f.read(400)
    except OSError:
        return False


def write_exec(p, text, dry):
    print(("would write " if dry else "wrote ") + p)
    if dry:
        return
    with open(p, "w", encoding="utf-8") as f:
        f.write(text)
    os.chmod(p, os.stat(p).st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)


def install_into(hooks_dir, names, dry):
    if not dry:
        os.makedirs(hooks_dir, exist_ok=True)
    for name in names:
        p = os.path.join(hooks_dir, name)
        if os.path.exists(p) and not is_ours(p):
            print(("would keep " if dry else "kept ") + "the existing %s as %s%s (it runs first)" % (name, name, BACKUP))
            if not dry:
                os.replace(p, p + BACKUP)
        write_exec(p, WRAPPER.format(mark=MARK, version=WRAPPER_VERSION, name=name, backup=BACKUP), dry)


def uninstall_from(hooks_dir, names, dry):
    for name in names:
        p = os.path.join(hooks_dir, name)
        if is_ours(p):
            print(("would remove " if dry else "removed ") + p)
            if not dry:
                os.remove(p)
                if os.path.exists(p + BACKUP):
                    os.replace(p + BACKUP, p)
                    print("restored the earlier %s" % name)


def common_hooks(L):
    """the hooks folder of the common git dir (the main checkout's .git/hooks unless core.hooksPath is set globally)"""
    hp = git_opt(L["top"], "config", "--get", "core.hooksPath")
    if hp and hp != L["worktree_hooks_path"]:
        return absdir(L["top"], os.path.expanduser(hp))
    return os.path.join(L["common_dir"], "hooks")


def hook_state(p, name):
    """installed (ours, the current wrapper) | old (ours, an older wrapper) | other (somebody else's hook) | missing"""
    if not os.path.exists(p):
        return "missing"
    if not is_ours(p):
        return "other"
    try:
        with open(p, encoding="utf-8", errors="replace") as f:
            return "installed" if f.read() == WRAPPER.format(mark=MARK, version=WRAPPER_VERSION, name=name, backup=BACKUP) else "old"
    except OSError:
        return "old"


def worktrees(path):
    """every worktree of the repository `path` belongs to: [(folder, branch or "(detached)")], the main checkout first"""
    out, cur = [], None
    for line in git(path, "worktree", "list", "--porcelain").splitlines() + [""]:
        if line.startswith("worktree "):
            cur = [line[9:], "(detached)"]
        elif line.startswith("branch ") and cur:
            cur[1] = line[7:].replace("refs/heads/", "")
        elif not line and cur:
            if os.path.isdir(cur[0]):
                out.append(tuple(cur))
            cur = None
    return out


def status_rows(path, names):
    """-> [(folder, branch, hooks folder, {hook: state})] for every worktree"""
    rows = []
    for folder, branch in worktrees(path):
        L = layout(folder)
        rows.append((folder, branch, L["hooks"], {n: hook_state(os.path.join(L["hooks"], n), n) for n in names}))
    return rows


def status(L, names):
    """One block per hooks folder (the worktrees of a repository share one unless one has its own core.hooksPath)."""
    rows = status_rows(L["top"], names)
    groups = {}
    for folder, branch, hooks, states in rows:
        groups.setdefault(hooks, ([], states))[0].append((folder, branch))
    print("repository of %s: %d worktree(s), %d hooks folder(s)" % (L["top"], len(rows), len(groups)))
    bad = 0
    for hooks, (wts, states) in groups.items():
        bad += sum(1 for v in states.values() if v != "installed")
        print("  hooks folder %s  (%d worktree%s: %s%s)" % (hooks, len(wts), "" if len(wts) == 1 else "s", wts[0][1],
                                                          ", ..." if len(wts) > 1 else ""))
        for n, v in states.items():
            extra = " (+ the earlier hook, run first)" if os.path.exists(os.path.join(hooks, n + BACKUP)) else ""
            print("      %-17s %s%s" % (n, v if v == "installed" else v.upper(), extra))
        print("      %-17s %s (never touched by this tool)" % ("pre-push", "present" if os.path.exists(os.path.join(hooks, "pre-push")) else "none"))
    if bad:
        main_top = rows[0][0] if rows else L["top"]
        print("\nNOT everywhere installed (%d hook(s) old / missing / another hook). Install: python3 tools/install_hooks.py %s"
              % (bad, main_top))
    return 1 if bad else 0


def main(argv=None):
    ap = cliargs.parser(__doc__,
                        ("path", "a checkout or linked worktree"),
                        ("--hooks", {"default": ",".join(DEFAULT_HOOKS), "help": "comma list (default %(default)s)"}),
                        ("--worktree-local", {"action": "store_true"}),
                        ("--shared", {"action": "store_true"}),
                        ("--uninstall", {"action": "store_true"}),
                        ("--status", {"action": "store_true"}),
                        ("--dry-run", {"action": "store_true"}))
    a = ap.parse_args(argv)
    names = [n for n in a.hooks.split(",") if n]
    if any(n in NEVER_TOUCH for n in names):
        print("%s is never touched by this tool (the push rules live in it)" % ", ".join(n for n in names if n in NEVER_TOUCH))
        return 2
    L = layout(os.path.abspath(a.path))
    if a.status:
        return status(L, names)
    local_dir = os.path.join(L["git_dir"], LOCAL_DIR)
    if a.uninstall:
        uninstall_from(L["hooks"], names, a.dry_run)
        if L["worktree_hooks_path"] and absdir(L["top"], L["worktree_hooks_path"]) == local_dir:
            print(("would unset" if a.dry_run else "unset") + " core.hooksPath of this worktree (back to the common hooks)")
            if not a.dry_run:
                git(L["top"], "config", "--worktree", "--unset", "core.hooksPath")
        return 0
    if L["linked"] and not (a.worktree_local or a.shared) and not L["worktree_hooks_path"]:
        print("%s is a linked worktree: its hooks folder %s is shared with the main checkout and every other worktree.\n"
              "  --worktree-local  hooks for this worktree only (core.hooksPath via git config --worktree)\n"
              "  --shared          install into the shared folder anyway" % (L["top"], L["hooks"]))
        return 2
    if a.worktree_local:
        if not L["linked"]:
            print("--worktree-local is for a linked worktree; %s is a main checkout (install without it)" % L["top"])
            return 2
        if git_opt(L["top"], "config", "--get", "extensions.worktreeConfig").lower() != "true":
            print("per-worktree config is off in this repository. Turn it on once (affects nothing else):\n"
                  "  git -C %s config extensions.worktreeConfig true\nthen run this again." % L["top"])
            return 2
        common = common_hooks(L)
        if not a.dry_run:
            os.makedirs(local_dir, exist_ok=True)
        # every other hook of the common folder keeps running (the push rules live in pre-push)
        if os.path.isdir(common):
            for h in sorted(os.listdir(common)):
                src = os.path.join(common, h)
                if h.endswith(".sample") or h.endswith(BACKUP) or h in names or not os.access(src, os.X_OK) or \
                        not os.path.isfile(src):
                    continue
                write_exec(os.path.join(local_dir, h), FORWARD.format(mark=MARK, target=src), a.dry_run)
            for h in names:  # a common hook of the same name runs first
                src = os.path.join(common, h)
                if os.path.isfile(src) and os.access(src, os.X_OK) and not is_ours(src):
                    write_exec(os.path.join(local_dir, h + BACKUP), FORWARD.format(mark=MARK, target=src), a.dry_run)
        install_into(local_dir, names, a.dry_run)
        print(("would set" if a.dry_run else "set") + " core.hooksPath of this worktree to " + local_dir)
        if not a.dry_run:
            git(L["top"], "config", "--worktree", "core.hooksPath", local_dir)
        return 0
    install_into(L["hooks"], names, a.dry_run)
    return 0


if __name__ == "__main__":
    sys.exit(main())
