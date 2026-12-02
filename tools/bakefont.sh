#!/bin/bash
# Re-bakes src/font_data.h from the shared PSPURP pixel theme fonts ($PSPURP_THEME/fonts, default ../pspurp-theme).
set -e
cd "$(dirname "$0")/.."
ROOT=$(cd "$(dirname "$0")/.." && pwd)
[ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
PSPURP_WORKSPACE=${PSPURP_WORKSPACE:-$(cd "$ROOT/.." && pwd)}
T=${PSPURP_THEME:-$PSPURP_WORKSPACE/pspurp-theme}/fonts
python3 tools/bakefont.py src/font_data.h $T/PixelOperator-Bold.ttf:16:L $T/PixelOperator.ttf:16:M $T/PixelOperator.ttf:16:S \
	$T/PixelOperator-Bold.ttf:32:T $T/PressStart2P-Regular.ttf:8:D $T/PressStart2P-Regular.ttf:16:W:ascii \
	$T/PixelOperator8.ttf:8:I
