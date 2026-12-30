#!/bin/bash
# lampair.sh NAME [DLL]: the workshop's three street lamps lit at night in Sanctuary, "Light in the air" 1 (test copy cs163, whose DLCworkshop01.esm has the lamps on without power)
cd "$(dirname "$(realpath "$0")")"; n=$1; [ -n "$2" ] && export F4DLL=$2
NOCS=1 HOUR=23 ./cst.sh 163 $n "player.placeatme 02000cc9 1|go -260 170 0|wait 0.5|player.placeatme 02000ccb 1|go 520 -340 0|wait 0.5|player.placeatme 02000cca 1|go -900 -500 0|wait 1|player.setangle z 45|player.setangle x -8|wait 6|lightcensus L|shot a|wait 1" F4RHI_DLSS=quality F4RHI_LAMPAIR=1 2>&1 | grep -E 'EARLY|BROKEN|=='
grep 'lamps in the air: [0-9]' logs/g_$n.log | tail -1 | cut -c1-200; grep 'lightcensus L: #' logs/g_$n.log | grep -oE 'ref ff.*' | sed -E 's/\| signs.*BSLight/|/' | grep -oE 'base [0-9a-f]+|[0-9]+ drawn shapes under it \(glowing [0-9]+\)|radius [0-9]+| at [-0-9 ]+|nearest glowing shape [0-9]+' | paste -sd' ' | sed 's/base/\nbase/g'
