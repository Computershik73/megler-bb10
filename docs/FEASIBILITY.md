# Megler on BlackBerry 10: what the port needs and what BB10 gives

Written 2026-12-14, before any code and before anything has run on a BlackBerry. Every
statement below is marked:

- **known**: documented by QNX/BlackBerry, or shown by shipped code;
- **expected**: follows from what is known, not yet tried;
- **open**: has to be measured on a device.

The first piece of code of this port is the device probe (end of this file): it turns
every "expected" and "open" here into a measured answer, as Megler's probe did on W10M.

## Megler in one paragraph (what a host must give it)

Megler runs `armeabi-v7a` code directly on the phone's processor, inside its own
process: its loader maps an app's `.so` files, rewrites a few instruction kinds
(`mrc` of the thread pointer, PLT entries, `svc 0` into `udf` traps), and is the
bionic libc, the NDK, a Dalvik runtime with a Thumb-2 JIT and the Android 9 framework
around them. Nothing is emulated. So from the OS it needs:

| # | Mechanism | Used for | Where in the core |
|---|-----------|----------|-------------------|
| 1 | 32-bit ARMv7 user mode, AAPCS, little-endian | the app's code runs as it is | everything |
| 2 | Executable memory made at run time (RX after RW, or RWX) | loading libraries, islands, PLT rewrite, the JIT | `mg_mem_protect`, `mg_mem_rwx`, `ld/`, `arm/`, `dvm/` JIT |
| 3 | Faults delivered to the process with a resumable register context (SIGILL, SIGSEGV, SIGBUS, SIGTRAP) | `svc 0` traps, guard pages, PLT entries met in Thumb state, guest signals | `mg_host_posix.c` fault handler |
| 4 | Stopping another thread and reading its registers | the garbage collector, guest `tgkill` | `mg_thread_suspend`, `mg_thread_interrupt` |
| 5 | Somewhere to keep the guest thread pointer per host thread | bionic TLS after the `mrc` rewrite | `ld/mg_tls.c` |
| 6 | A large 32-bit address space (1.5-2 GB usable, big reservations) | GC heap, libraries, JIT cache | `mg_mem_reserve` |
| 7 | Futex-like wait/wake on an address | guest futexes, pthreads, the core's locks | `SYS_futex` in `mg_host_posix.c` |
| 8 | EGL + OpenGL ES 2/3 and a window | NativeActivity games and Java views | `ndk/mg_egl.c`, `gfx` host |
| 9 | Touch, keys, IME | input queue, `MotionEvent`, `KeyEvent` | shell |
| 10 | PCM output | OpenSL ES, AAudio, `AudioTrack` | `ndk/mg_audio.c` + host output |
| 11 | Files, sockets, `poll`, DNS | everything an app does | bionic layer |
| 12 | Optional: video decode, camera, sensors, location, battery | MediaCodec, Camera, SensorManager... | media/camera/sensor hosts |
| 13 | A way to put each Android app on the home screen as its own app | per-app packages (W10M: one appx per APK) | shell + installer |

The POSIX host (`mg_host_posix.c`, Linux/glibc, used under qemu-arm for the tests) and
the iOS port (`../megler-ios`, a non-Linux POSIX with ABI differences) are the two
closest starting points.

## BlackBerry 10 as a host

### The system (known)

- QNX Neutrino microkernel, BlackBerry 10 OS 10.0-10.3.3; NDK target triple
  `arm-unknown-nto-qnx8.0.0eabi`, ELF, ARMv7-A, little-endian ILP32, EABI.
  The last public build is 10.3.3 (10.3.3.3216 on most devices).
- Devices: Z10 (Snapdragon S4 Plus MSM8960 / OMAP 4470), Q10, Q5, Z3, Leap,
  Classic (MSM8960, Adreno 225), Z30 (MSM8960T Pro, Adreno 320), Passport
  (Snapdragon 801 MSM8974, Adreno 330, 3 GB). All 32-bit ARMv7 (Krait or Cortex-A9),
  NEON, VFPv3/v4; Krait has hardware integer division. 2-3 GB RAM.
- POSIX: pthreads, signals with `SA_SIGINFO` and `ucontext_t`, `mmap`/`mprotect`,
  shared memory (`shm_open`, `SHM_ANON`), BSD sockets (io-pkt), `poll`/`select`.
- BlackBerry's infrastructure (App World, BlackBerry ID, signing) was switched off in
  January 2022.

### 1. CPU and ABI: expected to be the easiest of all Megler hosts

- Same instruction set and state model as Android: ARM and Thumb code both run, a
  thread keeps its state (QNX is a normal ARM kernel), so ARM-mode libraries need
  none of W10M's tricks. *Expected* (probe item `arm-state`).
- AAPCS on both sides. iOS needed `-mabi=aapcs`, 8192 r9 entry stubs and stack
  realignment; QNX uses plain EABI, so none of that. *Expected* (verify that QNX's
  libc does not reserve r9: probe item `r9`).
- Floating point: **CONFIRMED softfp** (2026-12-14, NDK 10.3.1). `readelf -A` on a
  qcc-built `ntoarmv7le` binary and on the NDK's `libscreen.so` shows **no
  `Tag_ABI_VFP_args`** tag, i.e. the base PCS passes FP args in core registers —
  Android's `armeabi-v7a` convention. (`Tag_ABI_HardFP_use: SP and DP` only names the
  FP precisions used, not the arg convention; `Tag_ABI_align_needed: 8-byte` matches
  AAPCS/Android.) So guest↔host calls with floats match directly and need **no**
  conversion; the W10M integer-typed wrappers are pass-through here and still work
  unchanged. This is strictly easier than Windows on ARM (hard-float). Also
  `Tag_DIV_use: Not allowed` by default (the JIT must not assume hardware `sdiv`,
  though Krait/8960 has it).
- Thread pointer: QNX keeps its own thread data and reaches it through the CPU's
  thread registers. Whoever owns `TPIDRURO`, Megler's loader already rewrites every
  guest `mrc p15,0,rX,c13,c0,3` into a branch to its island (as on Linux and iOS),
  so the guest never depends on it. The guest thread pointer can live in a
  `pthread_key` or `__thread` slot of the host. *Expected*; the probe prints both
  `TPIDRURO` and `TPIDRURW` and what QNX keeps there.

### 2. Executable memory: expected to be allowed without root

- QNX gates it with process-manager abilities: from QNX 6.6 on, `mprotect`/`mmap`
  with `PROT_EXEC` needs `PROCMGR_AID_PROT_EXEC`, and newer QNX releases split out
  `PROCMGR_AID_PROT_WRITE_AND_EXEC` for writable+executable pages. *Known* (QNX
  documentation, see sources).
- BB10 launches third-party apps with a reduced set of abilities. Whether that set
  includes `PROT_EXEC` is not documented anywhere public, but shipped apps show it:
  PCSX-ReARMed for PlayBook (and its BB10 build, PCSX-ReARMed-BB, distributed through
  App World) makes its MIPS-to-ARM translation cache, a static array in the binary,
  executable with a plain `mprotect(PROT_READ|PROT_WRITE|PROT_EXEC)`; its
  `bar-descriptor.xml` asks for no special permission (only `play_audio`,
  `access_shared`, `set_audio_volume`), and it flushes code with QNX's
  `msync(MS_INVALIDATE_ICACHE)`. Dalvik's JIT in BB10's Android runtime and the
  browser's JIT show that the system itself relies on it too. So: **ordinary apps get
  RWX pages**. *Expected* (probe items `rwx`, `rw-then-rx`, `exec-after-flush`).
- Instruction cache: QNX has no `__clear_cache` in its libc headers of that era;
  `msync(addr, len, MS_SYNC | MS_CACHE_ONLY | MS_INVALIDATE_ICACHE)` is the QNX way.
  Megler's `mg_flush_icache` gets a QNX branch.
- **Confirmed an ability, grantable under root.** The AutoRoot `asroot`/`__root`
  helper (`asroot.zip`, `src/main.c`) grants its pid `PROCMGR_AID_PROT_EXEC` and
  `PROCMGR_AID_MAP_FIXED` (plus `MEM_*`) via `procmgr_ability()` before `setuid(0)`.
  So executable memory and fixed-address `mmap` are procmgr abilities; if Megler's
  default app sandbox turns out to lack either (the probe measures this), the rooted
  device can grant them to the Megler app. The PCSX dynarec evidence still says plain
  apps already have `PROT_EXEC`.
- Pathtrust: QNX can refuse executable mappings of files from untrusted file
  systems for privileged processes. Megler reads libraries into anonymous memory, not
  file mappings, so this does not apply. *Expected*.
- Dual mappings for the JIT (`memfd` mapped twice): QNX's `shm_open(SHM_ANON)` mapped
  twice is the equivalent. Optional: the JIT works with RWX or with W/X flips.

### 3. Faults, signals, thread suspension

- POSIX signals with `siginfo_t` and a `ucontext_t` whose ARM registers are in
  `uc_mcontext.cpu.gpr[ARM_REG_R0 .. ARM_REG_PC]` and `ARM_REG_SPSR`. The fault
  handler's register access is a dozen lines in `mg_host_posix.c` under
  `__QNX__`. *Known* (QNX headers `<arm/context.h>`).
- Resuming at an odd address (Thumb) by setting the PC and the T bit in SPSR, as on
  Linux. *Expected* (probe item `udf-resume`, the same 200 traps as W10M's probe).
- `sigaltstack`: the POSIX host uses it; W10M has none and Megler copes (the handler
  runs on the faulting stack, Go's stacks are led out). If QNX lacks it, the W10M
  path is the fallback. *Open*.
- Stopping a thread for the GC: `pthread_kill` with a signal whose handler saves the
  context and waits, as on Linux. QNX also offers `ThreadCtl`/`/proc/self/as`
  `devctl` holds, which a sandboxed app may not be allowed (a root researcher reports
  `/proc/<pid>/as` as a trust boundary). *Expected* with signals.
- Hardware breakpoints (`mg_breakpoint_add`, used for TikTok-like diagnostics):
  through QNX's debug `devctl`s on `/proc`; may be refused to a sandboxed app.
  Optional.

### 4. Memory

- Each QNX process on ARMv7 has its own address space; the user part is large
  enough for Megler's reservations. *Expected*.
- Per-app memory limits of BB10's launcher are not documented. *Open* (probe:
  reserve and commit in steps until refused, report `mg_host_address_space`).
- `MAP_NORESERVE` does not exist on QNX; `MAP_LAZY` is its analogue (pages committed
  on first touch). `madvise(MADV_DONTNEED)` exists as `posix_madvise`; otherwise
  `mmap(MAP_FIXED|MAP_ANON)` over the range gives pages back.

### 5. Futexes and waits

- QNX has no futex system call. Its own primitive is `SyncCondvarWait`/`SyncMutex*`
  (what pthreads are built on). The host's `mg_wait_on_address`/`mg_wake` become a
  hashed table of `pthread_cond_t` keyed by address, exactly what the Win32 host does
  where `WaitOnAddress` is missing. *Known* work, no risk.
- `eventfd`, `epoll`, `timerfd`, `signalfd`: QNX has none. Megler already implements
  the guest's versions over its own wait machinery (`ARCHITECTURE.md`, "Waiting on
  sockets with everything else"), because W10M has none either. *Expected*.

### 6. Graphics: the simplest path Megler has had

- BB10 has native EGL 1.4 over its Screen windowing (`libscreen`), and OpenGL ES 2.0
  on every device; OpenGL ES 3.0 on the Adreno 320/330 ones (Z30, Passport) from
  10.2 on. *Known* (NDK headers and docs); exact versions per device *open*.
- So `ndk/mg_egl.c` passes through to the real EGL as on desktop Mesa: no ANGLE, no
  Direct3D, no EAGL bridge. ETC1 (and Adreno's ATC) are native, unlike under ANGLE.
- Java apps' views: Megler's `gfx` host draws with the GPU through GLES on Mesa and
  with Direct2D on W10M; on BB10 the GLES drawing path is the one to use.
- A window is a Screen window created by the shell; the EGL surface is made on it.

### 7. Input

- Touch: Screen events (`SCREEN_EVENT_MTOUCH_TOUCH/MOVE/RELEASE`), multitouch with
  ids. Physical keyboards (Q10, Q5, Classic, Passport) give
  Screen keyboard events with symbols and scan codes: these become Android
  `KeyEvent`s, which Android apps already understand (and the Passport's touch-
  sensitive keyboard gives scroll gestures).
- Gestures of the system (swipe up from the bezel = minimise, the "peek"): BPS
  navigator events, mapped to Home and Back like W10M's hardware keys.
- Virtual keyboard: BPS `virtualkeyboard_show/hide`, its height for `adjustResize`.

### 8. Sound, video, camera, sensors

- PCM out: QNX Sound Architecture (`libasound`, `snd_pcm_*`); OpenAL is in the NDK
  too. Megler's OpenSL ES and AAudio are its own and need only a PCM output: one host
  file. Background playback needs the `run_when_backgrounded` permission.
- Video decoding: the public multimedia API is `mm-renderer`, which plays a URL into
  a Screen window and does not hand back decoded frames. MediaCodec over it would be
  playback-only and awkward. Options: software decoding (libavcodec, NEON) for
  MediaCodec first, `mm-renderer` into a child window for plain `VideoView`/
  `MediaPlayer` later. *Open*, the hardest part of the port, and not needed for games
  or most apps at first.
- Camera: `libcamapi` gives viewfinder buffers by callback: a Camera1/Camera2 host is
  feasible.
- Sensors, location, battery, notifications, vibration: BPS `sensor_*`,
  `geolocation_*`, `battery_*`, `notification_*`, `vibration_*`.

### 9. Files and storage

- App sandbox: `app/native` (read-only, the package), `data/` (private, writable),
  `tmp/`, `logs/`, and `shared/` (documents, downloads, music, photos, videos, books,
  misc, with the `access_shared` permission). Megler's shared `/sdcard` with its
  `Music/Pictures/Movies/DCIM/Download` links maps onto `shared/` directly, without
  the W10M broker handles.
- Per-app data of Megler (one data folder per Android package) lives under Megler's
  own `data/`; with per-app packages, see 11.

### 10. Toolchain

- BB10 NDK 10.3.1: `qcc` with GCC 4.8.3 and the target's headers and libraries
  (`target_10_3_1_995/qnx6`). The core is C11; GCC 4.8 lacks `<stdatomic.h>`
  (`mg_host_posix.c` uses atomics; `mg_base.h` uses `__thread`).
- **Source of the NDK** (BlackBerry's servers are dead): archive.org item
  `bbdevtools` ("BlackBerry 10 IDE & SDK", RIM), the **10.3.1.995** SDK as raw zips.
  We use the command-line pieces, not the Momentics (Eclipse) IDE .exe:
  `bbndk.win32.tools.10.3.1.12.zip` (host `qcc`/`ntoarmv7` toolchain, and the
  `blackberry-nativepackager`/`-deploy`/`-signer`/`-connect` tools),
  `bbndk.win32.libraries.10.3.1.995.zip` (target `qnx6` headers + libs: `bps`,
  `screen`, `asound`, EGL/GLES, libc), `qconfigmk` and `cshost` (the `bbndk-env`
  setup and qconfig). Verified by md5 from the item metadata. Fetched to
  `C:\Users\User\bbndk-10.3.1`. 10.3.1 target apps run on the Leap's 10.3.1/10.3.3.
- **Toolchain works (smoke test, 2026-12-14).** Extracted to `C:\Users\User\bbndk-10.3.1`
  (`host_10_3_1_12/win32/x86` host tools, `target_10_3_1_995/qnx6` target). `qcc`
  offers `4.8.3,gcc_ntoarmv7le`; triple `arm-unknown-nto-qnx8.0.0eabi`.
  `qcc -Vgcc_ntoarmv7le hello.c` compiles+links to an ELF 32-bit LSB ARM EABI5 binary,
  interpreter `/usr/lib/ldqnx.so.2`. Headers `screen/screen.h`, `bps/bps.h`,
  `EGL/egl.h`, `GLES2/gl2.h` and libs `libscreen.so`, `libbps.so`, `libEGL.so` present.
  Build env: set `QNX_HOST`/`QNX_TARGET`, put `$QNX_HOST/usr/bin` on PATH.
- Two ways out, as for iOS: build the core with a modern clang for
  `armv7-none-eabi -mfloat-abi=softfp` against the NDK's headers and link with the
  NDK's `ntoarmv7-ld`; or use the community GCC 9 for QNX/nto (BerryFarm, used by
  BerryCore). The shell can stay in C with Screen + BPS (no Cascades needed for the
  player; Cascades/QML only if the library UI wants native BB10 look).
- Tests: the shared core keeps running under qemu-arm on Linux; a QNX build of
  `mg_tests` runs on the device over SSH (dev mode) like `ios-run-tests.sh`.

### 11. Packaging, signing and per-app icons: the real obstacle

- BB10 installs BAR packages (zip + `MANIFEST.MF`) and checks their signatures:
  release signing needs BlackBerry's signing authority, development installs need dev
  mode and a debug token (valid 30 days, also issued through BlackBerry's servers).
  With BlackBerry's servers gone since 2022, making new signed BARs is the problem,
  not running code. *Open*: whether any token or key route still works.
- Ways in, as of 2026-12:
  1. **Root** (below): "Unsigned BAR applications can now be installed immediately
     upon receiving the root confirmation notification" (AutoRoot v4).
  2. **Gaps in the installer without root**, published by the same researcher:
     the `install_apk` path does not call `checksigs()`; BARs whose `Package-Id`
     starts with `andrB` skip `bar.verify()`; files in `app/native/lib` not listed
     in `MANIFEST.MF` are not checked ("Dynamic Library Hijacking").
     - **But `andrB` is the Android-runtime path, not a native one.** `andrB...` is
       the `Package-Id` the APK-to-BAR converters assign, and such a BAR keeps the
       APK inside and "BlackBerry 10 OS installs it into the Android runtime along
       with its DEX files" (BlackBerry devblog). Its entry point is the Android
       runtime, not a QNX ELF. The signature check is skipped precisely because these
       are sideloaded Android apps. So this gap installs an **unsigned APK into
       BB10's Android 4.3 runtime** — it does not get a native QNX binary to run
       natively. Whether a hand-built BAR with an `andrB` id but a native
       `Entry-Point-Type` would both install *and* launch natively is unproven and
       unlikely (the `andrB` marker routes launch to the runtime); the researcher
       claimed only the install bypass, not native execution. *Open*, low hope.
     - The `install_apk` and `app/native/lib` gaps are separate and untested by us.
     - **Sachesi** (and Sideload.it) install BARs over the device's backup/restore
       protocol "without developer mode"; reported to work for Android/unsigned BARs.
       Whether it installs a *native release* BAR unsigned is the one no-root native
       route actually worth trying first. *Open*.
  3. **Megler as a BB10 Android APK**, run inside BB10's own Android 4.3 runtime
     (nested): installs via the `andrB`/Sachesi path with no token, but every fault,
     signal context, RWX `mprotect` and futex then goes through BlackBerry's
     bionic-over-QNX runtime, with Megler's Android 9 world nested inside a 4.3 one.
     Low-fidelity fallback, not the native port. See "Why not BB10's own Android
     runtime" below.
  4. **An already working dev-mode + debug token setup** on the user's device, if
     one exists (tokens were valid 30 days and are device-bound, so almost certainly
     expired now).
- Per-app icons (W10M's one appx per APK): one generated BAR per Android app, each
  with its icon and `Package-Id`, its entry point Megler's binary with the package
  as an argument (or a small launcher that invokes Megler through the invocation
  framework). Installing BARs from the phone itself needs the installer's PPS
  interface, which an ordinary app cannot write: with root this is possible, without
  it a single Megler app with an in-app library is the fallback.

## Root on BB10: what it is and whether Megler needs it

### What appeared (sources: bb10.root.sx, stanw47/Blackberry-Research)

- Researcher's notes from February 2026 (PathTrust unlocked 07.02.2026), then
  AutoRoot v3, v4 (22 Oct 2026, update 1 on 9 Nov 2026) and "Back to the roots"
  (11 Dec 2026).
- Method: a pre-rooted **autoloader** built on a PC with the `bb10mt` tool from the
  stock autoloader of the exact firmware, flashed over USB. Tested primarily on
  **10.3.3.3216**; "versions below 10.2.1 may not work". Addons name the **8960**
  platform; the site names no models, and reading that as the MSM8960 phones (Z10
  STL100-2/3/4, Q10, Q5, Classic, Z30, Leap) is our inference. BB10 autoloaders are
  shared by SoC platform, not by cosmetic model: the Leap uses the **Z30 STA100**
  image `Z30_10.3.3.3216_STA100.exe` (one file for Z30/Classic/Leap), found and
  checksum-verified on archive.org (`z30-10333216-sta100`, MD5
  `497e5a918a214c09f944fb921d3c8c19`) — see ROOT-LEAP.md.
  The Passport (8974) is reported rooted in the other research hub.
- Chain: BB10's PathTrust lets only trusted paths run setuid/root; a symlink to a
  trusted file inherits trust, a root boot script is redirected, and v4 uses the
  unchecked `app/native/lib` files. Root persists across reboots.
- What it gives: a root shell (SSH as `devuser`, then `__root`), root for chosen apps
  (`/var/rootdata/use.root`, e.g. for Term49), installing unsigned BARs.
- Costs: reflashing (back up data first), the exact firmware build needed, base
  builds are free downloads, in-place upgrade scripts are for supporters only. The
  site's NV tool is a separate tool that can kill a modem/IMEI; it is not needed.
- Someone in the same community is also porting an Android 11 runtime onto QNX with
  a bionic shim (Classic, stanw47's hub): worth watching, possibly to credit or join.

### Verdict

**Root is not needed for Megler's mechanisms.** Everything Megler does at run time
(executable memory, faults with contexts, signals to threads, EGL/GLES, sockets,
files in the sandbox, sound) is expected to be available to an ordinary sandboxed
native BB10 app; the evidence for the one doubtful item, executable memory, is
App World emulators with dynarecs that asked for no permission.

**Root is the simplest way to install Megler in 2026**, because signing new BARs
depends on BlackBerry's dead servers. Without root, Megler can only be installed if
a debug token still works on the device, or if one of the installer gaps above lets
an unsigned BAR through. Root also makes per-app icons possible (generating and
installing one BAR per Android app from the phone), and lifts ability limits if one
turns out to be missing.

So: develop and verify on a rooted test device (10.3.3.3216), and keep the port free
of root-only calls, so that a non-root install (gap, token) runs the same binary with
a single in-app library.

## Why not BB10's own Android runtime

BB10 already runs Android apps (Android 4.3 runtime from 10.3, API 18, its own
Dalvik, NDK libraries running natively on a bionic layer over QNX). It is too old for
today's apps (minimum API 21-24 and up), has no newer framework and is closed. Two
uses remain:

- As an **alternative host**: Megler packaged as an Android 4.3 APK would run inside
  that runtime; APKs sideload without signing (`install_apk` does not check
  signatures). But every fault, signal context and futex would go through
  BlackBerry's bionic-over-QNX layer of unknown fidelity, under a runtime that may be
  killed in the background, with Megler's own Android 9 framework nested inside a
  4.3 one. A fallback for installing without root, not the main road.
- As **evidence**: its Dalvik JIT and native libraries show that QNX on these phones
  does all of Megler's low-level work for third-party code.

## Install strategy: root (decided 2026-12-14)

The user's test device is a **BlackBerry Leap** (`STR100`, Snapdragon S4 Plus
MSM8960, Adreno 225, 2 GB, touch-only, shipped on 10.3.1). The user chose the
**root** path for install, so this is the one Megler develops and ships against:

- Root installs **unsigned native BARs** directly ("Unsigned BAR applications can now
  be installed immediately upon receiving the root confirmation notification",
  AutoRoot v4), which removes the signing wall entirely — no BlackBerry servers, no
  debug token, no `andrB` Android-runtime detour.
- Root also makes **per-app BARs with their own icons** installable from the phone
  (the installer's PPS interface, writable only as root), i.e. the W10M "one appx per
  APK" model.
- If one QNX ability turns out missing (e.g. `PROT_EXEC`, thread-control on
  `/proc/self/as`), root can grant it to the Megler app (`/var/rootdata/use.root`).

**Rooting the Leap is the user's physical, PC-side step, not Megler's code and not
something done from this machine.** It carries reflash/brick/data-loss risk. Per
bb10.root.sx: build a pre-rooted autoloader with `bb10mt` from the Leap's **exact**
stock firmware and flash over USB. AutoRoot was "tested primarily on 10.3.3.3216" and
"versions below 10.2.1 may not work", so the Leap should be on **10.3.3.3216** first
(the user's Leap already is). The addons name the **8960** platform (the Leap's
chipset); the Leap-as-Z30-STA100 autoloader is confirmed covered (ROOT-LEAP.md §0),
cold-boot verified on a Leap STR100-2 on 10.3.3.3216 by the `veerman` repo. Back up
data — a reflash wipes the device.

Megler's own code stays **root-free at run time**: no root-only syscalls in the
binary, so the same build also runs under a non-root install (Sachesi, a still-valid
token) if one ever works. Root is for *installing*, not for *running*.

## Plan

0. **User roots the Leap** (10.3.3.3216, AutoRoot, over USB on the PC) and enables
   SSH as `devuser`/`__root`. Prerequisite for every step below; not Megler code.
1. **Probe BAR** (C, Screen + BPS, no Cascades), the first deliverable I build. It
   logs to `shared/misc/megler/probe.log` and checks:
   `rwx`, `rw-then-rx`, `exec-after-flush` (msync), `arm-state` (ARM loop of 10^9),
   `udf-resume` (200 SIGILL traps, Thumb and ARM, resume at odd PC), `segv-resume`,
   `thread-suspend` (signal + context + wait), `tpidruro/tpidrurw`, `r9`,
   `float-abi` of libc/libGLESv2, `sigaltstack`, `address-space` (largest reservation,
   commit until refused), EGL/GLES versions and extensions, QSA PCM open, `access_shared`
   write, `ThreadCtl`/`/proc/self/as` access. Built with the BB10 NDK, installed as an
   **unsigned native BAR via root**, launched over SSH, log pulled back (the
   `bb10-play.sh` analogue of `ios-play.sh`). This turns every "expected"/"open" above
   into a measured answer before any of the core is ported.
2. **Core on QNX**: `core/` copied from megler-w10m branch `megler` (with `UPSTREAM`
   noting the commit, QNX changes as separate commits, like megler-ios);
   `host/mg_host_qnx.c` from `mg_host_posix.c` (contexts, futex table, `MAP_LAZY`,
   `msync` flush, no `/proc/self/maps`: modules via `dl_iterate_phdr` /
   `DCMD_PROC_MAPINFO`); `mg_tests` built for QNX and run on the device over SSH, and
   the shared core still run under qemu-arm for the W10M paths.
3. **Native player**: Screen window + native EGL, touch/keys, QSA output; the demo,
   then a NativeActivity game (as on W10M: Hollow Knight-class Unity first).
4. **Java apps**: the Android 9 root and framework as on iOS, GLES gfx host, fonts.
5. **Shell**: library, settings, shared storage links; **per-app BARs** (root-only
   PPS install, one BAR + icon per Android package); background audio, notifications.
6. Later: camera, video decoding, location, sensors.

**Toolchain: ready.** The BB10 NDK 10.3.1 is installed at `C:\Users\User\bbndk-10.3.1`
and smoke-tested: `qcc -Vgcc_ntoarmv7le` (GCC 4.8.3, triple `arm-unknown-nto-qnx8.0.0eabi`)
builds a working ELF ARMv7-QNX binary; Screen/BPS/EGL/GLES2 headers and libs present;
float ABI confirmed **softfp** (Android `armeabi-v7a` convention). The only thing left
between here and the probe is the **rooted Leap reachable for install/SSH** — and the
stock autoloader for that is now located and checksum-verified (ROOT-LEAP.md §0), so
rooting is the user's physical USB step, after which the probe BAR can be built and run.

## Sources
   `shared/misc/megler/probe.log` and checks:
   `rwx`, `rw-then-rx`, `exec-after-flush` (msync), `arm-state` (ARM loop of 10^9),
   `udf-resume` (200 SIGILL traps, Thumb and ARM, resume at odd PC), `segv-resume`,
   `thread-suspend` (signal + context + wait), `tpidruro/tpidrurw`, `r9`,
   `float-abi` of libc/libGLESv2, `sigaltstack`, `address-space` (largest reservation,
   commit until refused), EGL/GLES versions and extensions, QSA PCM open, `access_shared`
   write, `ThreadCtl`/`/proc/self/as` access. Built with the NDK, installed by
   whichever route the device allows (root, token, or the `andrB`/`install_apk` gap
   — trying the gap is itself a result).
2. **Core on QNX**: `core/` copied from megler-w10m branch `megler` (with `UPSTREAM`
   noting the commit, QNX changes as separate commits, like megler-ios);
   `host/mg_host_qnx.c` from `mg_host_posix.c` (contexts, futex table, `MAP_LAZY`,
   `msync` flush, no `/proc/self/maps`: modules via `dl_iterate_phdr` /
   `DCMD_PROC_MAPINFO`); `mg_tests` built for QNX and run on the device.
3. **Native player**: Screen window + native EGL, touch/keys, QSA output; the demo,
   then a NativeActivity game (as on W10M: Hollow Knight-class Unity first).
4. **Java apps**: the Android 9 root and framework as on iOS, GLES gfx host, fonts.
5. **Shell**: library, settings, shared storage links; per-app BARs where root
   allows; background audio, notifications.
6. Later: camera, video decoding, location, sensors.

## Verified on the device (2026-12-14, root SSH, pre-probe)

The Leap was rooted (AutoRoot v4) and reached over SSH as **root**. What a shell could
confirm — promoting several rows above from *expected* to **known on hardware**:

- **CPU/OS/ABI (#1):** `uname -a` → `QNX … 8.0.0 … MSM8960_V3.2.1.1 … armle`; `pidin info`
  → 2× **QCT Krait @ 1512 MHz with FPU**, 2048 MB RAM (≈1.15 GB free). 32-bit ARMv7
  little-endian with hardware VFP — exactly the softfp `armeabi-v7a` target.
- **Loader (toolchain↔device):** `/usr/lib/ldqnx.so.2` exists (→ `/proc/boot/libc.so.3`),
  the exact interpreter our qcc binaries request — so NDK-built ARMv7-QNX ELFs will load.
- **Mem/thread introspection (#4, #6):** `/proc/<pid>/as`, `mappings`, `pmap`, `vmstat`
  are present and root-readable — the QNX stand-in for Linux `/proc/self/maps`, and the
  `DCMD_PROC_*` devctl path for thread suspend/register access.
- **Graphics (#8):** `libEGL.so.1`, `libGLESv2.so.1`, `libscreen.so.1` present, backed by
  the real Adreno driver in `/usr/lib/graphics/msm8960` + `/usr/lib/graphics/qc/libadreno_utils.so`.
- **Audio (#10):** QSA `libasound.so.2` in `/base/lib`, plus a full `/dev/snd` (pcm
  playback/capture, `masterp`, `speakerp`, `headphonep`…).
- **Install/exec footing:** root over SSH gives full fs write + `chmod +x` (verified by
  writing/chmod/removing a file), so the probe BAR binary can be pushed and run.
### Probe results (mg_probe, run on the device 2026-12-14) — 11/13 pass

The probe BAR (`probe/`) built, installed unsigned, and ran. What it settled — the
make-or-break mechanisms are **proven on hardware**:

- **Executable memory at run time — root AND a non-root uid (2000):** PASS. QNX gates
  it behind the `PROCMGR_AID_PROT_EXEC` ability even for uid 0; a process self-grants
  PROT_EXEC + MAP_FIXED via `procmgr_ability()`, and `AOP_INHERIT_YES` carries it into
  a `setuid(2000)` child — so Megler (which runs non-root) can make executable memory.
- **RW→RX `mprotect` + execute** (PLT/JIT pattern): PASS. i-cache flush via
  `msync(MS_INVALIDATE_ICACHE)` (not `__builtin___clear_cache`).
- **`udf`/SIGILL trap + resume, ARM and Thumb** (the `svc 0`→`udf` trap mechanism):
  PASS — handler advances PC past the undefined instruction and execution continues.
- **Thread suspend/continue for GC stop-the-world** (`ThreadCtl _NTO_TCTL_THREADS_HOLD`
  / `_CONT`): PASS — held thread fully frozen, resumes on continue.
- **`/proc/<pid>/as`** open+read, **TLS regs** (`tpidruro`/`tpidrurw`/`r9`): PASS.
- **Address space:** largest single reservation **1728 MB**, committed ~1.2 GB: PASS.
- **QSA PCM** (`snd_pcm_open_preferred`, card 0): PASS. **Shared-fs write**: PASS.
- **Graphics (#8) — PROVEN** (`mg_gfx`, 2026-12-14): a Screen window
  (`SCREEN_USAGE_OPENGL_ES2`) + EGL window surface + GLES2 context, cleared frame and
  `eglSwapBuffers`, all succeed from a bare process. EGL needs
  `GRAPHICS_ROOT=/usr/lib/graphics/msm8960` set (the env the navigator sets; it points
  libEGL at the Adreno driver via `graphics.conf`). Then: EGL 1.4 (Qualcomm),
  **GL_RENDERER "Adreno (TM) 225"**, OpenGL ES 2.0, GLSL ES 1.00; extensions include
  `GL_OES_EGL_image`(+`_external`), ETC1, BGRA8888, `EXT_robustness`, NV_fence — the
  hardware path Megler needs (incl. the EGLImage/TextureView route). The earlier
  headless `EGL_DEFAULT_DISPLAY` failure was the missing `GRAPHICS_ROOT`, not a Screen
  problem (Screen itself works headless).
- **Open (1 fail, not a blocker):** SIGSEGV guard-page resume via mprotect-in-handler
  is not resumable this way on QNX (the `udf` path covers Megler's trap need; guard
  pages need another approach).
- `sigaltstack` is absent from this QNX libc (not required).

**How unsigned native code runs on the rooted device:** PathTrust blocks a direct SSH
`exec` of any non-registered binary. Install as an unsigned BAR via the Application
Installer PPS as root (`print "action::install\npackage_location::<bar>\nextras::" >
/pps/system/installer/upd/current/job.<bar>` + `chmod 666` the job object) → the app's
`native/` binary becomes runnable. For the dev loop, `use.berrycore` (+reboot) adds `/`
to PathTrust so any freshly-built binary runs directly (enabled on this dev device).
- **SSH recipe** (old OpenSSH 6.2 QNX sshd drops modern ECDH/GCM): force
  `-o KexAlgorithms=diffie-hellman-group14-sha1 -o Ciphers=aes128-ctr -o MACs=hmac-sha1
  -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa`, login **root**
  (AutoRoot's `sshd_config` is `AllowUsers=root`), key `id_rsa4x`.

## Sources

- QNX abilities and `mprotect`: https://www.qnx.com/developers/docs/6.6.0.update/com.qnx.doc.neutrino.lib_ref/topic/m/mprotect.html ,
  https://www.qnx.com/developers/docs/6.6.0.update/com.qnx.doc.neutrino.lib_ref/topic/whats_new_qnx_66.html ,
  https://qnx.com/developers/docs/8.0/com.qnx.doc.security.system/topic/manual/abilities_reference.html
- PCSX-ReARMed for PlayBook (dynarec, `bar-descriptor.xml`, `Makefile.qnx`): https://github.com/CatalystG/PCSX-reARMed-PB ;
  BB10 build thread: https://forums.crackberry.com/blackberry-10-games-f275/playstation-emulator-blackberry-10-pcsx-rearmed-bb-cascades-775283-print/
- BB10 root: https://bb10.root.sx/ , https://bb10.root.sx/blog/autoroot-v4 ,
  https://bb10.root.sx/blog/autoroot-back-to-the-roots ,
  https://bb10.root.sx/blog/dynamic-library-hijacking-vulnerability-in-bb10 ,
  https://bb10.root.sx/blog/pre-rooted-autoloaders-v3 , https://bb10.root.sx/blog/v4-update-1
- Research hub (Classic/Passport root, boot write-protect, Android 11 on QNX): https://github.com/stanw47/Blackberry-Research
- BerryCore (modern userland, GCC): https://github.com/sw7ft/BerryCore ; GCC for nto: https://github.com/BerryFarm/gcc
- Debug tokens (30 days): https://devblog.blackberry.com/2014/04/application-development-from-behind-the-firewall
