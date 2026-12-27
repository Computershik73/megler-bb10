#!/usr/bin/env bash
# Build the Megler-BB10 probe for armle-v7 (QNX 8.0 / BB10 10.3.x).
set -eu
ROOT="${BBNDK_ROOT:-C:/Users/User/bbndk-10.3.1}"
export QNX_HOST="$ROOT/host_10_3_1_12/win32/x86"
export QNX_TARGET="$ROOT/target_10_3_1_995/qnx6"
export QNX_CONFIGURATION="$ROOT/bbndk-config"
export PATH="$QNX_HOST/usr/bin:$PATH"
QCC="$QNX_HOST/usr/bin/qcc.exe"

HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="$HERE/mg_probe"

"$QCC" -Vgcc_ntoarmv7le -Wc,-std=gnu99 -D_QNX_SOURCE -O2 -Wall -o "$OUT" "$HERE/mg_probe.c" "$@"
echo "built: $OUT"
"$QNX_HOST/usr/bin/arm-unknown-nto-qnx8.0.0eabi-readelf.exe" -h "$OUT" | grep -E 'Class|Machine|Type'

if [ -f "$HERE/mg_gfx.c" ]; then
	"$QCC" -Vgcc_ntoarmv7le -Wc,-std=gnu99 -D_QNX_SOURCE -O2 -Wall -o "$HERE/mg_gfx" "$HERE/mg_gfx.c" -lscreen -lEGL -lGLESv2
	echo "built: $HERE/mg_gfx"
fi
