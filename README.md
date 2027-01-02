# Megler for BlackBerry 10

Android apps on BlackBerry 10 (QNX 8, ARMv7), by the core of
[Megler for Windows 10 Mobile](https://github.com/Computershik73/megler-w10m): Android 9's ART and libraries run in an ordinary
BlackBerry process, and the core stands in for the Linux kernel, bionic and the system's services. BlackBerry's own Android
runtime (4.3) is not used.

**State, 2027-01-02.** The library, now 0.1.0.97, installs APKs, each an app of its own on the home screen. What ran on a
BlackBerry Leap with 10.3.3, with the versions up to 0.1.0.50: Google Play with an account signed in, TikTok Lite at 25 to 30
frames a second, Reddit, AIDA64, Google's Calculator, Android's Settings, a WebView of Chromium's, sound behind other apps,
notifications and chats in the Hub, of closed apps too ([docs/PUSH-BB10.md](docs/PUSH-BB10.md)), BlackBerry's keyboard, its file picker and camera. On a BlackBerry Classic, by
[vietsman](https://github.com/vietsman): Open Camera, FX File Explorer, Spotify, TextNow, its keys, Back and trackpad. On a
BlackBerry Passport Google Play Store works with 0.1.0.52 ([mishoang](https://github.com/mishoang)), and Spotify starts and draws;
what kept Facebook Lite at its logo there, from its second start on, is mended since, and apps scroll by its keyboard from 0.1.0.79 on. Another Passport has
had more than fifty apps with 0.1.0.84, and what closed them there is mended since. A Z10 and a Q10 have Megler too, by what their owners wrote; nobody has written of a Z30 or a Q5. What is open is in [docs/PORT-STATUS.md](docs/PORT-STATUS.md).

## Which Android apps it runs: Android 14, API level 34

Yes, apps made for Android 14 install and run, and so do many made for newer versions, as long as they do not need more than
Android 14. On the Leap, Google Play Store runs, which takes nothing older than Android 14 (its `minSdkVersion` is 34), and so
do Telegram and Reddit, built for API level 36, and WhatsApp, built for 37.

**The number is not merely changed.** An app that is told "Android 14" calls what Android 14 has, and ends where it is not
there. So Megler has its own Android framework, written for API level 34: about 9,000 classes, by Android 14's own
interfaces. Only the runtime under it, which executes the app's code (ART), and the core Java library are Android 9's, with
newer parts added. Some of what came after Android 9 and is there as working code:

- **Permissions** by Android 14's own list and groups: notifications, photos, videos and music apart, Bluetooth, and what an
  older app is given in their place.
- **Photos and files**: `MediaStore` with Android 14's tables, and the photo picker.
- **Text**: Android 14's own `TextView`, its editor and its text layouts.
- **Notifications**: conversations, and calls by `CallStyle` with their Decline and Answer.
- **Looks**: Material You's system colours with Android 14's roles, `RenderEffect`, and `RuntimeShader`, whose AGSL programs
  are run.
- **Network**: `HttpEngine`, and the search for devices by mDNS.
- **Installing**: `PackageInstaller` sessions with Android 14's preapproval.
- **Languages and grammar**: a language for a single app, and `GrammaticalInflectionManager`.
- **Rules by the level an app is made for** (its `targetSdkVersion`), for permissions, Bluetooth and Wi-Fi among others.

**What it is not yet.** Not all of Android 14 is there. Of the framework's 81,000 methods with code, some 9,700 have the right
signature and do nothing yet; the app's log names each as it is first called, and that is how the next ones to write are
found. An app that asks for Android 15 or newer as its least version can be installed and may not run.

**The processor.** An app needs 32-bit ARM code (`armeabi-v7a`), or no native code at all: BlackBerry 10 phones cannot run an
app that comes for `arm64-v8a` alone.

## Before you install

**It needs a rooted phone**: BlackBerry's signing servers are gone, and a package without their signature is only installed with
root ([docs/ROOT-LEAP.md](docs/ROOT-LEAP.md) is how the Leap was rooted).

**Before you install**, turn on Development Mode: Settings > Security and Privacy > Development Mode. The home screen shows neither Megler nor the
apps it makes without it. The scripts for a PC ask for the phone's root key, the file `id_rsa4x`: it is AutoRoot's and lies among the downloads of
[AutoRoot's own site](https://bb10.root.sx) ([id_rsa4x](https://bb10.root.sx/downloads/id_rsa4x)), unless you gave your phone a key of your own.

**To install it**: `Megler-BB10-<version>.zip` of the [releases](https://github.com/Computershik73/megler-bb10/releases) has Megler's
package, scripts for a PC with Windows, and what to do in English and Russian; `Megler-BB10-<version>.bar` is that package by itself, which
Megler offers to install as its new version from then on (from 0.1.0.53 on it downloads only what changed of it). The package has everything it needs, Google Play Store, Google Play services,
microG and Android's Settings included.
What goes wrong belongs in the [issues](https://github.com/Computershik73/megler-bb10/issues), with the logs that `3-logs.cmd` makes.

## What is where

| | |
|---|---|
| `core/` | Megler's core, shared with the W10M repository (`core/UPSTREAM` says which state of it); the QNX host is `core/src/host/mg_host_posix.c` |
| `app/bb10/` | the player: one app's process -- window, GPU drawing, video, sound, keyboard, phone |
| `app/bb10-library/` | the library (Cascades/QML) and `megler-lib.sh`, which makes and installs each app's package |
| `app/bb10-phone/` | text messages and calls for an app that may have them |
| `app/bb10-tests/`, `core/tests/` | test apps and the core's self-test |
| `probe/` | small programs that asked the phone how it does things, and their answers ([probe/README.md](probe/README.md)) |
| `tools/` | building and running: `build-player-qnx.sh`, `build-library-qnx.sh`, `build-tests-qnx.sh`, `bb10-run.sh` |

Building wants BlackBerry's NDK 10.3.1, the Android root the W10M repository makes (`tools/bb10-android-root.sh`) and FFmpeg
(`tools/build-ffmpeg-qnx.sh`); `BBNDK_ROOT` says where the NDK is.

## Author

Megler is made by Computershik: [Telegram channel @cmplog](https://t.me/cmplog),
[profile on 4pda](https://4pda.to/forum/index.php?showuser=4458524),
[Megler for Windows 10 Mobile and desktop Windows](https://github.com/Computershik73/megler-w10m).

## Thanks

- **[vietsman](https://github.com/vietsman)** (Alex Nguyen): Megler on a BlackBerry Classic -- its trackpad, its keys and Back as they are,
  the torch, pages of a WebView on the graphics processor and in a window of their own, Alt on the phone's keys, an app's private files from a ZIP,
  a key in a WebView that ended the app
- **[mishoang](https://github.com/mishoang)**: what a BlackBerry Passport does, with films of it
- **[vycandy1995-lgtm](https://github.com/vycandy1995-lgtm)**: how videos play on a BlackBerry Passport, app by app, with the log's numbers
- the owner of another BlackBerry Passport, who sent the logs of more than fifty apps with a note on each

## Licence

GPL-3.0, as the W10M repository. What others' works its package holds, and under which licences, is in [docs/THIRD-PARTY.md](docs/THIRD-PARTY.md). It
also has Google Play Store, Google Play services and microG, as the W10M packages have: APKs of Google's and of the microG project's, unchanged, under their owners' terms.
