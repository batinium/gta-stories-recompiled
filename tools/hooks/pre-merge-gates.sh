#!/bin/sh
# The merge gates in one run (docs/HELPERS.md "The gates"): before a commit / merge, or by hand. The table of gates
# and the runner are tools/run_gates.py; this is its entry point (what the git hooks call).
#
#   sh tools/hooks/pre-merge-gates.sh                  the "commit" set: the fast gates, in parallel; one line each, the output of a failing one
#   sh tools/hooks/pre-merge-gates.sh --set merge      every gate; a gate that cannot run prints SKIP and counts as NOT passed
#   sh tools/hooks/pre-merge-gates.sh --list           the gate names of the set
#   SA_GATES_SKIP="unittest new_functions" sh tools/hooks/pre-merge-gates.sh      leave gates out
#   SA_GATES_ONLY="duplicates docs" sh tools/hooks/pre-merge-gates.sh             only these
#   SA_GATES_ALLOW_SKIP="f2_layout" ... --set merge    a deliberate exception: say why in the report
#
# Installed as git hooks by `python3 tools/install_hooks.py <checkout>`: pre-commit runs the commit set, pre-merge-commit the
# merge set. A hook run checks the WORKING TREE of the checkout (not only the staged files). Skip once with `git commit --no-verify`.
# Exit 0 when every gate passed, 1 otherwise.

top=$(git rev-parse --show-toplevel 2>/dev/null) || { echo "pre-merge-gates: not in a git checkout"; exit 1; }
cd "$top" || exit 1
# a hook runs with GIT_DIR / GIT_INDEX_FILE set; the tools (and the unit tests' scratch trees) run git themselves
unset $(git rev-parse --local-env-vars) 2>/dev/null
PY=${PYTHON:-python3}
"$PY" -c "" 2>/dev/null || [ -n "$PYTHON" ] || PY=python # Windows: python3 is only a link to the store there
if [ ! -f tools/run_gates.py ]; then
    echo "pre-merge-gates: tools/run_gates.py is missing in $top: this tree is older than the gate runner; nothing was checked"
    exit 0
fi
exec "$PY" tools/run_gates.py "$@"
