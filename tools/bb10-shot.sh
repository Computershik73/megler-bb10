#!/usr/bin/env bash
# The rooted BlackBerry's whole screen, dialogs and other apps' windows included, as a PNG half its size:
#
#   tools/bb10-shot.sh <out.png>
#
# The phone over USB, 169.254.0.1, unless MEGLER_BB10_HOST says otherwise.
set -euo pipefail
OUT="$(cygpath -m "$(realpath -m "${1:?a PNG file to write}")")"
cd "$(dirname "$0")/.."
export MEGLER_BB10_HOST=${MEGLER_BB10_HOST:-169.254.0.1}
BMP="$(cygpath -m "$PWD")/build/bb10-shot.bmp"
tools/bb10-ssh.sh 'M=/accounts/1000/shared/misc/megler; mkdir -p $M/kit; rm -f $M/kit/shot.bmp; P=$(ls -d /apps/megler.library.* | sed -n 1p)/native/megler-player; $P --tool shot $M/kit/shot.bmp display >/dev/null 2>&1; cat $M/kit/shot.bmp' > "$BMP" 2>/dev/null
python -c "
import sys
from PIL import Image
p = Image.open(sys.argv[1]); p.resize((p.width // 2, p.height // 2)).save(sys.argv[2]); print(sys.argv[2])" "$BMP" "$OUT"
