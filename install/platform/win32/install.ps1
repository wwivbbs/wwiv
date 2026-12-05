cls
# Work in the directory that contains this script (the extracted WWIV
# folder), even if PowerShell was started somewhere else.
if ($PSScriptRoot) {
  Set-Location -LiteralPath $PSScriptRoot
}

Write-Output ""
Write-Host  WWIV Installer -ForegroundColor Yellow
Write-Host  ****************************************************** -ForegroundColor Blue
Write-Output ""
Write-Host  IT IS HIGHLY RECOMMENDED THAT YOU MAKE A COMPLETE BACKUP OF YOUR -ForegroundColor Red
Write-Host  DATA PRIOR TO INSTALLING AND RUNNNING THIS SOFTWARE. -ForegroundColor Red
Write-Output ""
Write-Host  WWIV SOFTWARE SERVICES DISCLAIMS ANY AND ALL RESPONSIBILITY AND -ForegroundColor Red
Write-Host  LIABILITY FOR ANY HARDWARE OR SOFTWARE DAMAGE, CORRUPTION OR LOSS OF -ForegroundColor Re
Write-Host  DATA AS A RESULT OF YOUR USE OF THIS SOFTWARE. -ForegroundColor Red
Write-Output ""
Write-Host         ****************************************************** -ForegroundColor Blue
Write-Output ""
Write-Output ""

function Say {
  Write-host $args -ForegroundColor DarkCyan
}

function YesNo {
  Param ($Prompt)
    while("y","n" -notcontains $answer)
    {
	    $answer = Read-Host $Prompt "(y/n)"
    }  
    return ($Answer -eq 'y')
}

# Returns the WWIV directory as a plain file system path. Resolve-Path's
# .Path can be provider-qualified, such as
# Microsoft.PowerShell.Core\FileSystem::\\server\share\wwiv, when the
# script runs from a UNC share. .ProviderPath never is.
function WWIV-GetInstallDir {
  Param($Location = '.')
  return (Resolve-Path -LiteralPath $Location).ProviderPath
}

# Returns the cmd.exe arguments and working directory for the shortcut.
# A local path is passed only as WorkingDirectory, never on the cmd.exe
# command line, so a % in the path is not expanded by cmd.exe. cmd.exe
# cannot use a UNC path as its current directory, so for a UNC path the
# shortcut starts in the Windows directory and runs pushd, which maps a
# drive letter to the share.
function WWIV-GetShortcutCommand {
  Param($Dir)
  if ($Dir.StartsWith('\\')) {
    return @{
      Arguments = '/k pushd "' + $Dir + '"'
      WorkingDirectory = $env:SystemRoot
    }
  }
  return @{
    Arguments = '/k'
    WorkingDirectory = $Dir
  }
}

# Creates or updates a desktop shortcut that opens a command prompt in the
# WWIV directory. Uses the current user's Desktop (including a OneDrive-
# redirected one). Overwriting an existing shortcut is intentional and
# idempotent. A failure is reported as a warning and does not fail the
# install.
function WWIV-CreateCommandPromptShortcut {
  Param($Dir)
  try {
    $desktop = [Environment]::GetFolderPath('Desktop')
    if ([string]::IsNullOrEmpty($desktop) -or -not (Test-Path -LiteralPath $desktop)) {
      Write-Host "Could not find the current user's Desktop, so the WWIV Command Prompt shortcut was not created." -ForegroundColor Yellow
      return
    }
    $lnkPath = Join-Path $desktop 'WWIV Command Prompt.lnk'
    $w = New-Object -ComObject WScript.Shell
    $s = $w.CreateShortcut($lnkPath)
    $s.TargetPath = Join-Path $env:WINDIR 'system32\cmd.exe'
    $cmd = WWIV-GetShortcutCommand -Dir $Dir
    $s.Arguments = $cmd.Arguments
    $s.WorkingDirectory = $cmd.WorkingDirectory
    $s.WindowStyle = 1
    $s.Description = 'WWIV Command Prompt'
    # wwiv.ico is in the WWIV directory. If it is missing, use the
    # command prompt's own icon.
    $icon = Join-Path $Dir 'wwiv.ico'
    if (-not (Test-Path -LiteralPath $icon)) {
      $icon = $s.TargetPath
    }
    $s.IconLocation = $icon + ',0'
    $s.Save()
    Write-Host "Created or updated the WWIV Command Prompt shortcut on your desktop." -ForegroundColor Green
    Write-Host "Use it to run wwivconfig, wwivd, and bbs from the WWIV directory." -ForegroundColor Green
  }
  catch {
    Write-Host "Warning: could not create the WWIV Command Prompt shortcut:" -ForegroundColor Yellow
    Write-Host $_.Exception.Message -ForegroundColor Yellow
  }
}

$wwivDir = WWIV-GetInstallDir

# WWIV 5.x keeps its settings in config.json. config.dat is from older
# installs.
if ((Test-Path -LiteralPath config.json) -or (Test-Path -LiteralPath config.dat)) {
  Write-Host "WWIV is already installed in this directory, so there is nothing to" -ForegroundColor Green
  Write-Host "install. Only the WWIV Command Prompt shortcut will be refreshed." -ForegroundColor Green
  Write-Host "To install a new BBS, unzip WWIV into an empty directory and run" -ForegroundColor Green
  Write-Host "install.cmd there." -ForegroundColor Green
  Write-Output ""
  WWIV-CreateCommandPromptShortcut -Dir $wwivDir
  Exit
}

# ******************************* run INIT to convert data files to
# ******************************* v5.00 format
if (!(YesNo -Prompt "Do you want to install WWIV 5?")) {
    Say "That's ok, Thanks anyway"
    Exit
}

WWIV-CreateCommandPromptShortcut -Dir $wwivDir

# This script does not unzip the data files or run wwivconfig itself.
# wwivconfig unpacks the data files and creates the BBS the first time
# it runs.
Write-Host ""
Write-Host "To finish the install, open the WWIV Command Prompt shortcut on your" -ForegroundColor Green
Write-Host "desktop (or a command prompt in this directory if there is no shortcut)" -ForegroundColor Green
Write-Host "and run:" -ForegroundColor Green
Write-Host "  wwivconfig"
Write-Host "The first time it runs, wwivconfig unpacks the data files and creates" -ForegroundColor Green
Write-Host "your BBS." -ForegroundColor Green
Write-Host ""
Write-Host "NetFoss isn't included with WWIV. To run DOS doors with NetFoss," -ForegroundColor Yellow
Write-Host "download NETF125.ZIP from:" -ForegroundColor Yellow
Write-Host "  https://github.com/wwivbbs/wwiv/raw/main/doors/netfoss/NETF125.ZIP"
Write-Host "and unzip it into the netfoss directory here, then copy netfoss.dll" -ForegroundColor Yellow
Write-Host "to $env:WINDIR\system32 from an administrator prompt. See:" -ForegroundColor Yellow
Write-Host "  https://docs.wwivbbs.org/en/latest/chains/nf/"
Write-Host ""
Write-Host "If you need any assistance, check out the docs or find us on IRC." -ForegroundColor DarkCyan
