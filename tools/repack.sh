#!/bin/bash
# repack.sh <src EBOOT> <title> <out EBOOT>: same DATA.PSP, neutral SFO title, no icon
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
export PSPDEV=${PSPDEV:-/usr/local/pspdev}
export PATH=$PSPDEV/bin:$PATH
T=$(mktemp -d); cd $T
unpack-pbp "$1" >/dev/null || true
[ -s DATA.PSP ]
mksfoex -d MEMSIZE=1 "$2" P.SFO   # 52 MB on PSP-2000/3000/Street; a PSP-1000 ignores it
pack-pbp "$3" P.SFO NULL NULL NULL NULL NULL DATA.PSP NULL >/dev/null
python3 "$ROOT/tools/check-imports.py" DATA.PSP psp-objdump
ls -l "$3"; rm -rf $T
