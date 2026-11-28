NetFoss 1.25 for running DOS FOSSIL doors under WWIV on Windows.

NETF125.ZIP is NetFoss, a freeware telnet FOSSIL driver by PC Micro. It's
kept here because pcmicro.com, its home, is offline. It isn't part of the
WWIV release (antivirus programs often flag it as malware, a false
positive; see #1664), so this directory isn't packaged.

To use it:

1) Download NETF125.ZIP:
   https://github.com/wwivbbs/wwiv/raw/main/doors/netfoss/NETF125.ZIP

2) Unzip it into the netfoss directory under your BBS directory
   (e.g. C:\wwiv\netfoss), or into the directory NETFOSS_DIR in wwiv.ini
   names. WWIV looks for netfoss.com there.

3) From an administrator command prompt, copy netfoss.dll to
   %WINDIR%\system32.

4) Set the chain's Exec Mode to NetFoss in ChainEdit (or the FOSSIL
   option of an external editor in wwivconfig).

See https://docs.wwivbbs.org/en/latest/chains/nf/
