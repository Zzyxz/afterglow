#!/bin/bash
# pipall.sh NAME COMMAND...: frame times before, in and after the Pip-Boy in the save Sanctuary. COMMAND: ./gt.sh | ./gt2.sh | "./cst.sh 163" | "./cst.sh 240" (FEAT= as there). The key needs F4RHI_BACKGROUND=0.
n=$1; shift
ND= POSE="wait 1" $1 $n "measure play 3|key 9|wait 2|measure pip 3|shot pip|wait 1|key 9|wait 2|measure after 2|key 9|wait 2|key 9|wait 1" "F4RHI_CONSOLE_MENU=load Sanctuary" F4RHI_BACKGROUND=0 F4RHI_HITCH=18 F4RHI_DLSS=quality F4RHI_FG=0 F4RHI_LOWLATENCY=0 "${@:2}" 2>&1 | grep -E 'EARLY|BROKEN|no log|running'
sed -n '/measure play/,$p' logs/g_$n.log | grep -E 'measure (play|pip|after): [0-9]+ frames, av|hitch: frame|pipboy scale' | sed 's/World:.*//; s/draws a frame.*//' | cut -c1-200
