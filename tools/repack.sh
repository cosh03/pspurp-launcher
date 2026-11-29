#!/bin/bash
# repack.sh <src EBOOT> <title> <out EBOOT>: same DATA.PSP, neutral SFO title, no icon
set -e
export PATH=$HOME/psp-easyrpg/tc/pspdev/bin:$PATH
T=$(mktemp -d); cd $T
unpack-pbp "$1" >/dev/null || true
[ -s DATA.PSP ]
mksfoex -d MEMSIZE=0 "$2" P.SFO
pack-pbp "$3" P.SFO NULL NULL NULL NULL NULL DATA.PSP NULL >/dev/null
python3 $HOME/psp-easyrpg/tuprp-launcher/tools/check-imports.py DATA.PSP psp-objdump
ls -l "$3"; rm -rf $T
