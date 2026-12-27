#!/bin/bash
# Builds BearSSL 0.6 (MIT, https://bearssl.org) for BlackBerry 10 (QNX 8, armle-v7): build/bearssl/qnx/libbearssl.a, which
# tools/build-player-qnx.sh links into the player where it is there -- for the player's own HTTPS (`--tool fetch`: Megler's
# updates from GitHub). BB10's OpenSSL (1.0.1i over BlackBerry's Security Builder engine) shakes hands in TLS 1.0 alone, and
# GitHub asks for 1.2: "tlsv1 alert protocol version" (reason 1070) at every check since 0.1.0.14.
#
#   tools/build-bearssl-qnx.sh
#
# Needs build/bearssl/bearssl-0.6.tar.gz (SHA-256 6705bba1714961b41a728dfc5debbe348d2966c117649392f8c8139efc83ff14).
set -e
cd "$(dirname "$0")/.."
ROOT="${BBNDK_ROOT:-C:/Users/User/bbndk-10.3.1}"
export QNX_HOST="$ROOT/host_10_3_1_12/win32/x86"
export QNX_TARGET="$ROOT/target_10_3_1_995/qnx6"
export QNX_CONFIGURATION="$ROOT/bbndk-config"
export PATH="$QNX_HOST/usr/bin:$PATH"
QCC="$QNX_HOST/usr/bin/qcc.exe -V4.8.3,gcc_ntoarmv7le"
B=build/bearssl
TAR=$B/bearssl-0.6.tar.gz
[ -f $TAR ] || { echo "no $TAR: https://bearssl.org/bearssl-0.6.tar.gz" >&2; exit 1; }
SRC=$B/bearssl-0.6
[ -d $SRC/src ] || tar -xzf $TAR -C $B
mkdir -p $B/qnx/obj
# (The system's randomness from /dev/urandom and its time from time(): BearSSL's own configuration says so for Unix.)
CF="-Wc,-std=gnu99 -O2 -g -D_QNX_SOURCE -DBR_USE_URANDOM=1 -DBR_USE_UNIX_TIME=1 -DBR_ARMEL_CORTEXM_GCC=0 -I$SRC/inc -I$SRC/src"
LOG=$B/qnx/build.log
: > $LOG
fails=0
for s in $(find $SRC/src -name '*.c'); do
  o=$B/qnx/obj/$(echo "${s#$SRC/src/}" | tr '/' '_' | sed 's/\.c$/.o/')
  [ -f "$o" ] && [ "$o" -nt "$s" ] && continue
  $QCC -c $CF -o "$o" "$s" 2>>$LOG || { echo "failed: $s"; fails=$((fails+1)); }
done
[ $fails = 0 ] || { tail -30 $LOG; exit 1; }
rm -f $B/qnx/libbearssl.a
"$QNX_HOST/usr/bin/ntoarmv7-ar.exe" rcs $B/qnx/libbearssl.a $B/qnx/obj/*.o
echo "built $B/qnx/libbearssl.a ($(du -k $B/qnx/libbearssl.a | cut -f1) KB)"
