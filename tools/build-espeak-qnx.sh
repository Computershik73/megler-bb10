#!/bin/bash
# Builds eSpeak NG (GPL-3.0, https://github.com/espeak-ng/espeak-ng, 1.52.0) for BlackBerry 10 (QNX 8, armle-v7):
# build/espeak/qnx/libespeak-ng.a and its headers, which tools/build-player-qnx.sh links into the player where it is there
# (app/bb10/speech.c: a Java app's TextToSpeech, as W10M's speaks with Windows' voices; BB10 has none an app may use).
#
#   tools/build-espeak-qnx.sh
#
# Needs build/espeak/espeak-ng-1.52.0.tar.gz (the release's source) and its data built natively: espeak-ng-data is made by
# eSpeak NG itself running on the build machine, which qcc's output cannot. So WSL builds it (./configure && make install
# into ~/espeak-bb10/inst, no async, no MBROLA, no sonic, no pcaudiolib, Klatt on), and this copies the data to
# build/espeak/espeak-ng-data, which tools/bb10-android-root.sh puts into the Android root. tools/espeak-qnx-config.h is
# that configure's config.h, endian.h and fork left out.
set -e
cd "$(dirname "$0")/.."
ROOT="${BBNDK_ROOT:-C:/Users/User/bbndk-10.3.1}"
export QNX_HOST="$ROOT/host_10_3_1_12/win32/x86"
export QNX_TARGET="$ROOT/target_10_3_1_995/qnx6"
export QNX_CONFIGURATION="$ROOT/bbndk-config"
export PATH="$QNX_HOST/usr/bin:$PATH"
QCC="$QNX_HOST/usr/bin/qcc.exe -V4.8.3,gcc_ntoarmv7le"
V=1.52.0
B=build/espeak
TAR=$B/espeak-ng-$V.tar.gz
[ -f $TAR ] || { echo "no $TAR: https://github.com/espeak-ng/espeak-ng/archive/refs/tags/$V.tar.gz" >&2; exit 1; }
SRC=$B/espeak-ng-$V
[ -d $SRC/src/libespeak-ng ] || tar -xzf $TAR -C $B

# The data, made by the native build in WSL (made first where it is not there).
if [ ! -f $B/espeak-ng-data/phondata ]; then
  MSYS_NO_PATHCONV=1 wsl -e bash -c "test -f ~/espeak-bb10/inst/share/espeak-ng-data/phondata || { mkdir -p ~/espeak-bb10 && cd ~/espeak-bb10 && rm -rf espeak-ng-$V && tar -xzf '$(wslpath -a "$TAR" 2>/dev/null || echo /mnt/c/Users/User/Documents/GitHub/megler-bb10/$TAR)' && cd espeak-ng-$V && ./autogen.sh && ./configure --prefix=\$HOME/espeak-bb10/inst --with-speechplayer=no --with-mbrola=no --with-sonic=no --with-pcaudiolib=no --with-klatt=yes --with-async=no && make -j6 && make install; } > ~/espeak-bb10/native.log 2>&1"
  rm -rf $B/espeak-ng-data
  MSYS_NO_PATHCONV=1 wsl -e bash -c "cp -r ~/espeak-bb10/inst/share/espeak-ng-data /mnt/c/Users/User/Documents/GitHub/megler-bb10/$B/"
fi
[ -f $B/espeak-ng-data/phondata ] || { echo "no espeak-ng-data: the native build in WSL failed (~/espeak-bb10/native.log)" >&2; exit 1; }

# QNX has no endian.h: little-endian ARM, what eSpeak NG asks of it.
mkdir -p $B/qnx/compat $B/qnx/obj
cat > $B/qnx/compat/endian.h <<'H'
#ifndef MEGLER_QNX_ENDIAN_H
#define MEGLER_QNX_ENDIAN_H
#include <stdint.h>
#ifndef LITTLE_ENDIAN
#define LITTLE_ENDIAN 1234
#endif
#ifndef BIG_ENDIAN
#define BIG_ENDIAN 4321
#endif
#ifndef BYTE_ORDER
#define BYTE_ORDER LITTLE_ENDIAN
#endif
#define le16toh(x) ((uint16_t)(x))
#define le32toh(x) ((uint32_t)(x))
#define le64toh(x) ((uint64_t)(x))
#define htole16(x) ((uint16_t)(x))
#define htole32(x) ((uint32_t)(x))
#define htole64(x) ((uint64_t)(x))
#define be16toh(x) __builtin_bswap16(x)
#define be32toh(x) __builtin_bswap32(x)
#define be64toh(x) __builtin_bswap64(x)
#endif
H
cp tools/espeak-qnx-config.h $B/qnx/compat/config.h
# (speech.h asks __has_include, which gcc 4.8 has not, unless this is said first: config.h comes before it.)
echo '#define MAKE_MEM_UNDEFINED(addr, len) ((void) ((void) addr, len))' >> $B/qnx/compat/config.h

CF="-Wc,-std=gnu99 -O2 -g -fwrapv -fvisibility=hidden -D_QNX_SOURCE -DHAVE_CONFIG_H -DLIBESPEAK_NG_EXPORT -DUSE_KLATT=1 -DUSE_ASYNC=0 -DUSE_MBROLA=0 -DUSE_SPEECHPLAYER=0 -DUSE_LIBSONIC=0 -DUSE_LIBPCAUDIO=0 -DPATH_ESPEAK_DATA=\"/accounts/1000/shared/misc/megler/android\" -I$B/qnx/compat -I$SRC/src/include -I$SRC/src/ucd-tools/src/include -I$SRC/src/libespeak-ng"
srcs="$SRC/src/ucd-tools/src/case.c $SRC/src/ucd-tools/src/categories.c $SRC/src/ucd-tools/src/ctype.c $SRC/src/ucd-tools/src/proplist.c $SRC/src/ucd-tools/src/scripts.c $SRC/src/ucd-tools/src/tostring.c"
for f in common compiledata compiledict dictionary encoding error espeak_api ieee80 intonation langopts mnemonics numbers readclause phoneme phonemelist setlengths soundicon spect speech ssml synthdata synthesize translate translateword tr_languages voices wavegen klatt; do
  srcs="$srcs $SRC/src/libespeak-ng/$f.c"
done
LOG=$B/qnx/build.log
: > $LOG
fails=0
for s in $srcs; do
  o=$B/qnx/obj/$(basename "${s%.c}").o
  [ -f "$o" ] && [ "$o" -nt "$s" ] && continue
  $QCC -c $CF -o "$o" "$s" 2>>$LOG || { echo "failed: $s"; fails=$((fails+1)); }
done
[ $fails = 0 ] || { tail -30 $LOG; exit 1; }
rm -f $B/qnx/libespeak-ng.a
"$QNX_HOST/usr/bin/ntoarmv7-ar.exe" rcs $B/qnx/libespeak-ng.a $B/qnx/obj/*.o
echo "built $B/qnx/libespeak-ng.a ($(du -k $B/qnx/libespeak-ng.a | cut -f1) KB), data $(du -sh $B/espeak-ng-data | cut -f1)"
