# Builds and runs the offline test of the recorded walk and the frame counter (rhi\camera\path.inl; docs\port\CHANGES.md 3.15)
# into .local\path_test\ (ignored by git). No game, no graphics card (WARP), no window shown; a few seconds.
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$out = Join-Path (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $here))) '.local\path_test'; New-Item -ItemType Directory -Force $out | Out-Null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
if (-not $vs) { throw 'Visual Studio C++ tools not found' }
cmd /c ('"' + $vs + '\VC\Auxiliary\Build\vcvars64.bat" >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W3 "' + $here + '\path_test.cpp" /Fo"' + $out + '\\" /Fe"' + $out + '\path_test.exe" /link /DEBUG:NONE /DYNAMICBASE:NO /BASE:0x140000000 d3d11.lib dxgi.lib user32.lib gdi32.lib')
if ($LASTEXITCODE) { throw "build failed ($LASTEXITCODE)" }
Get-ChildItem env:F4RHI_* | Remove-Item
& (Join-Path $out 'path_test.exe'); $a = $LASTEXITCODE
& (Join-Path $out 'path_test.exe') counter; if ($a -or $LASTEXITCODE) { throw 'path_test failed' }
