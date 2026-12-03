@echo off
rem Builds the launcher from this folder (seconds when nothing changed) and starts it.
rem   start-windows.bat           build the launcher, start it
rem   start-windows.bat pull      git pull first (fast-forward only), then build and start
rem   start-windows.bat update    a source install (the release's ...-source.zip folder, or an old ...-windows-source.zip
rem                               one): update it to the newest release, then build and start
rem The launcher is built here, on your PC, from the source in this folder: no prebuilt program is run. The game is then
rem built by the launcher from your own disc; nothing from the game is in this folder.
rem The release's ...-source.zip (and a git clone) bring no Python and no libraries: what is missing is offered for
rem installation, Python 3.8+ and git through winget (Windows' own package installer, for your user only where possible),
rem and the libraries are fetched with git; the build downloads the compiler, CMake and Ninja itself (SHA-256 checked, into
rem the build folder). That path has not been tested on Windows yet (docs/MANUAL_INSTALL.md). A self-contained folder
rem (tools/release.py --platform windows-source, not a release file) brings its own Python (python\) and libraries (deps\).
setlocal
if /i "%~1"=="--help" goto help
if /i "%~1"=="-h" goto help
if /i "%~1"=="/?" goto help
rem anything else is a mistake: say so and stop (exit 2, as start.sh) instead of building and starting as if it were not there
if "%~1"=="" goto argok
if /i "%~1"=="pull" goto argok
if /i "%~1"=="update" goto argok
rem --updated: this script started again by "update" (the new copy of itself)
if /i "%~1"=="--updated" goto argok
echo Unknown option: %~1 ^(see start-windows.bat --help^)
exit /b 2
:argok
cd /d "%~dp0"

rem a bundled Python (the release's python\) goes first: `python` here and in the tools means that one
set "HAVE_PY="
if exist "%~dp0python\python.exe" set "HAVE_PY=1"
if defined HAVE_PY set "PYTHON=%~dp0python\python.exe"
if defined HAVE_PY set "PATH=%~dp0python;%~dp0python\Scripts;%PATH%"
if defined HAVE_PY goto pyok

set "NEED_PY="
where python >nul 2>nul || set "NEED_PY=1"
if not defined NEED_PY python -c "import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)" >nul 2>nul || set "NEED_PY=1"
if defined NEED_PY (
  call :install "Python 3.12" Python.Python.3.12 "--scope user"
  if errorlevel 1 goto fail
  set "PATH=%LOCALAPPDATA%\Programs\Python\Python312;%LOCALAPPDATA%\Programs\Python\Python312\Scripts;%PATH%"
  python -c "import sys; sys.exit(0 if sys.version_info >= (3, 8) else 1)" >nul 2>nul
  if errorlevel 1 (
    echo Python was installed, but this window cannot see it yet. Close it and run this again.
    goto failpause
  )
)
:pyok

rem git is only needed when the libraries are not bundled in deps\ (a release bundles them)
where git >nul 2>nul
if errorlevel 1 if not exist "%~dp0deps\" (
  call :install "Git" Git.Git ""
  if not errorlevel 1 set "PATH=%ProgramFiles%\Git\cmd;%PATH%"
  where git >nul 2>nul || echo [!] git is not visible here: the first build downloads the libraries with it. Get it from git-scm.com, then run this again.
)

if /i "%~1"=="update" (
  if exist "%~dp0.git" (
    echo This folder is a git clone: update it with: start-windows.bat pull
    goto failpause
  )
  python tools\update.py apply
  if errorlevel 1 (
    echo The update did not finish: nothing was changed ^(see above^).
    goto failpause
  )
  rem the update may have replaced this file: hand over to the new copy for the build and start (no call: this copy is
  rem not read again, and its exit code is the new copy's). The whole block is read before it runs.
  "%~f0" --updated
)
set "HERE=%~dp0"
if not "%HERE:~60,1%"=="" echo [!] This folder's path is long: move the clone to something like C:\gta (Windows stops at 260 characters when it builds).
if /i "%~1"=="pull" (
  git pull --ff-only || (echo git pull failed: fix that first. & goto failpause)
)

rem bundled libraries (deps\) that are not the ones this source needs (an update changed the pins): fetched again, with git
if not exist "deps\manifest.json" goto depsok
python tools\deps.py check >nul 2>nul
if not errorlevel 1 goto depsok
echo The libraries in deps\ are not the ones this version needs. Fetching them now ^(needs git, a few minutes^)...
where git >nul 2>nul
if not errorlevel 1 goto gitok
call :install "Git" Git.Git ""
if errorlevel 1 goto fail
set "PATH=%ProgramFiles%\Git\cmd;%PATH%"
:gitok
python tools\deps.py fetch
if errorlevel 1 (
  echo The libraries could not be fetched: see the output above. Check the internet connection and that git works, then run this again.
  goto failpause
)
:depsok

echo --- checking this computer (nothing is changed) ---
python tools\doctor.py
echo --- building the launcher ---
if not exist "%~dp0GTAStoriesLauncher.exe" echo First run: building your own launcher from the source in this folder. The first time it downloads the compiler, about 190 MB, and takes a few minutes. Nothing prebuilt is run.
python tools\build.py --launcher || (echo The launcher did not build: see the output above and build\build_launcher.log. & goto failpause)
start "" "%~dp0GTAStoriesLauncher.exe"
exit /b 0

rem every failure ends here, at the top level: an "exit /b 1" inside nested ( ) blocks reaches "cmd /c start-windows.bat"
rem as exit code 0 (found on Windows 2026-12-01: "start-windows.bat update" failed and returned 0)
:failpause
pause
:fail
exit /b 1
:help
echo Usage: start-windows.bat [pull ^| update]
echo Checks this computer, builds the launcher from this folder and starts it.
echo   pull     git pull first ^(fast-forward only; a git clone^)
echo   update   update this folder to the newest release first ^(a folder unpacked from the release's
echo            ...-source.zip; the download's checksum is checked^), then build and start
exit /b 0

rem :install "name" wingetId "extra winget arguments" - asks first, then installs with winget
:install
where winget >nul 2>nul
if errorlevel 1 (
  echo %~1 is not installed, and winget is not available to install it. Get it from the web ^(python.org, git-scm.com^), then run this again.
  pause
  exit /b 1
)
echo %~1 is needed and is not installed on this computer.
choice /c YN /n /m "Install it now with winget? [Y/N] "
if errorlevel 2 (
  echo Skipped. Install %~1 yourself, then run this again.
  pause
  exit /b 1
)
winget install -e --id %~2 %~3 --accept-package-agreements --accept-source-agreements
if errorlevel 1 (
  echo The installation of %~1 did not finish. Install it yourself, then run this again.
  pause
  exit /b 1
)
exit /b 0
