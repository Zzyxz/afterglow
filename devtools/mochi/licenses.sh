#!/bin/bash
# licenses.sh MOCHI_TREE: the notices of what is inside AfterglowMochi.dll and its shaders, for the download
cd "$1" || exit 1; f=artifacts/ref/DLSS5-Feeder
echo "AfterglowMochi.dll and the shaders beside it are made from the works below. NVIDIA's network is not part of them."
part(){ printf '\n================================================================\n%s\n================================================================\n\n' "$1"; tr -d '\r' < "$2" || exit 1; }
part "Mochi (DLSSNR-AMD, https://gitlab.com/mochizuki0323/DLSSNR-AMD) and its RDNA 3 version (https://github.com/mauri870/DLSSNR-RDNA3)" LICENSE
part "MinHook (https://github.com/TsudaKageyu/minhook)" $f/external/minhook/LICENSE.txt
part "RenoDX DLSS5 add-on (https://github.com/PEQHUB/RenoDX-DLSS5-Generic)" linux/src/core/renodx/LICENSE
part "DLSS5-Feeder (https://github.com/jlrouzies-fr/DLSS5-Feeder)" $f/LICENSE
part "AMD FidelityFX Super Resolution 1 (https://github.com/GPUOpen-Effects/FidelityFX-FSR)" linux/shaders/passes/include/fsr1/LICENSE.txt
