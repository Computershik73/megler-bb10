#!/usr/bin/env bash
# Measures the WebView on a rooted BlackBerry 10 phone with WV Bench (core/tests/app/wvbench): for each page, the time to
# the session's first frame and the page's finish, the draw functor's time (its setup, Chromium's draw and the swap or
# fence), the UI thread's frame time and the frames a second that the UI thread and the gfx render thread draw. The pages
# are served over HTTP from this machine, out of the app's assets (anim, css, canvas, scroll, static).
#
#   tools/bb10-webview-bench.sh [page ...]
#
#   MEGLER_BB10_HOST   the phone's ssh host (tools/bb10-ssh.sh; default blackberry-c1a2)
#   BB10_BENCH_WAIT    seconds each page runs (default 32)
#   BB10_BENCH_PORT    the HTTP port on this machine (default 8137)
set -u
HOST=${MEGLER_BB10_HOST:-blackberry-c1a2}
WAIT=${BB10_BENCH_WAIT:-32}
PORT=${BB10_BENCH_PORT:-8137}
HERE="$(cd "$(dirname "$0")/.." && pwd)"
WWW="$HERE/core/tests/app/wvbench/assets"
PAGES=("$@"); [ ${#PAGES[@]} -gt 0 ] || PAGES=(anim css canvas scroll static)
IP=$(ipconfig getifaddr en0 2>/dev/null || ipconfig getifaddr en1 2>/dev/null || hostname -I 2>/dev/null | awk '{print $1}')
[ -n "$IP" ] || { echo "bb10-webview-bench: no address of this machine" >&2; exit 1; }
python3 -m http.server "$PORT" --bind 0.0.0.0 --directory "$WWW" >/dev/null 2>&1 &
SERVER=$!
trap 'kill $SERVER 2>/dev/null; wait $SERVER 2>/dev/null' EXIT
sleep 1
if ! curl -fsS -o /dev/null "http://127.0.0.1:$PORT/anim.html" 2>/dev/null; then
  echo "bb10-webview-bench: port $PORT on this machine is not serving $WWW (another server there?)" >&2
  exit 1
fi
PKG=$(ssh -o ConnectTimeout=10 "$HOST" 'ls -d /apps/megler.wvbench.* 2>/dev/null | sed -n 1p | sed "s#.*/##"')
[ -n "$PKG" ] || { echo "bb10-webview-bench: WV Bench is not installed on $HOST" >&2; exit 1; }
DATA=/accounts/1000/appdata/$PKG/data/megler
LOG=/accounts/1000/shared/misc/megler/logs/wvbench.test.log
TMP=$(mktemp -d); trap 'kill $SERVER 2>/dev/null; wait $SERVER 2>/dev/null; rm -rf "$TMP"' EXIT
printf '%-8s %8s %8s %7s %7s %7s %7s %7s %6s %6s %6s %s\n' page first-fr page-fin functor setup chromium swap java-ms ui-fps gfx-fps skips notes
for p in "${PAGES[@]}"; do
  printf 'http://%s:%s/%s.html\n' "$IP" "$PORT" "$p" | ssh -o ConnectTimeout=10 "$HOST" "for d in $DATA/apps/*/data; do mkdir -p \$d/flags; cat > \$d/flags/wvbench-url; done"
  ssh -o ConnectTimeout=10 "$HOST" "for q in \$(pidin | grep 'tive/megler-player' | grep -v grep | sed 's/^ *//' | cut -d' ' -f1 | sort -u); do slay -9 \$q; done; sleep 2; : > $LOG; chmod 666 $LOG; print 'msg::requestDeviceUnlock\nid::1' > /pps/system/navigator/control; sleep 2; print 'msg::launchApp\ndat::$PKG\nid::9$RANDOM' > /pps/system/navigator/control; sleep $WAIT; cat $LOG" > "$TMP/$p.log" 2>&1
  python3 - "$p" "$TMP/$p.log" <<'PY'
import re, sys, statistics as st
page, path = sys.argv[1], sys.argv[2]
lines = open(path, errors='replace').read().splitlines()
def one(pat):
    m = [re.search(pat, l) for l in lines]
    m = [x for x in m if x]
    return m[-1] if m else None
first = one(r'cpu: startup: the first frame ([\d.]+) s after the session began')
fin = one(r'^\s*(\d+) I/WVBench: page finished')
fun = []
for l in lines:
    m = re.search(r'draw functor 1 drawn (\d+) times, (\d+) us each \(setup (\d+), Chromium (\d+)(?:: sync \d+, draw \d+, finish \d+)?, (?:swap|picture) (\d+)\)', l)
    if m and int(m.group(1)) > 60:
        fun.append(tuple(int(x) for x in m.groups()[1:]))
def med(i):
    v = [x[i] for x in fun]
    return st.median(v) / 1000.0 if v else None
java = []
for l in lines:
    m = re.search(r'java: frames [\d.]+ s: (\d+) drawn(?: of \d+ frames)?, ([\d.]+) ms of work', l)
    if m:
        java.append((int(m.group(1)), float(m.group(2))))
gfx = [int(m.group(1)) for l in lines for m in [re.search(r'render thread, 5\.\d s: (\d+) frames', l)] if m]
ui = st.median([j[0] for j in java]) / 5.0 if java else None
jm = st.median([j[1] for j in java]) if java else None
skips = [int(m.group(1)) for l in lines for m in [re.search(r"gpu: 10 s: (\d+) frames of the views' not shown", l)] if m]
faults = [l for l in lines if re.search(r'\bfault:|\bbreakpoint|ran out of memory|fence was not', l) and 'sentinel' not in l]
f3 = lambda x: '%7.2f' % x if x is not None else '      -'
print('%-8s %8s %8s %s %s %s %s %7s %6s %6s %6s %s' % (
    page,
    ('%8.2f' % float(first.group(1))) if first else '       -',
    ('%8.2f' % (int(fin.group(1)) / 1000.0)) if fin else '       -',
    f3(med(0)), f3(med(1)), f3(med(2)), f3(med(3)),
    ('%7.1f' % jm) if jm is not None else '      -',
    ('%6.1f' % ui) if ui is not None else '     -',
    ('%6.1f' % (st.median(gfx) / 5.0)) if gfx else '     -',
    ('%6s' % max(skips)) if skips else '     -',
    ('FAULTS %d' % len(faults)) if faults else 'ok'))
PY
done
