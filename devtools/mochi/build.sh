#!/bin/bash
# build.sh MOCHI_TREE OUT [rdna3|rdna4|windows]: the Mochi companion for Proton on RDNA 3 (default) or RDNA 4, or for Windows on RDNA 4 (see README.md). Run where MinGW (x86_64), python3 and git are.
# MOCHI_TREE: the RDNA3 fork at a2b4ede, with toolchain/Vulkan-Headers, toolchain/glslang and artifacts/ref/DLSS5-Feeder as its fetch_deps.sh puts them.
# OUT/proton-<gpu> holds no part of NVIDIA's model: the companion makes it in the player's folder (extract.cpp).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); tree=$(realpath "$1"); gpu=${3:-rdna3}; mkdir -p "$2"; out=$(realpath "$2")/proton-$gpu; data=$out/dlssnr-amd
[ "$gpu" != windows ] || exec bash "$here/build_windows.sh" "$tree" "$2"
case $gpu in rdna3) route=AG_MOCHI_PROTON3;; rdna4) route=AG_MOCHI_PROTON4;; *) echo "rdna3 or rdna4"; exit 2;; esac
rm -f "$data"/*.bin   # made here by earlier versions of this script
export NR_GPU=$gpu NR_ARCH=x86_64 NR_INT4=0; cd "$tree"; o=$tree/artifacts/afterglow-$gpu; mkdir -p "$o" "$data/shaders/runtime" "$data/shaders/temporal"
source linux/build/arch/$gpu.sh
python3 -I "$here/whole_networks.py" linux/src/pe/nr_pe_session.cpp
( python3 linux/build/build_network.py "$NR_GPU_ARCH" --out "$NR_PRODUCT_SPV" > "$o/network.log" 2>&1
  cp "$NR_PRODUCT_SPV"/g_*.spv "$data/shaders/"; for f in accumulation.txt swin-bias-storage.txt coherent-act.txt shader-constants.txt; do cp "$NR_PRODUCT_SPV/$f" "$data/shaders/"; done
  cp "$NR_PRODUCT_SPV"/runtime/* "$data/shaders/runtime/"; cp "$NR_PRODUCT_SPV"/temporal/* "$data/shaders/temporal/"
  bash linux/build/build_wilsjo2.sh "$data/shaders/wilsjo2"; cp linux/shaders/passes/include/fsr1/LICENSE.txt "$data/shaders/wilsjo2/FidelityFX-FSR1-LICENSE.txt" ) & shaders=$!
x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNDEBUG -D$route -Itoolchain/Vulkan-Headers/include -Ilinux/src -Ilinux/src/core -Ilinux/src/layer -Ilinux/src/pe -c "$here/bridge.cpp" -o "$o/bridge.o" & bridge=$!
x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNDEBUG -Iwindows/package/model-tools -c "$here/extract.cpp" -o "$o/extract.o" & extract=$!
bash linux/build/build_optiscaler_nr.sh "$o" > "$o/build.log" 2>&1 || { tail -30 "$o/build.log"; exit 1; }
wait $bridge; wait $extract; wait $shaders
objs=(); for n in model session config interop vram_ledger log vkdevice nr_runtime nr_native_plan nr_renodx nr_wilsjo2 renodx_route control screenshot; do objs+=("$o/$n.o"); done
x86_64-w64-mingw32-g++ -shared -o "$out/AfterglowMochi.dll" "$o/bridge.o" "$o/extract.o" "${objs[@]}" "$o"/mh_*.o "$o/vulkan_lazy_s.o" "$o/vulkan_lazy_c.o" -ld3d12 -ldxgi -lole32 -lversion -static -static-libgcc -static-libstdc++
x86_64-w64-mingw32-strip "$out/AfterglowMochi.dll"
cp LICENSE "$out/Mochi-LICENSE.txt"; cp THIRD_PARTY.md "$out/Mochi-THIRD_PARTY.md"
bash "$here/licenses.sh" "$tree" > "$out/../LICENSES.txt"
x86_64-w64-mingw32-objdump -p "$out/AfterglowMochi.dll" | grep -E 'AfterglowMochi|DLL Name'; ls -la "$out" "$data"; ls "$data/shaders" | wc -l
