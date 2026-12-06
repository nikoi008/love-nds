@echo off
rem love-nds one-click setup (Windows).
rem
rem 1. checks Python and installs Pillow if it is missing; offers ffmpeg (audio)
rem 2. if BlocksDS is installed (MSYS2 + Wonderful), builds the runtime from
rem    source; otherwise games use the prebuilt runtime in tools\lovends\runtime
rem 3. builds every example into out\
rem
rem MSYS2 is expected in C:\msys64; set MSYS2_ROOT to use another location.

setlocal EnableExtensions
cd /d "%~dp0"
set "ROOT=%~dp0"
title love-nds setup
if not defined MSYS2_ROOT set "MSYS2_ROOT=C:\msys64"
set "MSYS_BASH=%MSYS2_ROOT%\usr\bin\bash.exe"
set "BLOCKSDS_CORE=%MSYS2_ROOT%\opt\wonderful\thirdparty\blocksds\core"

echo.
echo  love-nds setup
echo  --------------
echo.

call :find_python
if errorlevel 1 goto fail

%PY% -c "from PIL import features; import sys; sys.exit(0 if features.check('freetype2') else 1)" >nul 2>nul
if not errorlevel 1 goto have_pillow
echo  Installing Pillow for Python...
%PY% -m pip install --user --upgrade pillow
%PY% -c "from PIL import features; import sys; sys.exit(0 if features.check('freetype2') else 1)" >nul 2>nul
if errorlevel 1 goto no_pillow
:have_pillow
echo  [ok] Python and Pillow

rem ffmpeg converts ogg/mp3/flac and encodes the WavPack music (WAV effects work without it).
where ffmpeg >nul 2>nul && goto have_ffmpeg
if exist "%LOCALAPPDATA%\Microsoft\WinGet\Links\ffmpeg.exe" goto have_ffmpeg
echo.
echo  ffmpeg was not found. It is needed to convert music and ogg/mp3/flac files
echo  (sound effects in WAV format work without it).
where winget >nul 2>nul
if errorlevel 1 goto no_winget
choice /c YN /m " Install ffmpeg now with winget"
if errorlevel 2 goto skip_ffmpeg
winget install -e --id Gyan.FFmpeg --accept-package-agreements --accept-source-agreements
echo  (if ffmpeg is still not found, open a new terminal or sign out and in again)
goto skip_ffmpeg
:no_winget
echo  Install it from https://www.gyan.dev/ffmpeg/builds/ and add it to PATH.
goto skip_ffmpeg
:have_ffmpeg
echo  [ok] ffmpeg
:skip_ffmpeg

if not exist "%BLOCKSDS_CORE%\sys\default_makefiles\rom_arm9\Makefile" goto no_blocksds
if not exist "%MSYS_BASH%" goto no_blocksds
echo  [ok] BlocksDS in %MSYS2_ROOT%
echo.
echo  Building the love-nds runtime with BlocksDS. This takes a minute or two...
echo.
set "ROOTU=%CD:\=/%"
"%MSYS_BASH%" -lc "bash '%ROOTU%/runtime/build.sh' clean" >nul 2>nul
"%MSYS_BASH%" -lc "bash '%ROOTU%/runtime/build.sh'"
if errorlevel 1 goto fail
if not exist "runtime\runtime.nds" goto fail
echo.
echo  [ok] runtime\runtime.nds built
goto examples

:no_blocksds
echo  [--] BlocksDS was not found in %MSYS2_ROOT%.
echo       Games will use the prebuilt runtime: tools\lovends\runtime\love-nds.nds
echo       To build the runtime from source, install BlocksDS
echo       (https://blocksds.skylyrac.net/docs/setup/) and run this again.

:examples
echo.
echo  Building the examples...
call "%ROOT%build.bat" --no-pause
if errorlevel 1 goto fail
echo.
echo  All done. The example ROMs are in the out folder.
echo  To build your own game, drag its folder onto build.bat.
echo.
pause
exit /b 0

:no_pillow
echo.
echo  Pillow (with FreeType) could not be installed. Try:  %PY% -m pip install pillow
goto fail

:fail
echo.
echo  Setup FAILED - see the messages above.
echo.
pause
exit /b 1

:find_python
set "PY="
py -3 -c "import sys" >nul 2>nul && set "PY=py -3"
if defined PY exit /b 0
python -c "import sys" >nul 2>nul && set "PY=python"
if defined PY exit /b 0
echo  Python 3.8 or newer is needed: https://www.python.org/downloads/
echo  (tick "Add python.exe to PATH" in the installer)
exit /b 1
