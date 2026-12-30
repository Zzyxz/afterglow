#!/bin/bash
# sub.sh NAME [ENV=...]: the bank by the bridge (foam lines), then the eye sinking into the lake in steps, four shots at each -> logs/shots/NAME_{bank,shore,sN}*.png. Z0: the first height of the player, STEP, N
cd "$(dirname "$(realpath "$0")")"; n=$1; shift; z=${Z0:-7300}
P(){ echo "player.setpos x $1|player.setpos y $2|player.setpos z $3|player.setangle x $4|player.setangle z $5"; }
L="fw 0002b52a|set gamehour to 10|$(P -78552 83600 8000 40 200)|wait 6|shot bank|$(P -70352 90100 7600 35 150)|wait 6|shot shore|tcl|$(P -69000 90300 $z 8 80)|wait 5"
for i in $(seq 0 $((${N:-6}-1))); do L="$L|player.setpos z $((z-i*${STEP:-20}))|wait 2|shot s$i|shot s$i|shot s$i|shot s$i"; done
V=1 LIST="$L" MAXS=${MAXS:-100} ./water2.sh "$n" F4RHI_FG=0 "$@"; grep -a 'units above the nearest' logs/g_$n.log | sed 's/.*frame; \(the eye.*nearest\).*/\1/' | uniq
