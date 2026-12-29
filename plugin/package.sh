#!/bin/bash
# package.sh: rhi/out/Afterglow.dll as an archive a mod manager installs (its top folder is the game's Data) -> rhi/out/Afterglow.zip
# For your own machine: the DLL holds compiled game code (plugin/README.md).
cd "$(dirname "$(realpath "$0")")/.." || exit 1
[ -f rhi/out/Afterglow.dll ] || { echo "build it first: devtools/linux/README.md"; exit 1; }
rm -rf rhi/out/pack rhi/out/Afterglow.zip; P=rhi/out/pack/F4SE/Plugins; mkdir -p $P/Afterglow
cp rhi/out/Afterglow.dll $P/; cp plugin/README.md tools/get-gpu-files.sh LICENSE-f4rhi.md $P/Afterglow/
python3 -I -c 'import shutil; shutil.make_archive("rhi/out/Afterglow", "zip", "rhi/out/pack")' && rm -rf rhi/out/pack && python3 -I -m zipfile -l rhi/out/Afterglow.zip
