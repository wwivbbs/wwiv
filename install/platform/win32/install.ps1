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

function WWIV-Unzip {
  Param($ZipFile, $Dir)
  Say .\unzip.exe -qq -o $ZipFile -d $Dir
}

function YesNo {
  Param ($Prompt)
    while("y","n" -notcontains $answer)
    {
	    $answer = Read-Host $Prompt "(y/n)"
    }  
    return ($Answer -eq 'y')
}

function UnzipFiles {
    WWIV-Unzip -ZipFile inifiles.zip -Dir .
    WWIV-Unzip -ZipFile gfiles.zip -Dir gfiles
    WWIV-Unzip -ZipFile scripts.zip -Dir scripts
    WWIV-Unzip -ZipFile data.zip -Dir data
    WWIV-Unzip -ZipFile regions.zip -Dir data
    WWIV-Unzip -ZipFile zip-city.zip -Dir data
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
    $s.Arguments = '/k cd /d "' + $Dir + '"'
    $s.WorkingDirectory = $Dir
    $s.WindowStyle = 1
    $s.Description = 'WWIV Command Prompt'
    $icon = Join-Path $Dir 'wwivconfig.exe'
    if (-not (Test-Path -LiteralPath $icon)) {
      $icon = Join-Path $Dir 'bbs.exe'
    }
    if (Test-Path -LiteralPath $icon) {
      $s.IconLocation = $icon + ',0'
    }
    $s.Save()
    Write-Host "Created or updated the WWIV Command Prompt shortcut on your desktop." -ForegroundColor Green
    Write-Host "Use it to run wwivconfig, wwivd, and bbs from the WWIV directory." -ForegroundColor Green
  }
  catch {
    Write-Host "Warning: could not create the WWIV Command Prompt shortcut:" -ForegroundColor Yellow
    Write-Host $_.Exception.Message -ForegroundColor Yellow
  }
}

$wwivDir = (Resolve-Path -LiteralPath .).Path

if (Test-Path config.dat) {
  Write-Host "Looks like there's already a WWIV install."  -ForegroundColor Red
  Write-Host "If you really meant to install, please check the target directory"  -ForegroundColor Red
  Write-Host "before trying again.  Aborting the install."  -ForegroundColor Red
  WWIV-CreateCommandPromptShortcut -Dir $wwivDir
  Exit
}

# ******************************* run INIT to convert data files to
# ******************************* v5.00 format
if (!(YesNo -Prompt "Do you want to install WWIV 5?")) {
    Say "That's ok, Thanks anyway"
    Exit
}

UnzipFiles
Say wwivconfig.exe
WWIV-CreateCommandPromptShortcut -Dir $wwivDir

Write-Host "Installation Complete" -ForegroundColor Green
Write-Host ""
Write-Host "NetFoss isn't included with WWIV. To run DOS doors with NetFoss," -ForegroundColor Yellow
Write-Host "download NETF125.ZIP from:" -ForegroundColor Yellow
Write-Host "  https://github.com/wwivbbs/wwiv/raw/main/doors/netfoss/NETF125.ZIP"
Write-Host "and unzip it into the netfoss directory here, then copy netfoss.dll" -ForegroundColor Yellow
Write-Host "to $env:WINDIR\system32 from an administrator prompt. See:" -ForegroundColor Yellow
Write-Host "  https://docs.wwivbbs.org/en/latest/chains/nf/"
Write-Host ""
Write-Host "If you need any assistance, check out the docs or find us on IRC." -ForegroundColor DarkCyan
