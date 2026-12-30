# afterglow-test.ps1: unattended Afterglow tests on Windows (PowerShell 5.1 or later). What to run and what to look for: HANDOFF.md
#
#   .\afterglow-test.ps1 check     -Game "D:\GOG\Fallout 4"                     versions, F4SE, graphics card; changes nothing
#   .\afterglow-test.ps1 install   -Game ... -Zip "<archive>.zip"              backs up what it replaces, then installs
#   .\afterglow-test.ps1 run       -Game ... -Test quick|fresh|rain|sky|shadow|lake|loads|hdr|framegen|fgsync|boston|fire|missile|nuke|plain
#   .\afterglow-test.ps1 uninstall -Game ...                                    takes Afterglow out and puts back what was there
#
# Results: .\results\<version>-<test>-<time>\ with summary.txt, Afterglow.log and the pictures. It closes only the game it started.
param([Parameter(Mandatory = $true, Position = 0)][ValidateSet('check', 'install', 'run', 'uninstall')][string]$Do,
      [Parameter(Mandatory = $true)][string]$Game, [string]$Zip = '',
      [ValidateSet('quick', 'fresh', 'rain', 'sky', 'shadow', 'lake', 'loads', 'hdr', 'framegen', 'fgsync', 'boston', 'fire', 'missile', 'nuke', 'plain')][string]$Test = 'quick',
      [string[]]$Set = @(),          # more switches, for example -Set F4RHI_GI=1,F4RHI_SMOKE=0
      [int]$Seconds = 300)           # the longest a run may take, loading included
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$exe = Join-Path $Game 'Fallout4.exe'; $loader = Join-Path $Game 'f4se_loader.exe'
$plugins = Join-Path $Game 'Data\F4SE\Plugins'; $own = Join-Path $plugins 'Afterglow'; $dll = Join-Path $plugins 'Afterglow.dll'; $log = Join-Path $own 'Afterglow.log'
if (-not (Test-Path -LiteralPath $exe)) { throw "No Fallout4.exe in $Game" }
$v = (Get-Item -LiteralPath $exe).VersionInfo; $version = '{0}.{1}.{2}' -f $v.FileMajorPart, $v.FileMinorPart, $v.FileBuildPart
$backup = Join-Path $here ('backup\' + $version)
function GameRuns { @(Get-Process -Name 'Fallout4' -ErrorAction SilentlyContinue) }

if ($Do -eq 'check') {
    "Game:     $version  ($Game)"
    $want = @{ '1.10.163' = 'f4se_1_10_163.dll'; '1.11.240' = 'f4se_1_11_240.dll' }[$version]
    if (-not $want) { 'Afterglow:  does not support this game version (it supports 1.10.163 and 1.11.240)' }
    else { 'F4SE:     ' + $(if ((Test-Path -LiteralPath $loader) -and (Test-Path -LiteralPath (Join-Path $Game $want))) { "present ($want)" } else { "MISSING: f4se_loader.exe and $want" }) }
    'Afterglow: ' + $(if (Test-Path -LiteralPath $dll) { 'installed, SHA-256 ' + (Get-FileHash -LiteralPath $dll).Hash } else { 'not installed' })
    Get-CimInstance Win32_VideoController | ForEach-Object { "Graphics: $($_.Name), driver $($_.DriverVersion)" }
    'Windows:  ' + (Get-CimInstance Win32_OperatingSystem).Version
    if (Test-Path -LiteralPath $plugins) { 'Other F4SE plugins: ' + ((Get-ChildItem -LiteralPath $plugins -Filter *.dll | Where-Object Name -ne 'Afterglow.dll' | ForEach-Object Name) -join ', ') }
    foreach ($n in 'dxgi.dll', 'd3d11.dll', 'd3d12.dll', 'dinput8.dll', 'enbseries.ini') { if (Test-Path -LiteralPath (Join-Path $Game $n)) { "NOTE: $n is in the game folder (ENB, ReShade or another injector): expect trouble" } }
    return
}
if (GameRuns) { throw 'Fallout 4 is running. Close it first; this script does not close a game it did not start.' }

if ($Do -eq 'install') {
    if (-not (Test-Path -LiteralPath $Zip)) { throw 'Say which archive: -Zip <Afterglow.zip>' }
    $Zip = (Resolve-Path -LiteralPath $Zip).Path
    if ((Split-Path -Leaf $Zip) -match '1\.1[01]\.\d{3}' -and $Matches[0] -ne $version) { throw "That archive is for $($Matches[0]); this game is $version" }
    if (-not (Test-Path -LiteralPath $backup)) {      # once: what was there before the first install
        New-Item -ItemType Directory -Force -Path $backup | Out-Null
        if (Test-Path -LiteralPath $dll) { Copy-Item -LiteralPath $dll -Destination $backup }
        if (Test-Path -LiteralPath $own) { Copy-Item -LiteralPath $own -Destination $backup -Recurse }
    }
    $saves = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Fallout4'; $kept = Join-Path $here 'backup\My Games Fallout4'
    if ((Test-Path -LiteralPath $saves) -and -not (Test-Path -LiteralPath $kept)) { Copy-Item -LiteralPath $saves -Destination $kept -Recurse; "Saves and settings copied to $kept" }
    $tmp = Join-Path $here ('unpack-' + [Guid]::NewGuid().ToString('N')); Expand-Archive -LiteralPath $Zip -DestinationPath $tmp
    if (-not (Test-Path -LiteralPath (Join-Path $tmp 'F4SE\Plugins\Afterglow.dll'))) { Remove-Item -LiteralPath $tmp -Recurse; throw 'That archive is not Afterglow (no F4SE\Plugins\Afterglow.dll in it)' }
    if (Test-Path -LiteralPath $dll) { Remove-Item -LiteralPath $dll }; if (Test-Path -LiteralPath $own) { Remove-Item -LiteralPath $own -Recurse }   # (both are in the backup, or came from an earlier install)
    New-Item -ItemType Directory -Force -Path $plugins | Out-Null; Copy-Item -Path (Join-Path $tmp 'F4SE\Plugins\*') -Destination $plugins -Recurse
    Remove-Item -LiteralPath $tmp -Recurse; "Installed into $version. DLL SHA-256 " + (Get-FileHash -LiteralPath $dll).Hash; return
}
if ($Do -eq 'uninstall') {
    if (-not (Test-Path -LiteralPath $backup)) { throw "No backup of $version here: this script did not install Afterglow, so it does not remove it" }
    if (Test-Path -LiteralPath $dll) { Remove-Item -LiteralPath $dll }; if (Test-Path -LiteralPath $own) { Remove-Item -LiteralPath $own -Recurse }
    Get-ChildItem -LiteralPath $backup | Copy-Item -Destination $plugins -Recurse; Rename-Item -LiteralPath $backup -NewName ($version + '-restored-' + (Get-Date -Format 'yyyyMMdd-HHmmss'))
    "Afterglow taken out of $version; what was there before is back"; return
}

# run
if (-not (Test-Path -LiteralPath $loader)) { throw 'f4se_loader.exe is missing' }; if (-not (Test-Path -LiteralPath $dll)) { throw 'Afterglow is not installed: use install first' }
$place = 'player.setpos x -80352|player.setpos y 89600|player.setpos z 7784|player.setangle x {0}|player.setangle z 45'
$cell = 'SanctuaryExt'; $start = ($place -f -2) + '|wait 3'
$arm = 'tm|player.additem caba3 40|player.additem e6b2e 20|player.additem {0} 1|wait 1|player.equipitem {0}|wait 1.5|player.pa 132af|wait 3|sgtm 0.4|wait 0.3|player.pa 4a5a'
switch ($Test) {
    'quick'    { $list = 'shot noon|measure noon 10|set gamehour to 22|wait 3|shot night|measure night 10|particles' }
    'plain'    { $list = 'shot noon|measure noon 10|set gamehour to 22|wait 3|shot night|measure night 10' }
    'fresh'    { $list = 'shot noon|measure noon 10|set gamehour to 22|wait 3|shot night|measure night 10' }          # nothing chosen: what a new player gets
    'hdr'      { $list = 'shot noon|measure noon 10|set gamehour to 22|wait 3|shot night' }
    { $_ -in 'framegen', 'fgsync' } { $list = 'shot noon|measure noon 25' }
    'rain'     { # puddles fill 18 times as fast as in play; "off" is the same street without them, "dry" is five minutes of play after the rain
        $cell = 'BostonCommonExt'; $start = 'tm|wait 6|player.setangle z 90|player.setangle x 9'
        $list = 'set gamehour to 16|fw 1ca7e4|wait 3|shot rain1|wait 12|shot rain2|measure rain 8|env F4RHI_WETGROUND=0|wait 1|shot rain_off|measure rain_off 8|env F4RHI_WETGROUND=1|wait 1|fw 2b52a|wait 2|shot after|wait 18|shot dry' }
    'sky'      { $list = 'player.setangle x -20|set gamehour to 10|fw 2b52a|wait 5|shot clear|measure clear 6|env F4RHI_CLOUDS=0|wait 2|shot clear_off|measure clear_off 6|env F4RHI_CLOUDS=1|fw 1c8556|wait 5|shot overcast|player.setangle x -2|fw 1c3473|wait 5|shot foggy|fw 2b52a|set gamehour to 18.5|wait 5|shot evening|set gamehour to 23|wait 5|shot night' }
    'shadow'   { $list = 'set gamehour to 17|wait 3|player.setangle x 35|player.setangle z 45|wait 2|shot look1|player.setangle z 225|wait 2|shot look2|measure shadow 6' }
    'lake'     { $start = 'player.setpos x -70352|player.setpos y 90100|player.setpos z 7600|player.setangle x 2|player.setangle z 80|wait 5'; $list = 'shot lake|measure lake 8' }
    'loads'    { # ten loads: 0.5.0 could wait for ever on one (a player's report)
        $list = 'wait 1'; foreach ($round in 1, 2) { foreach ($c in 'BostonCommonExt', 'SanctuaryExt', 'GoodneighborExt', 'FaneuilHallExt', 'TrinityPlazaExt') { $list += "|coc $c|wait 3" } }; $list += '|measure end 3' }
    'boston'   { $cell = 'BostonCommonExt'; $start = 'wait 5'; $list = 'shot noon|measure noon 15|set gamehour to 22|wait 3|shot night|measure night 10' }
    'fire'     { # four fires on the road in front of the player, by night and by day; "off" is the game's own fire
        $list = 'tm|tcl|set gamehour to 22'
        foreach ($f in @('1da027/560/285', '1da025/560/95', '1da026/560/-95', '1da028/560/-285')) { $id, $far, $side = $f -split '/'; $d = 0.7071
            $list += '|player.setpos x {0}|player.setpos y {1}|player.setpos z 7784|wait 0.4|player.placeatme {2} 1|wait 0.2' -f [int](-80352 + $d * ([int]$far - [int]$side)), [int](89600 + $d * ([int]$far + [int]$side)), $id }
        $list += '|' + ($place -f 4) + '|wait 5'
        foreach ($h in 22, 13) { $list += "|set gamehour to $h|wait 3"; foreach ($m in 0, 1) { $list += "|opt F4RHI_FIRE=$m|opt F4RHI_FIRE_LIGHT=$m|wait 3|shot h${h}_fire$m|measure h${h}_fire$m 5" } } }
    'missile'  { $list = 'set gamehour to 22|' + ($place -f 6) + '|' + ($arm -f '3f6f8') + '|wait 0.95|shot t040|wait 0.1|shot t045|wait 0.35|shot t060|wait 2.2|shot t150|wait 3.7|shot t300|sgtm 1' }
    'nuke'     { $list = 'set gamehour to 22|' + ($place -f 1) + '|' + ($arm -f 'bd56f') + '|wait 2|shot t08|wait 0.45|shot t10|wait 0.7|shot t13|wait 1.2|shot t18|wait 2|shot t26|wait 8|shot t60|sgtm 1' }
}
$switches = [ordered]@{ F4RHI_BACKGROUND = '3'; F4RHI_ALWAYSACTIVE = '1'; F4RHI_SYNC = '0'; F4RHI_SHOTSCALE = '1'; F4RHI_CAMERASHAKE = '0'; F4RHI_DLSS = 'quality'; F4RHI_GI = 'restir'; F4RHI_FG = '0'; F4RHI_LOWLATENCY = '0' }
if ($Test -in 'framegen', 'fgsync') { $switches.F4RHI_FG = '2'; $switches.F4RHI_LOWLATENCY = 'auto' }
if ($Test -eq 'fgsync') { $switches.F4RHI_SYNC = '1' }     # vertical sync asked for, as High FPS Physics Fix does
if ($Test -eq 'fresh') { foreach ($n in 'SYNC', 'DLSS', 'GI', 'FG', 'LOWLATENCY', 'CAMERASHAKE') { $switches.Remove("F4RHI_$n") } }
if ($Test -eq 'hdr') { $switches.F4RHI_HDR = '1' }
if ($Test -eq 'rain') { $switches.F4RHI_WETGROUND = '1'; $switches.F4RHI_WETGROUND_SPEED = '18' }
if ($Test -eq 'sky') { $switches.F4RHI_CLOUDS = '1' }
if ($Test -eq 'loads' -and -not $PSBoundParameters.ContainsKey('Seconds')) { $Seconds = 600 }
if ($Test -eq 'plain') { foreach ($n in 'GI', 'SHADOWS', 'SOFTSHADOWS', 'LIGHTSHADOWS', 'GODRAYS', 'RTREFLECT_WATER', 'SMOKE', 'FIRE', 'FIRE_LIGHT', 'WETGROUND', 'CLOUDS', 'CLOUDSHADOWS', 'LAMPAIR', 'PLAYERSHADOW', 'SKIN', 'HAIR') { $switches["F4RHI_$n"] = '0' } }
foreach ($s in ($Set -split ',' | Where-Object { $_ })) { $k, $x = $s -split '=', 2; $switches[$k] = $x }
$switches.F4RHI_CONSOLE_MENU = "coc $cell"
$switches.F4RHI_CONSOLE = "tgm|tai|tcai|set timescale to 0|set gamehour to 12|fw 0002b52a|settle|$start|$list|shot zzend"
if ($version -eq '1.11.240') { $switches.SteamAppId = '377160'; $switches.SteamGameId = '377160'; if (-not (Get-Process -Name steam -ErrorAction SilentlyContinue)) { throw 'Start Steam and sign in first: this version of the game needs it' } }

$out = Join-Path $here ('results\{0}-{1}-{2}' -f $version, $Test, (Get-Date -Format 'yyyyMMdd-HHmmss')); New-Item -ItemType Directory -Force -Path $out | Out-Null
if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log }   # (the game writes it anew at every start)
$began = Get-Date; $old = @{}
foreach ($k in $switches.Keys) { $old[$k] = [Environment]::GetEnvironmentVariable($k); [Environment]::SetEnvironmentVariable($k, $switches[$k]) }
try { Start-Process -FilePath $loader -WorkingDirectory $Game } finally { foreach ($k in $old.Keys) { [Environment]::SetEnvironmentVariable($k, $old[$k]) } }
$end = 'TIME OUT'; $mine = $null; $clock = [Diagnostics.Stopwatch]::StartNew()
while ($clock.Elapsed.TotalSeconds -lt $Seconds) {
    Start-Sleep -Seconds 1
    if (-not $mine) { $mine = GameRuns | Where-Object { $_.StartTime -ge $began.AddSeconds(-1) } | Select-Object -First 1 }
    if ((Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -Pattern 'shot zzend' -Quiet)) { $end = 'finished'; break }
    if ($mine -and $mine.HasExited) { $end = 'THE GAME ENDED BY ITSELF (crash?)'; break }
    if (-not $mine -and $clock.Elapsed.TotalSeconds -gt 60) { $end = 'THE GAME DID NOT START'; break }
}
Start-Sleep -Seconds 2
if ($mine -and -not $mine.HasExited) { Stop-Process -Id $mine.Id; $null = $mine.WaitForExit(15000) }
$sum = @("$version  $Test  $end after $([int]$clock.Elapsed.TotalSeconds) s", "switches: $($Set -join ' ')")
if (Test-Path -LiteralPath $log) {
    Copy-Item -LiteralPath $log -Destination $out; $text = Get-Content -LiteralPath $log
    foreach ($p in 'plugin: ', 'compatibility: all plugins', 'adapter \(', 'raytracing tier', 'DLSS', 'upscaler: ', 'frame generation', 'low latency: ', '[Rr]eflex', 'HDR output', 'fg: ', 'whole frame', 'where the presenting thread', 'game speed fix', 'clouds: ', 'wet ground: ', 'load hold', 'options window', 'measure \w+: \d+ frames, average', 'fire: a blast', 'gpu time: our') {
        $hit = @($text | Where-Object { $_ -cmatch $p }); if ($hit.Count -eq 0) { $sum += "(no line)   $p" } else { $sum += $hit | Select-Object -Last 6 | ForEach-Object { $_.Substring(0, [Math]::Min(300, $_.Length)) } } }
    $bad = @($text | Where-Object { $_ -cmatch 'access violation|device removed|DEVICE_REMOVED|DEVICE_HUNG|left alone|does not match|0x887a' }); $sum += "suspicious lines: $($bad.Count)"; $sum += $bad | Select-Object -First 20
} else { $sum += 'No Afterglow.log: F4SE did not load the plugin. Look in Documents\My Games\Fallout4\F4SE\f4se.log' }
$shots = Join-Path $own 'f4rhi_shots'
if (Test-Path -LiteralPath $shots) {
    Add-Type -AssemblyName System.Drawing
    foreach ($b in Get-ChildItem -LiteralPath $shots -Filter *.bmp | Where-Object { $_.LastWriteTime -ge $began -and $_.Name -notlike 'zzend*' -and $_.Name -notlike 'frame_*' }) {
        $i = [Drawing.Image]::FromFile($b.FullName); try { $i.Save((Join-Path $out ($b.BaseName + '.png')), [Drawing.Imaging.ImageFormat]::Png) } finally { $i.Dispose() } } }
$f4se = Join-Path ([Environment]::GetFolderPath('MyDocuments')) 'My Games\Fallout4\F4SE\f4se.log'; if (Test-Path -LiteralPath $f4se) { Copy-Item -LiteralPath $f4se -Destination $out }
$sum | Set-Content -LiteralPath (Join-Path $out 'summary.txt') -Encoding UTF8; $sum; "Results: $out"
