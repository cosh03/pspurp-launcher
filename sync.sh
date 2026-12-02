#!/bin/bash
# Laptop side: rsync to the build host (BUILD_HOST in local.env), build there, fetch EBOOT back. Never build or emulate on the laptop.
set -e
ROOT=$(cd "$(dirname "$0")" && pwd)
[ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
R=$ROOT
[ -n "$BUILD_HOST" ] || { echo "sync.sh: BUILD_HOST is not set (copy local.env.example to local.env)" >&2; exit 1; }
H=$BUILD_HOST; D=${BUILD_DIR:-${REMOTE_WORKSPACE:-pspurp}/pspurp-launcher}
rsync -az --delete --exclude .git --exclude '*.o' --exclude '*.d' --exclude '*.elf' --exclude '*.PBP' --exclude .chk --exclude out "$R/" $H:$D/
ssh $H "bash -c 'cd ~/$D && ./build.sh $*'" 2>&1 | grep -v '^psp-gcc' | tail -30
rsync -az $H:$D/EBOOT.PBP $H:$D/pspurp.elf "$R/"
