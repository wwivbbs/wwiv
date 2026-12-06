@echo off
setlocal
set "WWIV_PAUSE="
rem Runs install.ps1 without changing the PowerShell execution policy.
rem
rem Windows blocks PowerShell scripts by default, so running install.ps1
rem directly fails with "running scripts is disabled on this system".
rem -ExecutionPolicy Bypass applies only to this one run. Double-click this
rem file, or run it from a command prompt in the WWIV directory. Extra
rem arguments are passed on to install.ps1.

rem Use the full path so a damaged PATH can't hide PowerShell.
set "WWIV_PS=%SystemRoot%\System32\WindowsPowerShell\v1.0\powershell.exe"
"%WWIV_PS%" -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
set WWIV_RC=%ERRORLEVEL%
if "%WWIV_RC%"=="9009" echo Windows PowerShell was not found at "%WWIV_PS%".
if not "%WWIV_RC%"=="0" if not "%WWIV_RC%"=="9009" echo install.ps1 failed with error code %WWIV_RC%.

rem Keep the window open on an error, and when cmd.exe was started with /c,
rem so the messages can be read. Double-clicking starts it that way, but so
rem does running install.cmd from PowerShell or another program, so those
rem runs also wait for a key. Delayed expansion keeps an & in the folder
rem path from being treated as a command separator. The quotes are removed
rem first because the comparison fails on Explorer's quoted command line.
if not "%WWIV_RC%"=="0" set WWIV_PAUSE=1
setlocal enabledelayedexpansion
set "WWIV_CMD=!cmdcmdline:"=!"
if /i not "!WWIV_CMD:/c=!"=="!WWIV_CMD!" set WWIV_PAUSE=1
if defined WWIV_PAUSE pause
endlocal
endlocal & exit /b %WWIV_RC%
