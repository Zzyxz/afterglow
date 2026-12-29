#!/bin/bash
# run.sh SCRIPT.py ARGS: one of this folder's scripts, isolated
cd "$(dirname "$(realpath "$0")")"; s=$1; shift; exec python3 -I -c "import sys;sys.path.insert(0,'.');sys.argv=sys.argv[1:];exec(open('$s').read())" "$s" "$@"
