@echo off
setlocal
REM HeddleControl + HeddleRack standalone loader - one-click test (no Ableton).
REM (0.1.17 rename: HeddleRack -> HeddleControl, HeddleLink -> HeddleRack;
REM  discovery still finds the legacy bundle names as a fallback.)
REM 0.1.16 bat fix: NO parenthesized blocks anywhere - cmd.exe mis-parses
REM quotes/parens inside if(...) echo blocks (the 0.1.15 bat died with
REM ". was unexpected at this time"). Everything uses goto labels now.
REM
REM The bat only locates the loader exe. All VST3 discovery happens INSIDE
REM heddle_loader.exe, in this order:
REM   1. HKCU\Software\Heddle\Remembered\Vst3Dir  (the MSI installer's
REM      remember-paths record - your actual 0.1.14c install, e.g.
REM      "D:\Program Files\VST Plug-ins x64\VST3")
REM   2. the last Vst3Dir= line in %USERPROFILE%\Heddle\remember.log
REM   3. C:\Program Files\...\Common Files\VST3
REM   4. the fallback bundle shipped with this loader
REM HeddleRack.vst3 (same remembered dir, else the shipped fallback) is
REM loaded in the same process for the full test.
REM
REM Optional args are passed straight to the loader:
REM   run-loader-test.bat                 full test, auto-discovered paths
REM   run-loader-test.bat <port>          full test, custom listen port
REM   run-loader-test.bat <port> <vst3> [more .vst3 ...]
REM The loader sits NEXT TO this bat inside the MSI install dir (0.1.15:
REM single-MSI ship, user-configurable install dir - no hardcoded path).
set "LOADER=%~dp0heddle_loader.exe"
if not exist "%LOADER%" goto :no_loader

if "%~1"=="" goto :run_default
"%LOADER%" %*
goto :after_run

:run_default
"%LOADER%" 9100

:after_run
echo.
echo Loader exited. Log + any crash dumps: %USERPROFILE%\HeddleProxy\
pause
exit /b 0

:no_loader
echo Loader not installed - heddle_loader.exe is not next to this bat.
echo Run the Heddle installer first. The loader lives in the install
echo dir's loader subfolder, e.g. C:\Program Files\Heddle\loader
exit /b 1
