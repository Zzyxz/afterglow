#!/bin/bash
# piplight.sh NAME COMMAND [ENV=...]: the save Sanctuary at night: the player's light on (first person, third person), then the Pip-Boy open -> logs/shots/NAME_{first,wall,third,pip}*.png
n=$1; c=$2; shift 2
ND= POSE="wait 1" $c $n "tgm|set gamehour to 23.5|fw 0002b52a|wait 1|hold 9 900|wait 3|shot first|player.setangle z 130|wait 2|shot wall|key 56|wait 3|shot third|key 56|wait 2|key 9|wait 3|shot pip|key 9|wait 1" "F4RHI_CONSOLE_MENU=load ${SAVE:-Sanctuary}" F4RHI_BACKGROUND=0 F4RHI_DLSS=quality F4RHI_FG=0 F4RHI_LOWLATENCY=0 F4RHI_LAMPAIR=1 "$@" 2>&1 | grep -E 'EARLY|BROKEN|=='
grep -E 'pip-boy light: [0-9]|lamps:.*pip|player.s own light' logs/g_$n.log | tail -2 | cut -c1-420
cd logs/shots; magick $(for k in first wall third pip; do ls ${n}_${k}_*.png; done) -resize 800x miff:- | magick montage - -tile 2x2 -geometry +4+4 ${n}_all.png
