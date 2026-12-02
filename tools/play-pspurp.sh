#!/bin/bash
# play-pspurp.sh <outdir> "<steps>"  (build host) PPSSPP on Xvfb $DISP (:104) with the stick behind $EMU_HOME/.config/ppsspp/PSP
# (default emu-home-pspurp -> ms-pspurp). MODEL=1 = PSP-2000 (64 MB), default 0.
# steps: wait:S  key:<xdotool key>[:ms]  shot:name   keys: z=Cross x=Circle s=Triangle a=Square
#        space=Start Return=Select q=L w=R Left/Right/Up/Down
OUT=$1; STEPS=$2; mkdir -p $OUT
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
PSPURP_WORKSPACE=${PSPURP_WORKSPACE:-$(cd "$ROOT/.." && pwd)}
D=${DISP:-:104}
export HOME=${EMU_HOME:-$PSPURP_WORKSPACE/emu-home-pspurp}
MS=$HOME/.config/ppsspp/PSP
export SDL_AUDIODRIVER=${SDL_AUDIODRIVER:-dummy}
sed -i "s/^PSPModel = .*/PSPModel = ${MODEL:-0}/" $MS/SYSTEM/ppsspp.ini
Xvfb $D -screen 0 1024x768x24 >/dev/null 2>&1 & XP=$!; sleep 1
DISPLAY=$D PPSSPPSDL --windowed --log=$OUT/ppsspp.log $MS/GAME/${GAMEDIR:-PSPURP}/EBOOT.PBP >/dev/null 2>&1 & PP=$!
sleep 3; WID=$(DISPLAY=$D xdotool search --pid $PP 2>/dev/null | tail -1)
for s in $STEPS; do
  IFS=: read -r cmd a b <<<"$s"
  case $cmd in
    wait) sleep $a;;
    kd) DISPLAY=$D xdotool keydown --window $WID $a;;
    ku) DISPLAY=$D xdotool keyup --window $WID $a;;
    key) DISPLAY=$D xdotool keydown --window $WID $a; sleep $(awk "BEGIN{print ${b:-120}/1000}"); DISPLAY=$D xdotool keyup --window $WID $a; sleep 0.3;;
    shot) DISPLAY=$D import -window root -crop 1024x768+0+0 $OUT/$a.png 2>/dev/null;;
  esac
  kill -0 $PP 2>/dev/null || { echo "EMULATOR EXITED at $s"; break; }
done
kill $PP 2>/dev/null; sleep 1; kill -9 $PP 2>/dev/null; kill $XP 2>/dev/null
