#!/usr/bin/env bash
# Android's System WebView for the Android root, from AOSP's own server, into build/webview (not part of the repository):
#
#   tools/webview-fetch.sh [abi]      (from Git Bash or WSL; needs curl, tar, sha1sum and git)
#
#   abi: armeabi-v7a (the default, as below); arm64-v8a, x86 or x86_64 for desktop Windows' packages (docs/DESKTOP.md):
#   the same Chromium release's prebuilt for that processor, from the same commit's folder of its name, into
#   build/webview/<abi>/webview.apk.
#
#   build/webview/webview.apk         AOSP's prebuilt WebView for 32-bit ARM, Chromium 136.0.7103.129: the APK Android 16
#                                     QPR1 (android16-qpr1-release) builds into its image as /system/app/webview/webview.apk.
#                                     platform/external/chromium-webview at commit 9037cdbb9b19 (android16-qpr1-release),
#                                     folder 136.0.7103.129/arm: 90,519,040 bytes, SHA-1 f1a1dcf3c9259dfaa5504db3e6131896a8f2150c
#                                     (git blob 5b91211ceb4fb87097ed6ee448a9ffe3899649e1). com.android.webview, versionCode
#                                     710312900, minSdkVersion 26, targetSdkVersion 35; lib/armeabi-v7a/libwebviewchromium.so
#                                     (77.2 MB) stored in it, its classes.dex, its resources a shared library's.
#                                     (128.0.6613.88, Android 15's, was the one before: 86,760,206 bytes, SHA-1
#                                     7698153247712ffb3fbc230db993b7dc67759428, blob 54e5b6f82a2c5677264c2d10b496fd90c2afb923; 133.0.6943.137,
#                                     Android 16's first, is the fallback: 89,518,935 bytes, SHA-1
#                                     01742984f2260b6d8b9ae347822b7ccaf2416aec, blob 484fe29b3eaabf646716fb52d586d3f481d5d506.)
#   build/webview/aosp/webkit/        frameworks/base/core/java/android/webkit at android-16.0.0_r1, the release that ships
#                                     that WebView: what core/framework-overlay/android/webkit was taken from, to compare.
#
# tools/dvm-android-root.sh puts the APK in the Android root as app/webview/webview.apk, which an app sees as
# /system/app/webview/webview.apk (docs/JAVA.md, "The WebView"). Why this WebView and not the Android 9 image's own (Chromium
# 66, built for 64-bit ARM alone, its bytecode only in the image's .vdex) is said there.
#
# What is there already is not fetched again (remove it to fetch it anew).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="$ROOT/build/webview"
BASE="https://android.googlesource.com/platform"
COMMIT=9037cdbb9b19590479b79e27c6693110381ce7ff
VERSION=136.0.7103.129
SHA1=f1a1dcf3c9259dfaa5504db3e6131896a8f2150c
TAG=android-16.0.0_r1
mkdir -p "$OUT"

fetch() { # url, file
  local try
  for try in 1 2 3 4; do
    if curl -s -S -L -f -m 1800 -o "$2" "$1"; then return 0; fi
    echo "    try $try failed, waiting" >&2
    sleep $((try * 20))
  done
  echo "cannot fetch $1" >&2
  exit 1
}

ABI="${1:-armeabi-v7a}"
if [ "$ABI" != armeabi-v7a ]; then
  # The same release built for the desktop's processors (docs/DESKTOP.md), each the one file of its folder there, into
  # build/webview/<abi>/webview.apk: checked against its git blob in that commit.
  case "$ABI" in
    arm64-v8a) FOLDER=arm64; BLOB=258dc814a9dc02ce953889440255d6787fca7b57 ;;
    x86) FOLDER=x86; BLOB=dd8fd435da6dcfd3964db8761155958a478a0de1 ;;
    x86_64) FOLDER=x86_64; BLOB=fcd919744aaba4ff5f9d30701e0f1e135cbf0ad6 ;;
    *) echo "usage: tools/webview-fetch.sh [armeabi-v7a|arm64-v8a|x86|x86_64]" >&2; exit 2 ;;
  esac
  DEST="$OUT/$ABI/webview.apk"
  mkdir -p "$OUT/$ABI"
  if [ -f "$DEST" ] && [ "$(git hash-object "$DEST")" = "$BLOB" ]; then
    echo "    have build/webview/$ABI/webview.apk (Chromium $VERSION)"
  else
    fetch "$BASE/external/chromium-webview/+archive/$COMMIT/$VERSION/$FOLDER.tar.gz" "$OUT/.fetch.tar.gz"
    rm -rf "$OUT/.unpack"
    mkdir -p "$OUT/.unpack"
    tar -xzf "$OUT/.fetch.tar.gz" -C "$OUT/.unpack"
    [ "$(git hash-object "$OUT/.unpack/webview.apk")" = "$BLOB" ] || { echo "the WebView APK fetched for $ABI is not the one expected" >&2; exit 1; }
    mv "$OUT/.unpack/webview.apk" "$DEST"
    rm -rf "$OUT/.unpack" "$OUT/.fetch.tar.gz"
    echo "    build/webview/$ABI/webview.apk: Chromium $VERSION, $(stat -c%s "$DEST") bytes"
  fi
  exit 0
fi

if [ -f "$OUT/webview.apk" ] && echo "$SHA1  $OUT/webview.apk" | sha1sum -c --quiet 2> /dev/null; then
  echo "    have build/webview/webview.apk (Chromium $VERSION)"
else
  # gitiles hands a folder over as a tar archive; the APK is the folder's one file.
  fetch "$BASE/external/chromium-webview/+archive/$COMMIT/$VERSION/arm.tar.gz" "$OUT/.fetch.tar.gz"
  rm -rf "$OUT/.unpack"
  mkdir -p "$OUT/.unpack"
  tar -xzf "$OUT/.fetch.tar.gz" -C "$OUT/.unpack"
  echo "$SHA1  $OUT/.unpack/webview.apk" | sha1sum -c --quiet || { echo "the WebView APK fetched is not the one expected" >&2; exit 1; }
  mv "$OUT/.unpack/webview.apk" "$OUT/webview.apk"
  rm -rf "$OUT/.unpack" "$OUT/.fetch.tar.gz"
  echo "    build/webview/webview.apk: Chromium $VERSION, $(stat -c%s "$OUT/webview.apk") bytes"
fi

if [ -f "$OUT/aosp/webkit/WebViewFactory.java" ]; then
  echo "    have build/webview/aosp/webkit"
else
  mkdir -p "$OUT/aosp/webkit"
  fetch "$BASE/frameworks/base/+archive/refs/tags/$TAG/core/java/android/webkit.tar.gz" "$OUT/.fetch.tar.gz"
  tar -xzf "$OUT/.fetch.tar.gz" -C "$OUT/aosp/webkit"
  rm -f "$OUT/.fetch.tar.gz"
  echo "    build/webview/aosp/webkit: android.webkit at $TAG, $(ls "$OUT/aosp/webkit" | wc -l) files"
fi
