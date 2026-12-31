#!/bin/bash
# build_windows.sh MOCHI_TREE OUT (from build.sh ... windows): the companion for native Windows on RDNA 4. Not run on such a machine yet.
# Mochi's own script makes the objects. Its menu (Dear ImGui, a download more) is not wanted here: a stand-in takes its place.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); tree=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2")/windows; data=$out/dlssnr-amd; cd "$tree"; o=$tree/artifacts/afterglow-windows; mkdir -p "$o" "$out"
export NR_ARCH=x86_64 NR_INT4=0; source windows/build/arch/rdna4.sh; mkdir -p "$data/shaders/runtime" "$data/shaders/temporal"
( python3 windows/build/build_network.py "$NR_GPU_ARCH" --out "$NR_PRODUCT_SPV" > "$o/network.log" 2>&1
  cp "$NR_PRODUCT_SPV"/g_*.spv "$data/shaders/"; for f in accumulation.txt swin-bias-storage.txt coherent-act.txt shader-constants.txt; do cp "$NR_PRODUCT_SPV/$f" "$data/shaders/"; done
  cp "$NR_PRODUCT_SPV"/runtime/* "$data/shaders/runtime/"; cp "$NR_PRODUCT_SPV"/temporal/* "$data/shaders/temporal/" ) & shaders=$!
C=(-std=c++17 -O2 -DNDEBUG -Itoolchain/Vulkan-Headers/include -Iwindows/src -Iwindows/src/core -Iwindows/src/pe)
x86_64-w64-mingw32-g++ "${C[@]}" -DAG_MOCHI_WINDOWS -c "$here/bridge.cpp" -o "$o/ag_bridge.o" & a=$!
x86_64-w64-mingw32-g++ -std=c++17 -O2 -DNDEBUG -Iwindows/package/model-tools -c "$here/extract.cpp" -o "$o/ag_extract.o" & b=$!
mkdir -p "$o/noimgui"; : > "$o/noimgui/empty.cpp"; for u in imgui imgui_draw imgui_tables imgui_widgets imgui_impl_dx11 imgui_impl_dx12; do cp "$o/noimgui/empty.cpp" "$o/noimgui/$u.cpp"; done
printf '#include "nr_pe_menu.hpp"\nnamespace nr::pe::menu { void install() {} }\n' > "$o/noimgui/menu.cpp"
sed "s#windows/src/pe/nr_pe_menu.cpp#$o/noimgui/menu.cpp#" windows/build/build_optiscaler_nr.sh > windows/build/ag_objects.sh
NR_IMGUI_ROOT="$o/noimgui" bash windows/build/ag_objects.sh "$o" > "$o/build.log" 2>&1 || { tail -30 "$o/build.log"; exit 1; }
wait $a; wait $b; wait $shaders
objs=(); for n in model session bridge d3d12split config interop log crash vkdevice nr_runtime nr_native_plan nr_renodx renodx_route control menu screenshot; do objs+=("$o/$n.o"); done
x86_64-w64-mingw32-g++ -shared -o "$out/AfterglowMochi.dll" "$o/ag_bridge.o" "$o/ag_extract.o" "${objs[@]}" "$o"/mh_*.o "$o/vulkan_lazy_s.o" "$o/vulkan_lazy_c.o" -ld3d12 -ldxgi -lole32 -lversion -static -static-libgcc -static-libstdc++
x86_64-w64-mingw32-strip "$out/AfterglowMochi.dll"; cp LICENSE "$out/Mochi-LICENSE.txt"; cp THIRD_PARTY.md "$out/Mochi-THIRD_PARTY.md"
bash "$here/licenses.sh" "$tree" > "$out/../LICENSES.txt"
x86_64-w64-mingw32-objdump -p "$out/AfterglowMochi.dll" | grep -E 'AfterglowMochi|DLL Name'; ls "$data/shaders" | wc -l
