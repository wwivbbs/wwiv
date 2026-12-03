@echo off
setlocal
rem Runs install.ps1 without changing the PowerShell execution policy.
rem
rem Windows blocks PowerShell scripts by default, so running install.ps1
rem directly fails with "running scripts is disabled on this system".
rem -ExecutionPolicy Bypass applies only to this one run. Double-click this
rem file, or run it from a command prompt in the WWIV directory. Extra
rem arguments are passed on to install.ps1.

powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0install.ps1" %*
set WWIV_RC=%ERRORLEVEL%
if not "%WWIV_RC%"=="0" echo install.ps1 failed with error code %WWIV_RC%.

rem Keep the window open on an error, and when this was started by
rem double-clicking (cmd.exe was run with /c), so the messages can be read.
if not "%WWIV_RC%"=="0" set WWIV_PAUSE=1
echo %cmdcmdline% | find /i "/c" >nul && set WWIV_PAUSE=1
if defined WWIV_PAUSE pause
endlocal & exit /b %WWIV_RC%
