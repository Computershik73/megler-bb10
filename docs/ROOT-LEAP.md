# Rooting the BlackBerry Leap for Megler

How to get root on a BlackBerry Leap so Megler's unsigned native BAR can be installed
(decision in [FEASIBILITY.md](FEASIBILITY.md), "Install strategy: root"). Written
2026-12-14 from the bb10.root.sx AutoRoot v4 pages.

**This is the user's physical, PC-side operation; it is not done from the Megler build
machine and not by Megler's code. It reflashes the phone and carries a real brick /
data-loss risk. Back up the Leap first and treat it as a full wipe.**

Each fact is tagged: **[site]** from bb10.root.sx, **[BB10]** general BlackBerry 10
knowledge, **[?]** not stated anywhere I found — verify before relying on it.

## What the Leap is, and why it fits

- Leap = model **STR100-1 / STR100-2**, Qualcomm **MSM8960** (Snapdragon S4 Plus),
  touch-only, shipped on 10.3.1, updatable to the last official **10.3.3.3216**. [BB10]
- bb10.root.sx names no device models, but ships **8960**-platform helpers labelled
  "8960 10.3.3.3216" (`unlock_path_trust.zip`, `launcher_patch.zip`). The Leap is an
  8960 device, so this is the platform/firmware it matches. [site]
- Root was "tested primarily on **10.3.3.3216**"; "versions below 10.2.1 may not
  work"; "Compatibility with other BlackBerry 10 releases is not guaranteed." [site]
- **The user's Leap is already on 10.3.3.3216** (confirmed 2026-12-14), the exact
  tested build — no OS change needed, best-case compatibility. Build the rooted
  autoloader from the Leap's own 10.3.3.3216 stock autoloader.

## Method: build a rooted autoloader, then flash it

The site provides **no ready-made per-model autoloader**. You build a custom one from
the Leap's exact stock autoloader with the `bb10mt` tool, then flash it. [site]

### 0. Prerequisites (on a Windows or Linux/macOS PC)

- A PC with a USB cable. `bb10mt` ships for both Windows (`bb10mt.exe`) and
  Linux/macOS (`bb10mt`). [site] BlackBerry Link / Blend is **not** mentioned. [site]
- **Windows reality (2026-12-14):** running the RIM `_os.exe`/`_radio.exe` autoloader
  fails with *"Could not connect to BlackBerry Device Manager"* unless **BlackBerry
  Device Manager + the RIM USB driver (VID 0FCA)** are installed. They come with
  **BlackBerry Link** (BB10 desktop app). Official servers are dead; the verified
  installer is `BlackBerryDesktopSoftware_1.2.0.52_B59.exe` (= BlackBerry Link 1.2.0.52
  for BB10, 196,257,976 B, MD5 `779af22b3024419b3d93a6c1d04a2d2d`, SHA-1
  `283af2ac3815a8dde9bca9a30bf4f651f62a626c`), the same file in two archive.org items
  (`blackberry-desktop-software_202112` and `blackberry-passport-apps-software`, the
  latter curated "checked for malware"). Staged in `megler-bb10-root\pc-drivers\`.
  Alternative, no BlackBerry software: bind **WinUSB** to the device with **Zadig** and
  flash with `bb10mt flash` over libusb (the Linux-style path).
- Developer Mode is **not** mentioned as required. [site]
- The v3 (older) tool needed `lzo2.dll` and `libusb`; whether v4's `bb10mt` needs
  them is not stated — have them ready if it complains. [site]/[?]
- **The Leap's stock 10.3.3.3216 autoloader** (a single ~3.07 GB `.exe`). The site
  does **not** provide it. [site] Crucially, BB10 autoloaders are shared by **SoC
  platform, not by cosmetic model**: there is **no file named "STR100-2" / "Leap"** —
  the Leap (MSM8960) boots the **Z30 STA100** autoloader, one image shared by Z30,
  Classic and Leap. [BB10] **Found and verified** (2026-12-14):
  - archive.org item **`z30-10333216-sta100`** — "BlackBerry Z30 (STA100) 10.3.3.3216
    Firmware", creator BlackBerry, dated 2018-04-04, curator note "checked for malware".
    Page: `https://archive.org/details/z30-10333216-sta100`
  - File `Z30_10.3.3.3216_STA100.exe`, **3,073,914,372 B**,
    **MD5 `497e5a918a214c09f944fb921d3c8c19`**,
    **SHA-1 `e87bca8b9ec90a3641648b8c04209c57c37b7ae9`**.
    Direct: `https://archive.org/download/z30-10333216-sta100/Z30_10.3.3.3216_STA100.exe`
  - The same MD5 is published three ways that agree to the character: archive.org's
    own computed file metadata, the item description, and the `veerman/blackberry-afterlife`
    repo, which was **cold-boot verified on a Leap STR100-2 on 10.3.3.3216**. Split
    payloads (from that repo): OS `…STA100.0.signed` (3,010,003,896 B)
    SHA-256 `c91f679b615b3c28c097bbd427fa0f9805642972655c91c42749817ef3231e7c`;
    radio `…STA100.1.signed` (54,657,856 B)
    SHA-256 `9af6da88fb44d0c454d29ba871af94b9f2459c578743587e462e1eff5050f1cb`.
  Verify MD5 after download, before flashing.

### 1. Download from bb10.root.sx [site]

- `autoroot_v4.zip` — `https://bb10.root.sx/blog/autoroot-v4/autoroot_v4.zip`
- `bb10mt` (alpha v0.5.9.999) — `https://bb10.root.sx/downloads/bb10mt/bb10mt_alpha.zip`
- `id_rsa4x` (the default SSH private key) — `https://bb10.root.sx/downloads/id_rsa4x`
- 8960 helpers (if the patch needs them): `unlock_path_trust.zip`,
  `launcher_patch.zip` from the home page.
- Newest alternative exploit builds (from "Back to the roots", 11 Dec 2026):
  `v4.5.zip` (mount-based, "more reliable") or `v4.6.zip` (blupdater-based). Their
  relation to the `autoroot_v4` build flow is not stated. [site]
- Only the **upgrade scripts** (`v3tov4.sh` etc.) are supporter-gated; the base
  downloads are not labelled as paid. [site]

### 2. Write `patch.txt` [site]

The `-s` directives file. The documented essentials:

```
touch /var/rootdata/use.root     # adds __root and u_root SUID/SGID to pathtrust
touch /var/rootdata/use.sshd     # starts sshd as root at boot
# touch /var/rootdata/use.berrycore   # (optional) adds / to pathtrust
```

### 3. Build the rooted autoloader with bb10mt [site]

The Leap *is* a Z30-STA100 device, so the input is literally the Z30 autoloader above:

Windows:
```
bb10mt.exe batch -i Z30_10.3.3.3216_STA100.exe -s patch.txt -o \tmp\leaproot
```
Linux/macOS:
```
./bb10mt batch -i Z30_10.3.3.3216_STA100.exe -s patch.txt -o /tmp/leaproot
```

This produces an `_os.exe` and a `_radio.exe` in the output folder. [site] The
loader signature for this STA100 image must be listed in `bb10mt.ini` `[Loaders]`;
the `veerman` flashing notes give the Leap/STA100 hardware-ID line as
`06002e0a=LDR_29` (verify against the shipped `bb10mt.ini` before relying on it). [?]

### 4. Flash, in order [site]

With the Leap connected by USB:

1. Run **`_os.exe`** first. "It will display an error at the end of the process —
   this is normal; please ignore it." [site]
2. Then run **`_radio.exe`**. [site]

The device reboots into the reflashed OS. How long it takes, what the screen shows,
and whether user data is wiped are **not stated** [site]/[?] — an autoloader reflash
normally wipes the device [BB10], so back up first. Root persists across reboots. [site]

### 5. Confirm root and open a shell

- **"root confirmation notification"**: v4 says unsigned BARs can be installed "upon
  receiving the root confirmation notification" — what it looks like is not
  described. [site]/[?]
- **SSH** — **verified 2026-12-14.** `use.sshd` runs sshd as root at boot, and the
  pushed `sshd_config` is `AllowUsers=root` / `PermitRootLogin=yes` — so you log in as
  **root directly** (NOT `devuser`; the site's "devuser" is the old dev-mode flow). The
  pushed `authorized_keys2` holds the `id_rsa4x` pubkey. BB10's sshd is OpenSSH 6.2
  (2013) and drops a modern client at ECDH/GCM, so force legacy algorithms:
  ```
  ssh -i id_rsa4x \
    -o KexAlgorithms=diffie-hellman-group14-sha1 \
    -o Ciphers=aes128-ctr -o MACs=hmac-sha1 \
    -o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa \
    root@<leap-ip>
  ```
  The Leap's IP is on its Wi-Fi screen (e.g. 192.168.31.169). The key needs `chmod 600`.
  You are already root — no `__root` needed for a root shell (that helper matters for
  giving *other* apps root via `use.root`). `scp` works with the same `-o` options.
- A uid=0 check command is **not** given on the site. [site] (`id` in the `__root`
  shell is the obvious check. [BB10])

### 6. Install an unsigned native BAR (what this was all for) [site]/[?]

The only statement: "Unsigned BAR applications can now be installed immediately upon
receiving the root confirmation notification." No tool, command or UI is named. [site]
The practical routes, to be confirmed on the device: the device's own installer over
root, or Sachesi/`blackberry-deploy` once signature enforcement is lifted. [?]
This is exactly the step Megler's first deliverable (the probe BAR) will exercise.

## Risks and recovery [site]/[BB10]

- "Use the Product at your own risk"; "educational and research purposes only". [site]
- A test phone was bricked by "accidental MCT + NVRAM overwrite". [site] Do **not**
  touch the NVRAM tool (`mod_nvram`) — Megler does not need it.
- Do **not** add `sys.appworld` to the patch's `removeapp` list, "or the mechanism
  breaks". [site]
- Keep the stock Leap 10.3.3.3216 autoloader: re-running it reflashes clean stock to
  recover from a bad root. [BB10] NVRAM backups are kept at
  `/accounts/1000/shared/downloads/nvram`. [site]
- The site gives **no** explicit unbrick procedure. [site]

## Status 2026-12-14: rooted autoloader BUILT — ready to flash

- **Device is a Leap STR100-2** on 10.3.3.3216 (user, 2026-12-14). BB10 autoloaders
  are per hardware/radio variant, so an **STR100-2** (not STR100-1) autoloader is
  required.
- **AutoRoot tooling is downloaded** to `C:\Users\User\megler-bb10-root\autoroot`:
  `autoroot_v4.zip` (contains `bb10mt` for win/linux/macos, `bb10mt.ini` loader table,
  `patch.txt`, `loaders.dat`, and the `patchdata/` root payload: `btool`, rcfs images,
  SSH keys), the newer patchsets `v4.5.zip` (mount-based) / `v4.6.zip`
  (blupdater/getroot), `v4upd1.zip` (on-device update), `id_rsa4x` (SSH key), the 8960
  helpers `unlock_path_trust.zip` / `launcher_patch.zip` / `unu_launcher_patcher.zip`,
  and `asroot.zip` (the `__root` helper source). All verified as valid zips/PEM.
- **Verified mechanics** (from the downloaded `patch.txt` / `bb10mt.ini` / `asroot`):
  bb10mt patches a **stock autoloader** whose loader signature is in `bb10mt.ini`
  `[Loaders]`; the payload enables `use.root`/`use.sshd`, installs `btool`, and takes
  root by dropping `libslog2.so.1` into `sys.appworld` and `libscs.so.1` into
  `sys.smartcard` (the unlisted-lib / dynamic-library-hijack vector — so those two
  apps must NOT be removed). `__root` = `asroot` granting procmgr abilities (incl.
  `PROT_EXEC`, `MAP_FIXED`) then `setuid(0)` → root ksh.
- **Autoloader blocker RESOLVED (2026-12-14).** The source is the archive.org item
  **`z30-10333216-sta100`**, file `Z30_10.3.3.3216_STA100.exe`, 3,073,914,372 B,
  MD5 `497e5a918a214c09f944fb921d3c8c19` (details and SHA-1/split hashes in §0 above).
  - The earlier search failed on a wrong assumption: BB10 autoloaders are per **SoC
    platform**, not per cosmetic model, so there is no "STR100-2" or "Leap" file at
    all — the Leap (MSM8960) uses the **Z30 STA100** image, which is on archive.org and
    cross-checked three ways (archive.org file metadata, item description,
    `veerman/blackberry-afterlife`, the last cold-boot verified on a Leap STR100-2 on
    10.3.3.3216). `archive.org/blackberry10-autoloaders` separately has Leap only as
    STR100-1 .159/.498, which is why the model-name search came up empty.
  - `osforblackberry.com` is **dead/hijacked** (now a gambling-spam page "JOKO4D";
    the old item URL 404s) — do not use it.
  - Still flash at your own risk: verify the MD5 after download, flash only the **stock**
    OS+radio (modified OS images are what produced the public red-blink reports), never
    unplug during `Flashing:`.

## Rooted autoloader built 2026-12-14 (PC side done)

Built on this PC with AutoRoot v4 + `bb10mt` 0.6.0.0 beta4 from the verified stock
image, `./bb10mt.exe batch -i Z30_10.3.3.3216_STA100.exe -s patch.txt -o out`:

- Output `C:\Users\User\megler-bb10-root\build-v4\out\`:
  - `Z30_10.3.3.3216_STA100_os.exe` — 3,019,256,516 B, SHA-256
    `57f65d955419d74f1b3fb357490fb9ac05b0360c0e40cc1e25555338bbbd454e`
  - `Z30_10.3.3.3216_STA100_radio.exe` — 63,910,476 B, SHA-256
    `10b3b31bc6833f32fd1a7538b752415f00e1513883c305237970c5eb2bbaebda`
  - (These hashes are of *our* build; they are not published anywhere to cross-check
    against — the trust chain is the stock-image MD5 above + the known patch.)
- Patch applied cleanly: removed the stock bloatware, touched `use.root` + `use.sshd`,
  pushed `libslog2.so.1` into `sys.appworld` (the hijack), pushed `btool`/Term49/SSH
  host key + `authorized_keys2`, disabled navigator autorun, marked first-run done.
- **`bb10mt` runtime deps** (not bundled; the site's "have them ready" warning): the
  FPC-built `bb10mt.exe` is 64-bit and needs, in its folder, `libusb-1.0.dll`
  (from libusb v1.0.30 MinGW64, sha256 of the .7z `7fb1dfec…398c79`) and an LZO DLL
  **named `lzo2.dll`** (MSVC name — the MinGW `liblzo2-2.dll` from MSYS2
  `mingw-w64-x86_64-lzo2-2.10-3` copied to `lzo2.dll`; `liblzo2.dll`/`liblzo2-2.dll`
  alone were not found by the loader). Staged in `build-v4\` and `libusb\`.
- **Disk:** `batch` needs ~11.7 GB free on the output partition (3 GB image →
  uncompressed rcfs/ufs + repack). First run failed with 1.5 GB free; reclaimed ~14 GB
  by deleting stale `pch.pch` build caches, then it succeeded. Delete the `out\`
  intermediates (`.ifs/.ufs/.signed/.unsigned/.sig2/.mbr/.lst`) after the build — only
  `_os.exe`/`_radio.exe` are needed.

**Next = the user's physical USB flash:** run `_os.exe` first (it prints an error at
the very end — normal, ignore), then `_radio.exe`; device reboots into the rooted OS,
SSH as `devuser` with `id_rsa4x`. Keep the stock `Z30_10.3.3.3216_STA100.exe` to
reflash clean if anything goes wrong.

## Open items to resolve before/while doing this

- ~~The **SSH IP/username** and **root-shell invocation** on first boot~~ — **resolved
  2026-12-14**: log in as **root** with `id_rsa4x` + the legacy-algorithm options above;
  the SSH session is already a root shell.
- The exact **unsigned-BAR install** command/flow under root (the probe BAR settles it).

## Sources

- https://bb10.root.sx/ , https://bb10.root.sx/blog/autoroot-v4 ,
  https://bb10.root.sx/blog/autoroot-back-to-the-roots ,
  https://bb10.root.sx/blog/v4-update-1 , https://bb10.root.sx/blog/pre-rooted-autoloaders-v3
- Autoloader: https://archive.org/details/z30-10333216-sta100 (metadata
  https://archive.org/metadata/z30-10333216-sta100)
- Leap STR100-2 flash/root, verified on 10.3.3.3216:
  https://github.com/veerman/blackberry-afterlife (leap/README.md,
  leap/notes/flashing-bb10-from-linux.md); open-source flasher
  https://github.com/bb10root/bb10mt
