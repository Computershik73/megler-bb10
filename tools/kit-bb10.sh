#!/usr/bin/env bash
# The kit for people with a rooted BlackBerry 10 phone: the newest library of build/library-qnx, the scripts and the README of tools/kit-bb10, three of the tests' apps,
# and Google Play, as the packages of Megler for Windows 10 Mobile have it.
#
#   MEGLER_BB10_SOURCE=<where the source is> tools/kit-bb10.sh      build/kit-bb10/Megler-BB10-<version>.zip
#   MEGLER_BB10_GOOGLE=<folder>   Google's APKs for armeabi-v7a, unchanged: PrebuiltGmsCore.apk (Google Play services), Phonesky.apk (Google Play Store),
#                                 GoogleServicesFramework.apk, and MicroGGmsCore.apk (microG's Google Play services); build/google by default. Without: a kit without Google Play.
#
# Megler is GPL-3.0: whoever gets the package is to be told where its source is. Without that address the kit is a draft, and called one.
# Nobody's key is in it (AutoRoot's id_rsa4x: everybody has their own copy).
set -euo pipefail
cd "$(dirname "$0")/.."
BAR="$(ls -t build/library-qnx/Megler_*_BB10.bar 2>/dev/null | head -1)"
[ -n "$BAR" ] || { echo "no build/library-qnx/Megler_*_BB10.bar: run tools/build-library-qnx.sh" >&2; exit 1; }
V="$(basename "$BAR" | sed 's/^Megler_//; s/_BB10.bar$//')"
SOURCE="${MEGLER_BB10_SOURCE:-}"
NAME="Megler-BB10-$V"
[ -n "$SOURCE" ] || { NAME="$NAME-draft"; SOURCE="(not said yet: this is a draft, not to be given to anybody)"; }
OUT="build/kit-bb10/$NAME"
rm -rf "$OUT" "$OUT.zip"
mkdir -p "$OUT/apks"
cp "$BAR" LICENSE docs/THIRD-PARTY.md "$OUT/"
# (The licences of what the package is made with go with it.)
cp -r docs/licenses "$OUT/licenses"
# (Windows PowerShell 5.1 takes a script without the mark for the PC's own code page.)
{ printf '\xef\xbb\xbf'; sed 's/\r$//; s/$/\r/' tools/kit-bb10/megler-bb10.ps1; } > "$OUT/megler-bb10.ps1"
{ printf '\xef\xbb\xbf'; sed "s/\r\$//; s|@VERSION@|$V|g; s|@SOURCE@|$SOURCE|g; s/\$/\r/" tools/kit-bb10/README.txt; } > "$OUT/README.txt"
for f in tools/kit-bb10/*.cmd; do sed 's/\r$//; s/$/\r/' "$f" > "$OUT/$(basename "$f")"; done
for a in hello demos sound; do
  if [ -f "build/guest/java/$a.apk" ]; then cp "build/guest/java/$a.apk" "$OUT/apks/megler-test-$a.apk"
  else echo "(no build/guest/java/$a.apk: tools/build-test-app.sh makes the tests' apps)"; fi
done
GOOGLE="${MEGLER_BB10_GOOGLE:-build/google}"
if [ -d "$GOOGLE" ]; then
  mkdir -p "$OUT/google"
  for a in PrebuiltGmsCore Phonesky GoogleServicesFramework MicroGGmsCore; do cp "$GOOGLE/$a.apk" "$OUT/google/"; done
  # (Each the app its name says, and for this processor: Google Play services come in a variant for each.)
  [ -f build/local.env ] && . build/local.env
  python "${MEGLER_W10M:-../megler-w10m}/tools/bitgapps-check.py" armeabi-v7a "$OUT/google" || exit 1
else echo "(no $GOOGLE: the kit goes without Google Play)"; fi
# (Neither a key nor anybody's name slips in. Google's code and microG's have the words, which read keys.)
if grep -rlE "PRIVATE KEY" "$OUT" --exclude='*.bar' --exclude-dir=google 2>/dev/null | grep -q .; then echo "a private key is in $OUT" >&2; exit 1; fi
ls -la "$OUT" "$OUT"/apks "$OUT"/google 2>/dev/null | awk '{print $5, $9}'
( cd build/kit-bb10 && powershell.exe -NoProfile -Command "Compress-Archive -Path '$NAME' -DestinationPath '$NAME.zip' -CompressionLevel Optimal -Force" )
ls -la "$OUT.zip" | awk '{print $5, $9}'
