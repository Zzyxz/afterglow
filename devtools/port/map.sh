#!/bin/bash
cd "$(dirname "$(realpath "$0")")"; exec python3 -I -c "import sys;sys.path.insert(0,'.');exec(open('map.py').read())" "$@"
