#!/bin/bash
# package.sh VERSION [FSRSDK] [DLSSSDK] (LISTS=folder with GAME.bin, the shader lists of devtools/psoscan; default ../toolchain/shader-lists): rhi/out/Afterglow.dll as archives a mod manager installs (the top folder is the game's Data), one for each
# game version -> rhi/out/Afterglow vVERSION - GAME.zip. The DLL is the same in each (it finds out which game it is in); the README differs.
# FSRSDK, DLSSSDK: the folders of AMD's FSR SDK and NVIDIA's DLSS SDK (rel/*.dll, LICENSE.txt); their files are then put in with their licences.
# tools/get-gpu-files.sh stays out: Nexus Mods quarantines archives with a script that downloads files.
# NVIDIA's go only into an archive whose DLL is built with that SDK: its licence does not allow them on their own.
cd "$(dirname "$(realpath "$0")")/.." || exit 1
v=${1:?usage: package.sh VERSION [FSRSDK] [DLSSSDK]}; [ -f rhi/out/Afterglow.dll ] || { echo "build it first: devtools/linux/README.md"; exit 1; }
[ -z "$3" ] || grep -qa nvngx_dlssd rhi/out/Afterglow.dll || { echo "this Afterglow.dll is built without NVIDIA's SDK"; exit 1; }
for pair in 1.10.163/0.6.23 1.11.240/0.7.9; do game=${pair%/*} f4se=${pair#*/}
  O=rhi/out/pack; rm -rf $O; P=$O/F4SE/Plugins; mkdir -p $P/Afterglow; zip="rhi/out/Afterglow v$v - $game.zip"; rm -f "$zip"
  cp rhi/out/Afterglow.dll $P/; cp LICENSE-f4rhi.md $P/Afterglow/
  grep -qa "stand-in, not a driver" rhi/out/Afterglow.dll && { echo "this Afterglow.dll is a test build (F4NVAPI=fake)"; exit 1; }
  grep -qa "NvAPI initialised" rhi/out/Afterglow.dll && cp third_party/nvapi/License.txt $P/Afterglow/LICENSE-NVIDIA-NvAPI.txt
  { printf '# Afterglow v%s for Fallout 4 %s\n\nNeeds Fallout 4 **%s** and **F4SE %s**. Another game version has a download of its own.\n\n' "$v" "$game" "$game" "$f4se"; sed 1d plugin/README.md; } > $P/Afterglow/README.md
  L=${LISTS:-../toolchain/shader-lists}/$game.bin; [ -s "$L" ] || { echo "no shader list for $game: $L (devtools/psoscan)"; exit 1; }
  cp "$L" $P/Afterglow/shader-list.bin; cp plugin/files/banner.jpg $P/Afterglow/
  if [ -n "$2" ]; then K=$2/Kits/FidelityFX
    cp "$K"/signedbin/amd_fidelityfx_{loader,upscaler,framegeneration,denoiser}_dx12.dll $P/Afterglow/ && cp "$K/docs/license.md" $P/Afterglow/LICENSE-AMD-FidelityFX.md || { echo "not AMD's FSR SDK: $2"; exit 1; }; fi
  if [ -n "$3" ]; then cp "$3"/rel/nvngx_dlss{,d,g}.dll $P/Afterglow/ && cp "$3/LICENSE.txt" $P/Afterglow/LICENSE-NVIDIA-DLSS.txt || { echo "not NVIDIA's DLSS SDK: $3"; exit 1; }; fi
  python3 -I -c 'import shutil,sys; shutil.make_archive(sys.argv[1][:-4], "zip", "rhi/out/pack")' "$zip" && rm -rf $O && python3 -I -m zipfile -t "$zip" && ls -l "$zip"
done
