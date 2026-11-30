#!/bin/bash
# repack.sh <src EBOOT> <title> <out EBOOT>: same DATA.PSP, neutral SFO title, no icon
set -e
export PATH=$HOME/psp-easyrpg/tc/pspdev/bin:$PATH
T=$(mktemp -d); cd $T
unpack-pbp "$1" >/dev/null || true
[ -s DATA.PSP ]
mksfoex -d MEMSIZE=1 "$2" P.SFO   # 52 MB on PSP-2000/3000/Street; a PSP-1000 ignores it
pack-pbp "$3" P.SFO NULL NULL NULL NULL NULL DATA.PSP NULL >/dev/null
python3 $HOME/psp-easyrpg/pspurp-launcher/tools/check-imports.py DATA.PSP psp-objdump
ls -l "$3"; rm -rf $T
