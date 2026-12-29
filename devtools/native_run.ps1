# Builds f4rhi.dll, copies it to the staged game and runs the unattended game test in native mode (rhi/native).
# usage (same PowerShell, with &): & devtools\native_run.ps1 [-Seconds 20] [-LoadTimeout 100] [-Out folder] [-Env @{...}] [-NoBuild]
param([int]$Seconds = 20, [int]$LoadTimeout = 100, [string]$Out = '', [hashtable]$Env = @{}, [switch]$NoBuild, [string]$Folder = 'C:\FO4_dx12', [string[]]$Console = @(), [string]$Until = '')
$root = Split-Path -Parent (Split-Path -Parent $MyInvocation.MyCommand.Path)
if (-not $NoBuild) {
    $ErrorActionPreference = 'Continue'
    $o = try { & (Join-Path $root 'rhi\build.ps1') } catch { $_ }
    $bad = $o | Out-String -Stream | Where-Object { $_ -match 'error|build failed' }
    if ($bad) { $bad | Select-Object -First 25; return }
    Copy-Item (Join-Path $root 'rhi\out\f4rhi.dll') $Folder -Force
    # NVIDIA's DLSS-FG runtime (F4RHI_FG): NGX loads it from beside the executable; build.ps1 put it into rhi\out from the DLSS SDK
    $dlssg = Join-Path $root 'rhi\out\nvngx_dlssg.dll'; if (Test-Path $dlssg) { Copy-Item $dlssg $Folder -Force }
    # NVIDIA's DLSS Ray Reconstruction runtime (F4RHI_DLSS_RR), the same way
    $dlssd = Join-Path $root 'rhi\out\nvngx_dlssd.dll'; if (Test-Path $dlssd) { Copy-Item $dlssd $Folder -Force }
    # AMD's and Intel's upscalers (F4RHI_UPSCALER)
    foreach ($f in 'amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll', 'libxess.dll') { $p = Join-Path $root "rhi\out\$f"; if (Test-Path $p) { Copy-Item $p $Folder -Force } }
}
$e = @{ F4RHI_MODE = 'native'; F4RHI_FRAMESHOTS = '1' }; foreach ($k in $Env.Keys) { $e[$k] = $Env[$k] }
& (Join-Path $root 'devtools\run_game_test.ps1') -View 0 -Seconds $Seconds -LoadTimeout $LoadTimeout -Env $e -Out $Out -Folder $Folder -Console $Console -Until $Until
