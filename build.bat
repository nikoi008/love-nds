@echo off
rem Build LOVE game folders into Nintendo DS ROMs (Windows).
rem
rem   Drag a game folder (one with a main.lua) onto this file, or run
rem     build.bat path\to\game [more\games ...]
rem   With no arguments, every folder in examples\ and games\ is built.
rem
rem ROMs are written to out\<folder name>.nds. When a single game is built
rem and melonDS is found (MELONDS variable, PATH, or Downloads\melonDS*),
rem it is started with the new ROM.
rem
rem Needs Python with Pillow (run install.bat once). BlocksDS is not needed.

setlocal EnableExtensions
set "ROOT=%~dp0"
set "NOPAUSE="
if /i "%~1"=="--no-pause" (
    set "NOPAUSE=1"
    shift
)
cd /d "%ROOT%"

call :find_python
if errorlevel 1 goto finish_fail
%PY% -c "import PIL" >nul 2>nul
if errorlevel 1 (
    echo Pillow is not installed. Run install.bat first.
    goto finish_fail
)

if not exist "%ROOT%out" mkdir "%ROOT%out"
set /a COUNT=0
set /a FAILED=0
set "LAST="
set "FROM_ARGS="

if "%~1"=="" goto build_all
set "FROM_ARGS=1"
:next_arg
if "%~1"=="" goto summary
call :build_one "%~f1"
shift
goto next_arg

:build_all
for /d %%G in ("%ROOT%examples\*" "%ROOT%games\*") do call :build_one "%%~fG"
goto summary

:build_one
if not exist "%~1\main.lua" (
    echo [skip] "%~1" has no main.lua
    exit /b 0
)
set /a COUNT+=1
echo.
echo == %~nx1
%PY% "%ROOT%tools\lovends\lovends.py" build "%~1" -o "%ROOT%out\%~nx1.nds"
if errorlevel 1 (
    set /a FAILED+=1
    echo [FAILED] "%~nx1"
    exit /b 0
)
set "LAST=%ROOT%out\%~nx1.nds"
exit /b 0

:summary
echo.
if %COUNT%==0 (
    echo No games found. A game folder needs a main.lua.
    goto finish_fail
)
if not %FAILED%==0 (
    echo %FAILED% of %COUNT% builds FAILED - see the messages above.
    goto finish_fail
)
echo Built %COUNT% ROM(s) into %ROOT%out
if not defined FROM_ARGS goto finish_ok
if not %COUNT%==1 goto finish_ok
call :find_melonds
if errorlevel 1 goto finish_ok
start "" "%MELONDS%" "%LAST%"

:finish_ok
if not defined NOPAUSE pause
exit /b 0

:finish_fail
if not defined NOPAUSE pause
exit /b 1

:find_python
set "PY="
py -3 -c "import sys" >nul 2>nul && set "PY=py -3"
if defined PY exit /b 0
python -c "import sys" >nul 2>nul && set "PY=python"
if defined PY exit /b 0
echo Python 3.8 or newer is needed: https://www.python.org/downloads/
exit /b 1

:find_melonds
if defined MELONDS if exist "%MELONDS%" exit /b 0
for %%M in (melonDS.exe) do if not "%%~$PATH:M"=="" (
    set "MELONDS=%%~$PATH:M"
    exit /b 0
)
for /d %%D in ("%USERPROFILE%\Downloads\melonDS*") do if exist "%%~D\melonDS.exe" (
    set "MELONDS=%%~D\melonDS.exe"
    exit /b 0
)
exit /b 1
