<#
.SYNOPSIS
  Runs a real wwivd and BBS on this computer and checks that calls work.

.DESCRIPTION
  CI only compiles the Windows parts of wwivd. This script runs them: calls in
  socket mode and pipe mode, two callers at once, hanging up, a busy BBS, the
  @telnet: and @rlogin: proxies, a call over IPv6, the HTTP status server, and stopping wwivd with a caller on.

  It works on a copy of the BBS in a temporary directory, on ports of its own,
  so the BBS in -BbsDir isn't changed and can be running. Downloads and logs
  aren't copied.

  The results are printed and saved in wwivd-test-<date>.zip in the current
  directory, with wwivd's and the BBS's logs from the test.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File builds\win\test-wwivd.ps1 -BbsDir C:\wwiv

  Tests the wwivd.exe and bbs.exe installed in C:\wwiv.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File builds\win\test-wwivd.ps1 -BbsDir C:\wwiv -BinDir _build\windows-x86-debug

  Tests the programs from a build, with C:\wwiv's data.
#>
param(
  # An installed BBS (with config.json) to copy.
  [Parameter(Mandatory = $true)][string]$BbsDir,
  # Where wwivd and bbs are: an install, or a CMake build directory.
  [string]$BinDir = $BbsDir,
  [int]$TelnetPort = 42323,
  [int]$HttpPort = 45948,
  # Keep the copy of the BBS when done.
  [switch]$Keep
)

# Works in Windows PowerShell 5.1. It also runs on Linux (without the pipe
# mode tests) to check the script itself.
Set-StrictMode -Version 2
$ErrorActionPreference = 'Stop'
$onWindows = [Environment]::OSVersion.Platform -eq 'Win32NT'
$exe = if ($onWindows) { '.exe' } else { '' }

function Find-Program([string]$name) {
  foreach ($p in @("$name$exe", (Join-Path $name "$name$exe"))) {
    $path = Join-Path $BinDir $p
    if (Test-Path -LiteralPath $path -PathType Leaf) { return (Resolve-Path -LiteralPath $path).ProviderPath }
  }
  throw "Can't find $name$exe in $BinDir"
}

$BbsDir = (Resolve-Path -LiteralPath $BbsDir).ProviderPath.TrimEnd('\', '/')

# Makes full paths under $BbsDir in $text (JSON or INI) relative to it:
# C:\wwiv\msgs is msgs. wwivd and the BBSes run in the copy's directory, so
# there they lead to the copy.
function ConvertTo-RelativePaths([string]$text) {
  # A separator is \ or /, or \\ in JSON.
  $sep = '(?:\\\\|\\|/)'
  $prefix = (($BbsDir -split '[\\/]' | ForEach-Object { [regex]::Escape($_) }) -join $sep)
  # Not in the middle of a longer path.
  $start = '(?<![\w:\\/.])'
  $text = [regex]::Replace($text, "$start$prefix$sep(?=[^\s`"\\/])", '', 'IgnoreCase')
  # The BBS directory itself.
  return [regex]::Replace($text, "$start$prefix${sep}?(?=[\s`"]|`$)", '.', 'IgnoreCase')
}

$configFile = Join-Path $BbsDir 'config.json'
if (-not (Test-Path -LiteralPath $configFile)) { throw "There is no config.json in $BbsDir" }
$config = (ConvertTo-RelativePaths (Get-Content -LiteralPath $configFile -Raw) | ConvertFrom-Json).config
# The copy must not lead back to the real BBS's files.
foreach ($p in $config.PSObject.Properties) {
  if ($p.Name -match '(dir|dir_format)$' -and $p.Value -is [string]) {
    if ([IO.Path]::IsPathRooted($p.Value) -or $p.Value -match '\.\.') {
      throw "$($p.Name) in config.json is '$($p.Value)', which isn't under $BbsDir, so the test could change files outside its copy. Use a BBS that has all of its directories under one, such as a new install."
    }
  }
}
$wwivd = Find-Program 'wwivd'
$bbs = Find-Program 'bbs'

$stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
$work = Join-Path ([IO.Path]::GetTempPath()) "wwivd-test-$stamp"
$root = Join-Path $work 'bbs'
$out = Join-Path $work 'results'
New-Item -ItemType Directory -Path $root, $out | Out-Null
$report = Join-Path $out 'report.txt'
$script:failed = 0
$script:daemon = $null
$script:mode = ''

function Write-Report([string]$text) {
  Write-Host $text
  Add-Content -LiteralPath $report -Value $text
}

function Check([bool]$ok, [string]$what, [string]$detail = '') {
  if (-not $ok) { $script:failed++ }
  $word = if ($ok) { 'PASS' } else { 'FAIL' }
  $more = if ($detail) { " ($detail)" } else { '' }
  Write-Report "$word  $($script:mode): $what$more"
}

# Runs $test until it returns something true or $seconds pass. Returns the
# seconds it took, or -1 if it never did.
function Wait-For([int]$seconds, [scriptblock]$test) {
  $watch = [Diagnostics.Stopwatch]::StartNew()
  while ($true) {
    if (& $test) { return [math]::Round($watch.Elapsed.TotalSeconds, 1) }
    if ($watch.Elapsed.TotalSeconds -ge $seconds) { return -1 }
    Start-Sleep -Milliseconds 200
  }
}

function Copy-Bbs {
  Write-Host "Copying $BbsDir to $root"
  $skip = @('dloads', 'logs', 'e', 'temp', 'batch', 'netfoss')
  if ($config.dloadsdir) { $skip += $config.dloadsdir.Trim('\', '/') }
  if ($config.logdir) { $skip += $config.logdir.Trim('\', '/') }
  foreach ($item in Get-ChildItem -LiteralPath $BbsDir) {
    if ($item.PSIsContainer) {
      if ($skip -contains $item.Name) { continue }
      Copy-Item -LiteralPath $item.FullName -Destination $root -Recurse
    } elseif ($item.Extension -in '.json', '.ini', '.dat') {
      Copy-Item -LiteralPath $item.FullName -Destination $root
    }
  }
  foreach ($dir in @($config.dloadsdir, $config.logdir, 'logs')) {
    if ($dir) { New-Item -ItemType Directory -Force -Path (Join-Path $root $dir) | Out-Null }
  }
  # Latin-1 keeps every byte as it is, whatever the file's encoding.
  $latin1 = [Text.Encoding]::GetEncoding(28591)
  $files = @(Get-ChildItem -LiteralPath $root -File) +
    @(Get-ChildItem -LiteralPath (Join-Path $root $config.datadir) -File)
  foreach ($file in $files | Where-Object { $_.Extension -in '.json', '.ini' }) {
    $text = [IO.File]::ReadAllText($file.FullName, $latin1)
    $new = ConvertTo-RelativePaths $text
    if ($new -cne $text) { [IO.File]::WriteAllText($file.FullName, $new, $latin1) }
  }
  # Left by nodes that are running in the real BBS.
  # instance.dat would show their callers as online here too, and wwivd doesn't
  # give out those nodes. The BBS makes a new one.
  foreach ($left in 'nodeinuse.*', 'instance.dat') {
    Get-ChildItem -LiteralPath (Join-Path $root $config.datadir) -Filter $left | Remove-Item -Force
  }
}

function Start-Wwivd([string]$name, [string]$dataMode, [string]$command, [int]$nodes) {
  $script:mode = $name
  $json = @{ wwivd = @{
      telnet_port = $TelnetPort; ssh_port = -1; binkp_port = -1
      do_network_callouts = $false; do_beginday_event = $false
      http_port = $HttpPort; launch_minimized = $true; shutdown_grace_seconds = 5
      bbses = @(@{
          key = 84; name = 'TEST'; description = 'Test'; require_ansi = $false
          telnet_cmd = $command; ssh_cmd = ''; working_directory = ''
          start_node = 1; end_node = $nodes; local_node = $nodes + 1
          data_mode = $dataMode; wwiv_bbs = $true
        })
      blocking = @{
        mailer_mode = $false; auto_blocklist = $false; use_badip_txt = $false
        use_goodip_txt = $false; max_concurrent_sessions = 10
      }
    }
  }
  # Without a byte order mark, which the JSON parser doesn't expect.
  [IO.File]::WriteAllText((Join-Path (Join-Path $root $config.datadir) 'wwivd.json'),
    ($json | ConvertTo-Json -Depth 6), (New-Object Text.UTF8Encoding $false))
  $start = @{ FilePath = $wwivd; WorkingDirectory = $root; PassThru = $true
    ArgumentList = @("--bbsdir=`"$root`"", '--v=1') }
  if ($onWindows) { $start.WindowStyle = 'Minimized' }
  $script:daemon = Start-Process @start
  # Keeps the exit code available after it exits.
  $null = $script:daemon.Handle
  $took = Wait-For 20 { (Get-Used) -ge 0 }
  Check ($took -ge 0) 'wwivd starts and answers over HTTP' "$took seconds"
  return $took -ge 0
}

function Get-Json([string]$path) {
  Invoke-RestMethod -UseBasicParsing -TimeoutSec 5 -Uri "http://127.0.0.1:$HttpPort$path"
}

# How many nodes wwivd has given out, or -1 if it doesn't answer.
function Get-Used {
  try { return (Get-Json '/status').status.used_instances } catch { return -1 }
}

# The process ids of the BBSes wwivd has started, the lowest node's first. A
# node keeps its last one after the caller hangs up. This can't go by
# 'connected', which is false until the caller logs on.
function Get-NodePids {
  @((Get-Json '/instances').status.lines | Where-Object { $_.pid -gt 0 } | ForEach-Object { $_.pid })
}

function Test-Running([int]$id) { $null -ne (Get-Process -Id $id -ErrorAction SilentlyContinue) }

function New-Call([Net.IPAddress]$address = [Net.IPAddress]::Loopback) {
  $client = New-Object Net.Sockets.TcpClient $address.AddressFamily
  $client.Connect($address, $TelnetPort)
  return $client
}

# Reads until $seconds pass without the text matching $pattern, or the other
# side hangs up. Returns what came, leaving out bytes that aren't printable.
function Read-Call($client, [int]$seconds, [string]$pattern = '\w{3}') {
  $text = ''
  $buffer = New-Object byte[] 4096
  $watch = [Diagnostics.Stopwatch]::StartNew()
  while ($watch.Elapsed.TotalSeconds -lt $seconds -and $text -notmatch $pattern) {
    if ($client.Client.Poll(200000, [Net.Sockets.SelectMode]::SelectRead)) {
      try { $n = $client.GetStream().Read($buffer, 0, $buffer.Length) } catch { break }
      if ($n -le 0) { break }
      for ($i = 0; $i -lt $n; $i++) {
        if ($buffer[$i] -ge 32 -and $buffer[$i] -lt 127) { $text += [char]$buffer[$i] }
      }
    }
  }
  return $text
}

# True once the other side has closed the connection.
function Test-HungUp($client) {
  $buffer = New-Object byte[] 4096
  try {
    while ($client.Client.Poll(0, [Net.Sockets.SelectMode]::SelectRead)) {
      if ($client.GetStream().Read($buffer, 0, $buffer.Length) -le 0) { return $true }
    }
  } catch { return $true }
  return $false
}

function Send-Call($client, [string]$text) {
  $bytes = [Text.Encoding]::ASCII.GetBytes($text)
  $client.GetStream().Write($bytes, 0, $bytes.Length)
}

# Asks wwivd to stop the way Ctrl-C in its window does.
function Send-CtrlC([int]$id) {
  if (-not $onWindows) { & kill -INT $id; return }
  # Only a process attached to wwivd's console can do it, and this one would
  # lose its own window, so use another.
  $code = @"
`$k = Add-Type -PassThru -Name Con -Namespace WwivdTest -MemberDefinition '
[DllImport("kernel32.dll", SetLastError=true)] public static extern bool FreeConsole();
[DllImport("kernel32.dll", SetLastError=true)] public static extern bool AttachConsole(uint id);
[DllImport("kernel32.dll", SetLastError=true)] public static extern bool SetConsoleCtrlHandler(IntPtr h, bool add);
[DllImport("kernel32.dll", SetLastError=true)] public static extern bool GenerateConsoleCtrlEvent(uint e, uint group);'
[void]`$k::FreeConsole()
if (-not `$k::AttachConsole($id)) { exit 1 }
[void]`$k::SetConsoleCtrlHandler([IntPtr]::Zero, `$true)
if (-not `$k::GenerateConsoleCtrlEvent(0, 0)) { exit 2 }
Start-Sleep -Seconds 1
exit 0
"@
  $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($code))
  $p = Start-Process -FilePath (Get-Process -Id $PID).Path -PassThru -Wait -WindowStyle Hidden `
    -ArgumentList '-NoProfile', '-EncodedCommand', $encoded
  if ($p.ExitCode -ne 0) { Write-Report "NOTE  $($script:mode): sending Ctrl-C failed: $($p.ExitCode)" }
}

function Stop-Wwivd {
  if ($script:daemon -and -not $script:daemon.HasExited) {
    Send-CtrlC $script:daemon.Id
    $took = Wait-For 40 { $script:daemon.HasExited }
    if ($took -lt 0) { $script:daemon.Kill() }
    return $took
  }
  return -1
}

function Save-Logs([string]$name) {
  $dir = Join-Path $out $name
  New-Item -ItemType Directory -Force -Path $dir | Out-Null
  foreach ($log in Get-ChildItem -LiteralPath $root -Recurse -Filter '*.log') {
    Move-Item -Force -LiteralPath $log.FullName -Destination $dir -ErrorAction SilentlyContinue
  }
}

function Test-Calls([string]$dataMode, [string]$command) {
  $calls = @()
  try {
    if (-not (Start-Wwivd $dataMode $dataMode $command 2)) { return }
    $one = New-Call; $calls += $one
    $text = Read-Call $one 30
    Check ($text -match '\w{3}') 'the BBS answers a caller' $text.Substring(0, [math]::Min(50, $text.Length))
    $took = Wait-For 10 { @(Get-NodePids).Count -gt 0 }
    Check ($took -ge 0) 'wwivd reports the BBS''s process id'
    # Without one, the checks of the processes below would mean nothing.
    if ($took -lt 0) { return }
    $firstPid = @(Get-NodePids)[0]
    Check (Test-Running $firstPid) 'the first caller''s BBS is running' "pid $firstPid"
    $two = New-Call; $calls += $two
    Check ((Read-Call $two 30) -match '\w{3}') 'the BBS answers a second caller'
    Check ((Get-Used) -eq 2) 'both nodes are in use' "$(Get-Used) in use"
    $three = New-Call; $calls += $three
    $text = Read-Call $three 15 'BUSY'
    Check ($text -match 'BUSY') 'a third caller is told BUSY' $text

    # The second BBS must notice, though the first is still running: on
    # Windows a socket stays open while any process has it.
    $two.Close()
    $took = Wait-For 90 { (Get-Used) -eq 1 }
    Check ($took -ge 0) 'hanging up frees the node' "$took seconds"
    Check (Test-Running $firstPid) 'the first caller''s BBS is still running'
    Check (-not (Test-HungUp $one)) 'the first caller is still connected'
    Send-Call $one "NOBODY`r"
    Check ((Read-Call $one 15) -match '\w{3}') 'the first caller still gets answers'

    $again = New-Call; $calls += $again
    Check ((Read-Call $again 30) -match '\w{3}') 'the freed node takes another caller'
    $again.Close()

    foreach ($path in '/status', '/instances', '/blocking', '/laston', '/sysop') {
      $ok = $true; $why = ''
      try { $null = Get-Json $path } catch { $ok = $false; $why = "$_" }
      Check $ok "HTTP $path" $why
    }

    $nodes = @(Get-NodePids)
    Check ($nodes -contains $firstPid) 'wwivd still reports the first caller''s BBS'
    $null = Read-Call $one 1 'nothing: this only drops what came before'
    $took = Stop-Wwivd
    Check ($took -ge 0) 'Ctrl-C stops wwivd with a caller on' "$took seconds"
    Check ((Read-Call $one 2 'shutting down') -match 'shutting down') 'the caller was warned first'
    $closed = Wait-For 5 { Test-HungUp $one }
    Check ($closed -ge 0) 'the caller is hung up'
    $left = @($nodes | Where-Object { Test-Running $_ })
    Check ($left.Count -eq 0) 'no BBS is left running' "$($left.Count) left"
  } finally {
    foreach ($c in $calls) { $c.Close() }
    $null = Stop-Wwivd
    Save-Logs $dataMode
  }
}

function Test-Proxy([string]$kind) {
  $listener = New-Object Net.Sockets.TcpListener ([Net.IPAddress]::Loopback), 0
  $listener.Start()
  $caller = $null; $remote = $null
  try {
    $port = $listener.LocalEndpoint.Port
    if (-not (Start-Wwivd "$kind proxy" 'socket' "@${kind}:127.0.0.1:$port" 2)) { return }
    $caller = New-Call
    if ((Wait-For 15 { $listener.Pending() }) -lt 0) {
      Check $false 'connects to the other system'
      return
    }
    $remote = $listener.AcceptTcpClient()
    Check $true 'connects to the other system'
    if ($kind -eq 'rlogin') {
      Check ((Read-Call $remote 10 'ansi/\d+') -match 'ansi/\d+') 'the other system gets the rlogin handshake'
      # Its answer, which isn't for the caller.
      $remote.GetStream().WriteByte(0)
    }
    Send-Call $caller 'from caller'
    Check ((Read-Call $remote 10 'from caller') -match 'from caller') 'the other system gets what the caller types'
    Send-Call $remote 'from remote'
    Check ((Read-Call $caller 10 'from remote') -match 'from remote') 'the caller gets what the other system sends'
    $remote.Close()
    $took = Wait-For 15 { Test-HungUp $caller }
    Check ($took -ge 0) 'the caller is hung up when the other system closes' "$took seconds"
    $took = Wait-For 15 { (Get-Used) -eq 0 }
    Check ($took -ge 0) 'the node is freed' "$took seconds"
  } finally {
    if ($caller) { $caller.Close() }
    if ($remote) { $remote.Close() }
    $listener.Stop()
    $null = Stop-Wwivd
    Save-Logs "$kind-proxy"
  }
}

function Test-IPv6([string]$command) {
  $caller = $null
  try {
    if (-not (Start-Wwivd 'ipv6' 'socket' $command 1)) { return }
    try { $caller = New-Call ([Net.IPAddress]::IPv6Loopback) } catch {
      Check $false "wwivd takes calls over IPv6: $_"
      return
    }
    $text = Read-Call $caller 30 'WWIV'
    Check ($text -match 'WWIV') 'the BBS answers a caller' "`"$($text.Substring(0, [math]::Min(50, $text.Length)))`""
    $remote = @((Get-Json '/instances').status.lines | Where-Object { $_.remote })[0].remote
    Check ($remote -eq '::1') "wwivd has the caller's address" $remote
  } finally {
    if ($caller) { $caller.Close() }
    $null = Stop-Wwivd
    Save-Logs 'ipv6'
  }
}

# The BBSes that wwivd starts inherit these, and use them ahead of the current
# directory, so they could lead to the real BBS. Put back when done.
$savedEnv = @{}
foreach ($name in 'WWIV_DIR', 'WWIV_CONFIG_DIR', 'WWIV_LOG_DIR', 'WWIV_BIN_DIR', 'WWIV_INSTANCE') {
  if (Test-Path "Env:$name") { $savedEnv[$name] = (Get-Item "Env:$name").Value }
}

$zip = Join-Path (Get-Location).ProviderPath "wwivd-test-$stamp.zip"
try {
  foreach ($name in $savedEnv.Keys) { Remove-Item "Env:$name" }
  Copy-Bbs
  Write-Report "wwivd: $((& $wwivd --version) -join ' ')"
  Write-Report "OS: $([Environment]::OSVersion.VersionString); PowerShell $($PSVersionTable.PSVersion)"
  $socketCommand = "`"$bbs`" -XT -H@H -N@N"
  $tests = @({ Test-Calls 'socket' $socketCommand }, { Test-Proxy 'telnet' }, { Test-Proxy 'rlogin' })
  if ([Net.Sockets.Socket]::OSSupportsIPv6) { $tests += { Test-IPv6 $socketCommand } }
  else { Write-Report 'NOTE  ipv6: not tested, since this computer has no IPv6' }
  if ($onWindows) { $tests += { Test-Calls 'pipe' "`"$bbs`" -XP -N@N" } }
  foreach ($test in $tests) {
    # One that can't go on doesn't keep the others from running.
    try { & $test } catch { Check $false "stopped: $_" }
  }
  $script:mode = 'all'
  if ($script:failed) { Write-Report "$($script:failed) checks FAILED" } else { Write-Report 'Every check passed' }
} finally {
  foreach ($name in $savedEnv.Keys) { Set-Item "Env:$name" $savedEnv[$name] }
  Compress-Archive -Path (Join-Path $out '*') -DestinationPath $zip -Force
  Write-Host "Results: $zip"
  if ($Keep) { Write-Host "Kept: $work" } else { Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue }
}
exit [int]($script:failed -gt 0)
