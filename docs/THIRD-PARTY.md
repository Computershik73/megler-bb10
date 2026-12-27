# What Megler for BlackBerry 10 is made with

Megler itself is under the GNU General Public License, version 3 (`LICENSE`). Its package also holds the works below, each under its
own licence; the texts are in `licenses/`. Where a licence asks for the source, the last column says where it is.

## In the player (`megler-player`)

| What | Licence | Source |
| --- | --- | --- |
| The Java framework, `core/framework` | GPL-2.0-or-later, here under GPL-3.0 | this repository; `core/framework/NOTICE` says where it comes from |
| FFmpeg 4.3.1: decoders, demuxers | LGPL-2.1-or-later (built without `--enable-gpl`) | https://ffmpeg.org/releases/ffmpeg-4.3.1.tar.xz, built by `tools/build-ffmpeg-qnx.sh` |
| eSpeak NG 1.52.0: speech, with its data | GPL-3.0-or-later; parts Apache-2.0, BSD-2, Unicode | https://github.com/espeak-ng/espeak-ng/archive/refs/tags/1.52.0.tar.gz, `tools/build-espeak-qnx.sh` |
| BearSSL 0.6: TLS | MIT | https://bearssl.org/bearssl-0.6.tar.gz, `tools/build-bearssl-qnx.sh` |
| libvpx 1.15.2: VP8, VP9 | BSD-3 | `core/third_party/libvpx` |
| libwebp | BSD-3 | https://chromium.googlesource.com/webm/libwebp |
| libxaac: AAC, xHE-AAC | Apache-2.0 | `core/third_party/libxaac` |
| stb_vorbis 1.22 | public domain or MIT | `core/third_party/stb_vorbis` |
| zlib 1.3.2 | zlib | `core/third_party/zlib` |
| SQLite 3.54.0 | public domain | https://sqlite.org |
| OpenMAX's headers | Apache-2.0 | `app/bb10/openmax` |
| Mozilla's root certificates | MPL-2.0 | `core/cacerts` |

## In the Android root (`android-root.tar`)

| What | Licence | Source |
| --- | --- | --- |
| Android 9: framework, resources, ART, native libraries, Settings | Apache-2.0 | https://android.googlesource.com, tag `android-9.0.0_r47`; ART and libcore changed by the W10M repository's `tools/android9-art.sh` |
| Android's core Java classes, of OpenJDK 8 | GPL-2.0 with the Classpath exception (below) | https://android.googlesource.com/platform/libcore |
| Android System WebView: Chromium | BSD-3 and others | https://chromium.googlesource.com/chromium/src |
| BoringSSL | OpenSSL and ISC | https://boringssl.googlesource.com/boringssl |
| ICU and its data | Unicode/ICU | https://github.com/unicode-org/icu |
| Expat; Bouncy Castle | MIT | https://libexpat.github.io; https://www.bouncycastle.org |
| Android's fonts, Noto Color Emoji | Apache-2.0; SIL OFL 1.1 | https://android.googlesource.com/platform/frameworks/base, https://github.com/googlefonts/noto-emoji |
| The time zones | public domain | https://www.iana.org/time-zones |

The Classpath exception: "As a special exception, the copyright holders of this library give you permission to link this library with
independent modules to produce an executable, regardless of the license terms of these independent modules, and to copy and distribute
the resulting executable under terms of your choice, provided that you also meet, for each linked independent module, the terms and
conditions of the license of that module."

## Of Google

No app of Google's is in the package: neither Google Play services nor Play Store. What is there (`ready/` of the Android root) is code
compiled ahead of time from Google Play services 26.41.31, as in Megler for Windows 10 Mobile. It is of use only on a phone whose owner
has installed that very version, which it saves some minutes of compiling, and does nothing without it.
