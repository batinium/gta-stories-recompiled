@echo off
rem RecompLauncher's setup step on Windows (recomplauncher.json "prepare"): tools\prepare.py with the PC's own Python,
rem through Windows' py launcher (python.org's installer puts it in), else python on the PATH. RecompLauncher runs only
rem programs inside the release, and the source archive carries no Python and no launcher yet, so this script is what it
rem runs. No window, no questions: the arguments go to prepare.py as given. macOS and Linux: tools/prepare.sh.
rem Not yet tried with a real RecompLauncher (docs\RELEASING.md).
where py >nul 2>nul || goto nopy
py -3 -I "%~dp0prepare.py" %*
exit /b %errorlevel%
:nopy
where python >nul 2>nul || goto nopython
python -I "%~dp0prepare.py" %*
exit /b %errorlevel%
:nopython
echo Python 3.8 or newer is needed and was not found (neither py nor python).
echo Install it from python.org or with: winget install Python.Python.3.12   Then press Set Up again.
exit /b 1
