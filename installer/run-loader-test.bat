@echo off
setlocal
REM HeddleProxy + HeddleBridge standalone loader - one-click test (no Ableton).
REM
REM The bat only locates the loader exe. All VST3 discovery happens INSIDE
REM heddle_loader.exe, in this order:
REM   1. HKCU\Software\Heddle\Remembered\Vst3Dir  (the MSI installer's
REM      remember-paths record - your actual 0.1.14c install, e.g.
REM      "D:\Program Files\VST Plug-ins x64\VST3")
REM   2. the last Vst3Dir= line in %USERPROFILE%\Heddle\remember.log
REM   3. C:\Program Files\...\Common Files\VST3
REM   4. the fallback bundle shipped with this loader
REM HeddleBridge.vst3 (same remembered dir, else the shipped fallback) is
REM loaded in the same process for the full test.
REM
REM Optional args are passed straight to the loader:
REM   run-loader-test.bat                 full test, auto-discovered paths
REM   run-loader-test.bat <port>          full test, custom listen port
REM   run-loader-test.bat <port> <vst3> [more .vst3 ...]
REM The loader sits NEXT TO this bat inside the MSI install dir (0.1.15:
REM single-MSI ship, user-configurable install dir - no hardcoded path).
set "LOADER=%~dp0heddle_loader.exe"
if not exist "%LOADER%" (
  echo Loader not installed. Run the Heddle installer first - the loader lives
  echo in the install dir's "loader" subfolder (default: C:\Program Files\Heddle\loader).
  exit /b 1
)
if "%~1"=="" (
  "%LOADER%" 9100
) else (
  "%LOADER%" %*
)
echo.
echo Loader exited. Log + any crash dumps: %%USERPROFILE%%\HeddleProxy\
pause
