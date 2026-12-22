@echo off
rem RecompLauncher's setup step on Windows (recomplauncher.json "prepare"): prepare.py with the PC's own Python,
rem through Windows' py launcher (python.org's installer puts it in), else python on the PATH. RecompLauncher runs only
rem programs inside the release, and the source archive carries no Python and no launcher yet, so this script is what it
rem runs. No window, no questions: the arguments go to prepare.py as given. macOS and Linux: prepare.sh.
rem Not yet tried with a real RecompLauncher (docs\RELEASING.md).
set "PY="
rem each one is tried, not only looked for: py can be there without a Python 3, and python can be the Microsoft Store's stub
py -3 -c "import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)" >nul 2>nul && set "PY=py -3"
if not defined PY python -c "import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)" >nul 2>nul && set "PY=python"
if not defined PY goto nopython
%PY% -I "%~dp0prepare.py" %*
exit /b %errorlevel%
:nopython
echo Python 3.8 or newer is needed and was not found (neither py nor python).
echo Install it from python.org or with: winget install Python.Python.3.12   Then restart RecompLauncher and press Set Up again.
exit /b 1
