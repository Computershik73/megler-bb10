#!/usr/bin/env bash
# The player built, stripped and copied into every Megler app of the rooted BlackBerry, the library too: a change of the
# core or of app/bb10 tried in seconds, with no BAR made again. The apps' manifests stay as they are -- a new permission or
# invoke target needs the app made again (Update All in the library).
#
#   tools/bb10-deploy.sh
#
# The phone over USB, 169.254.0.1, unless MEGLER_BB10_HOST says otherwise.
set -euo pipefail
cd "$(dirname "$0")/.."
export MEGLER_BB10_HOST=${MEGLER_BB10_HOST:-169.254.0.1}
NDK="${BBNDK_ROOT:-C:/Users/User/bbndk-10.3.1}"
bash tools/build-player-qnx.sh | tee build/bb10-deploy.log | tail -2
grep -q LINK_OK build/bb10-deploy.log
"$NDK/host_10_3_1_12/win32/x86/usr/bin/ntoarm-strip.exe" -o build/player-qnx/megler-player.stripped build/player-qnx/megler-player
tools/bb10-ssh.sh scp build/player-qnx/megler-player.stripped /var/rootdata/mp.new
tools/bb10-ssh.sh 'slay -f megler-player >/dev/null 2>&1; sleep 1; n=0; for d in /apps/megler.*/native; do [ -f $d/megler-player ] && cp /var/rootdata/mp.new $d/megler-player && chmod 755 $d/megler-player && n=$((n+1)); done; echo deployed $n' | tail -1
