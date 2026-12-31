#!/bin/bash
# build.sh MOCHI_TREE MODEL.bin OUT [rdna3]: the optional Mochi companion for Proton on RDNA 3 (see README.md). Run where MinGW (x86_64), python3 and git are.
# MOCHI_TREE: the RDNA3 fork at a2b4ede, with toolchain/Vulkan-Headers, toolchain/glslang and artifacts/ref/DLSS5-Feeder as its fetch_deps.sh puts them.
# MODEL.bin: dlssnr-small.bin, made from your own nvngx_dlssnr.dll by linux/package/model-tools/extract_model.sh. Never share a folder that holds it.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); tree=$(realpath "$1"); model=$(realpath "$2"); mkdir -p "$3"; out=$(realpath "$3")/proton-rdna3; data=$out/dlssnr-amd
export NR_GPU=rdna3 NR_ARCH=x86_64 NR_INT4=0; cd "$tree"; o=$tree/artifacts/afterglow; mkdir -p "$o" "$data/shaders/runtime" "$data/shaders/temporal"
source linux/build/arch/rdna3.sh
python3 -I "$here/whole_networks.py" linux/src/pe/nr_pe_session.cpp
( python3 linux/build/build_network.py "$NR_GPU_ARCH" --out "$NR_PRODUCT_SPV" > "$o/network.log" 2>&1
  cp "$NR_PRODUCT_SPV"/g_*.spv "$data/shaders/"; for f in accumulation.txt swin-bias-storage.txt coherent-act.txt shader-constants.txt; do cp "$NR_PRODUCT_SPV/$f" "$data/shaders/"; done
  cp "$NR_PRODUCT_SPV"/runtime/* "$data/shaders/runtime/"; cp "$NR_PRODUCT_SPV"/temporal/* "$data/shaders/temporal/"
  bash linux/build/build_wilsjo2.sh "$data/shaders/wilsjo2"; cp linux/shaders/passes/include/fsr1/LICENSE.txt "$data/shaders/wilsjo2/FidelityFX-FSR1-LICENSE.txt" ) & shaders=$!
x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNDEBUG -DAG_MOCHI_PROTON3 -Itoolchain/Vulkan-Headers/include -Ilinux/src -Ilinux/src/core -Ilinux/src/layer -Ilinux/src/pe -c "$here/bridge.cpp" -o "$o/bridge.o" & bridge=$!
bash linux/build/build_optiscaler_nr.sh "$o" > "$o/build.log" 2>&1 || { tail -30 "$o/build.log"; exit 1; }
wait $bridge; wait $shaders
objs=(); for n in model session config interop vram_ledger log vkdevice nr_runtime nr_native_plan nr_renodx nr_wilsjo2 renodx_route control screenshot; do objs+=("$o/$n.o"); done
x86_64-w64-mingw32-g++ -shared -o "$out/AfterglowMochi.dll" "$o/bridge.o" "${objs[@]}" "$o"/mh_*.o "$o/vulkan_lazy_s.o" "$o/vulkan_lazy_c.o" -ld3d12 -ldxgi -lole32 -lversion -static -static-libgcc -static-libstdc++
cp LICENSE "$out/Mochi-LICENSE.txt"; cp THIRD_PARTY.md "$out/Mochi-THIRD_PARTY.md"; cp "$model" "$data/dlssnr-small.bin"; big=$(dirname "$model")/dlssnr.bin; [ ! -f "$big" ] || cp "$big" "$data/"
x86_64-w64-mingw32-objdump -p "$out/AfterglowMochi.dll" | grep -E 'AfterglowMochiRecord|DLL Name'; ls -la "$out" "$data"; ls "$data/shaders" | wc -l
