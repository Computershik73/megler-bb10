#!/usr/bin/env bash
# Build Megler's mg_tests for QNX 8 / BlackBerry 10 (armle-v7) with the BB10 NDK.
set -u
ROOT="${BBNDK_ROOT:-C:/Users/User/bbndk-10.3.1}"
export QNX_HOST="$ROOT/host_10_3_1_12/win32/x86"
export QNX_TARGET="$ROOT/target_10_3_1_995/qnx6"
export QNX_CONFIGURATION="$ROOT/bbndk-config"
export PATH="$QNX_HOST/usr/bin:$PATH"
QCC="$QNX_HOST/usr/bin/qcc.exe -V4.8.3,gcc_ntoarmv7le"

HERE="$(cd "$(dirname "$0")/.." && pwd)"
cd "$HERE"
OBJ=build/tests-qnx/obj
LOG=build/tests-qnx/errors.log
mkdir -p "$OBJ"
: > "$LOG"

# No _GNU_SOURCE on QNX (it hides POSIX.1-2008 *at/feature decls); _QNX_SOURCE is
# QNX's umbrella that exposes fstatat/sigaltstack/etc.
# (NEON: every BB10 phone has it -- the stand-in blends rows with it, mg_gfx_standin.c over_row.)
CF="-Wc,-std=gnu11 -Wc,-mfpu=neon -D_QNX_SOURCE -Icore/third_party/zlib -Icore/third_party/libxaac -Icore/third_party/libvpx -Icore/include -Icore/src -O1 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-format-truncation"

if [ -f build/sqlite/sqlite3.c ] && [ -f build/sqlite/sqlite3.h ]; then
	CF="$CF -DMG_HAVE_SQLITE=1 -Ibuild/sqlite"
fi
# libwebp's decoder where its sources are (build/webp/src, tools/webp-fetch.sh), as upstream's build has it: WebP
# pictures of a Java app's resources.
if [ -f build/webp/src/dec/webp_dec.c ] && [ -f build/webp/src/webp/decode.h ]; then
	CF="$CF -DMG_HAVE_WEBP=1 -Ibuild/webp"
else
	echo "(no build/webp/src: the core is built without its WebP decoder)"
fi
srcs=$(find core/src core/tests -maxdepth 3 -name '*.c' \
	! -path 'core/tests/guest/*' \
	! -path 'core/src/host/win32/*' \
	! -name 'mg_host_win32.c')
zsrcs=$(find core/third_party/zlib -maxdepth 1 -name '*.c' ! -name 'gz*.c')

# Compiled MEGLER_JOBS at once (4 by default: the PC this is built on powers off under more), each object again only when its
# source or a header of the core or of its tests is newer.
NEW_H="$(find core/src core/include core/tests -maxdepth 4 \( -name '*.h' -o -name '*.inc' \) -printf '%T@ %p\n' | sort -rn | head -1 | cut -d' ' -f2-)"
export QCC CF OBJ LOG
compile_one() {
	s=$1; o="$OBJ/${s//[\/.]/_}.o"
	case "$s" in core/third_party/*) f="-Wc,-std=gnu11 -D_QNX_SOURCE -Icore/third_party/zlib -O1 -w" ;; *) f="$CF" ;; esac
	if $QCC $f -c "$s" -o "$o" 2>"$o.err"; then echo built; else rm -f "$o"; echo "FAIL $s"; fi
	[ -s "$o.err" ] && cat "$o.err" >> "$LOG"
	rm -f "$o.err"
}
export -f compile_one
todo=(); nok=0
for s in $srcs $zsrcs; do
	o="$OBJ/${s//[\/.]/_}.o"
	case "$s" in core/third_party/*) h=$s ;; *) h=$NEW_H ;; esac
	if [ -f "$o" ] && [ "$o" -nt "$s" ] && [ "$o" -nt "$h" ]; then nok=$((nok+1)); else todo+=("$s"); fi
done
results=""
[ ${#todo[@]} -gt 0 ] && results=$(printf '%s\n' "${todo[@]}" | xargs -P "${MEGLER_JOBS:-4}" -I{} bash -c 'compile_one {}')
nok=$((nok+$(printf '%s\n' "$results" | grep -c '^built$')))
fails=$(printf '%s\n' "$results" | grep -c '^FAIL')
printf '%s\n' "$results" | grep '^FAIL' | sed -n 1,60p
echo "compiled_ok=$nok compile_fails=$fails"
if [ "$fails" -eq 0 ]; then
	# (The objects by a linker script: since the core has libvpx their names are more than the 32,767 characters Windows takes.)
	{ echo "INPUT("; ls "$(cygpath -m "$PWD")/$OBJ"/*.o; echo ")"; } > build/tests-qnx/objects.ld
	echo "linking..."
	# (The program's own heap in the C library's place, as the player's: core/src/host/mg_heap_qnx.c.)
	if $QCC -Wl,--wrap,malloc -Wl,--wrap,calloc -Wl,--wrap,realloc -Wl,--wrap,free -Wl,--wrap,memalign -Wl,--wrap,posix_memalign -o build/tests-qnx/mg_tests build/tests-qnx/objects.ld -lm -lsocket 2>>"$LOG"; then
		echo "LINK_OK build/tests-qnx/mg_tests"
		"$QNX_HOST/usr/bin/arm-unknown-nto-qnx8.0.0eabi-readelf.exe" -h build/tests-qnx/mg_tests | grep -E 'Class|Machine|Type'
	else
		echo "LINK_FAIL (see $LOG)"
	fi
fi
