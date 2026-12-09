# 2026-12-08: Linux and macOS packages without missing dependencies

Request: "make the macos and Linux versions cleaned up no missing depednecys" (after the v1.0.0 release).

## What the published 1.0.0 packages lacked (measured)

The 1.0.0 AppImage and .deb files were run in bare containers on the build server (2 CPUs / 3 GB cap): Ubuntu 24.04, Debian 12, Fedora, openSUSE Tumbleweed, Arch.

- AppImage, window: `libEGL.so.1 libGLX.so.0 libOpenGL.so.0 libX11.so.6 libX11-xcb.so.1 libxcb.so.1 libICE.so.6 libSM.so.6 libfontconfig.so.1 libfreetype.so.6 libharfbuzz.so.0` not found on all five (27 files affected). These are the libraries linuxdeploy leaves to the system.
- AppImage, command line: `libcom_err.so.2` not found on openSUSE. The LTFS core (mkltfs, ltfs) ran everywhere.
- AppImage: OpenSSL is opened by name at run time and was not inside; no fonts inside; the command line could not be reached from the AppImage (AppRun was a link to the app).
- .deb with `--no-install-recommends`: all libraries found, but no `fusermount` (fuse3 was only recommended).
- macOS (from the build script and the 1.0.0 notes): the core programs link `/usr/local/lib/libfuse.2.dylib` (macFUSE), so mkltfs, ltfsck and ltfs did not start without macFUSE, and macFUSE had to be downloaded by hand.

## Changes (branch release/1.0.1, uncommitted until asked)

- `packaging/linux/build-appimage.sh`: after linuxdeploy, every library still loaded from the system is copied in until only glibc and the C++ runtime are left outside; the finished AppImage is checked for that and the build fails otherwise. GL integration plugins removed (the app draws without OpenGL). OpenSSL 3 in `usr/lib/openssl`, DejaVu fonts in `usr/share/ltfs-gui/fonts`. `packaging/linux/AppRun.sh` is the start script: `cli <command>` or a link named `ltfs-gui-cli` runs the command line; it sets nothing in the environment.
- App: `platform::useBundledTlsIfNeeded()` loads the bundled OpenSSL only when the system has no `libssl.so.3`; `useBundledFontsIfNeeded()` loads the bundled fonts only when the system has none. The self-test prints a `TLS:` line. The window test checks that text is drawn.
- `packaging/linux/check-appimage.sh` and the workflow job `appimage-bare`: the finished AppImage on bare Debian 12/13, Ubuntu 24.04, Fedora, openSUSE, Arch (x86_64) and Debian 12, Fedora (aarch64); one with an X server (Xvfb), one with the system's OpenSSL renamed.
- `.deb`: `Depends: fuse3 | fuse`; the install check runs with `--no-install-recommends` and wants `fusermount`.
- macOS: libfuse becomes an `@rpath` reference looked up in `/usr/local/lib` first (an installed macFUSE) and in `Contents/Resources/ltfs/lib/fuse` second (a copy), so the core programs start without macFUSE. The macFUSE installer is inside the app (its licence allows passing it on with free software; text in `packaging/macos/macfuse-LICENSE.txt`), and the Mount tab shows **Install macFUSE...** while macFUSE is missing. The build checks with `DYLD_PRINT_LIBRARIES` that the programs load only macOS, the app and macFUSE's libfuse, and repeats the core check with macFUSE put aside (build machines only).
- `gui/VERSION` 1.0.1. Docs: README, README_LTFS_GUI, QUICKSTART, docs/INSTALL.md, docs/PLATFORMS.md.

## What cannot be inside a package

- Linux: the kernel's FUSE and the setuid helper `fusermount` (to start an AppImage without unpacking it, and to mount as a user). The .deb depends on the package; the AppImage says what is missing.
- macOS: macFUSE's system extension can only be set up by its own installer, with the user's approval in System Settings.

## Verification

- Windows (this PC): builds, 5/5 tests, self-test prints `TLS: OpenSSL 3.6.5`.
- A commit and push of the branch for GitHub's builders was not permitted without being asked for, so the Linux AppImage was built from the working tree on the build server (Debian 12 container, 2 CPUs / 3 GB) and checked there. Results below.

### Linux AppImage 1.0.1, built from the working tree (Debian 12 container)

Build: 5/5 tests; besides linuxdeploy's set it copied `libEGL.so.1 libGLX.so.0 libGLdispatch.so.0 libICE.so.6 libOpenGL.so.0 libSM.so.6 libX11-xcb.so.1 libX11.so.6 libcom_err.so.2 libexpat.so.1 libfontconfig.so.1 libfreetype.so.6 libgpg-error.so.0 libharfbuzz.so.0 libxcb.so.1`; the finished AppImage loads only glibc and the C++ runtime from the system. 36.9 MB (1.0.0: 31.9 MB).

`check-appimage.sh` on bare images (no X11 libraries, no fonts, no FUSE):

| System | Libraries (107 files) | Core on a file tape | TLS in use | CA certificates | Update check (HTTPS to GitHub) | Window test |
|---|---|---|---|---|---|---|
| Debian 12 | all found | ok | bundled OpenSSL 3.0.22 | the package's copy | reached GitHub | 16 passed, real letters |
| Ubuntu 24.04 + Xvfb | all found | ok | system 3.0.13 | the package's copy | reached GitHub | 16 passed offscreen and on the X server |
| Fedora 45 | all found | ok | system 4.0.3 | system | reached GitHub | 16 passed |
| openSUSE Tumbleweed | all found | ok | system 3.5.3 | system | reached GitHub | 16 passed |
| Arch | all found | ok | system 4.1.1 | system | reached GitHub in the first run (GitHub's hourly limit in the second) | 16 passed |
| Debian 13, system libssl moved away | all found | ok | bundled 3.0.22 | the package's copy | GitHub's hourly limit (no TLS error) | 16 passed |

Found and fixed on the way:

- First build: the window drew an empty box for every letter on the bare systems, and the test passed anyway. Qt lists three stand-in families ("Serif", "Sans Serif", "Monospace") even without any font, so "no fonts" was never detected. The detection now ignores them, and the window test compares the pictures of two different letters (boxes look the same). Screenshot from the X server run looked at: text is drawn in DejaVu Sans.
- The check script used `find`, which bare openSUSE does not have, and passed without looking at anything. It now walks the folders in the shell and fails when it saw fewer than 50 files.
- On Arch and Fedora (OpenSSL 4 only) Qt found the system's OpenSSL on its own; the bundled copy was loaded too, for nothing. It is now loaded only when no `libssl.so.3` or newer is in the system's library folders.
- Bare Debian has no CA certificates: the update check failed with a certificate error. The AppImage now carries Debian's `ca-certificates.crt` and uses it only when the system has none.

Also checked: `AppImage cli tools` and a link named `ltfs-gui-cli` run the command line ("This copy: Linux AppImage"); `fuse3` installed without recommended packages provides `/usr/bin/fusermount` on Ubuntu 24.04 and Debian 13.

### Not verified yet

- The .deb build with the new dependency line, the aarch64 AppImage, and everything on macOS (fallback libfuse, the bundled macFUSE installer, the Install macFUSE button): these need GitHub's builders, so a commit and push of `release/1.0.1`.
- Windows on this PC: builds, 5/5 tests, the window test passes with the new text check.

## Later the same day: committed, GitHub builders, and the Intel Mac Mini

"commit and push current work though / then continue": committed as bff912f on `release/1.0.1` and pushed. On GitHub both AppImages (x86_64, aarch64), both .deb packages (with `fuse3 | fuse` as a dependency and `fusermount` present after an install without recommended packages) and all eight bare-system runs passed. The macOS jobs of that commit failed, as the Mac Mini had shown in the meantime they would.

"You have both x86 and M1 macs on runners locally for testing": the macOS package was built from the working tree on the Intel Mac Mini over SSH (macOS 15.8, Homebrew Qt 6.12.1, macFUSE not installed, so the Mac a user without macFUSE has). The M1 MacBook did not answer.

Found and fixed there:

- macFUSE's `libfuse.2.dylib` loads `MFMount.framework` from `/Library/Filesystems/macfuse.fs`; a copy of libfuse alone does not load on a Mac without macFUSE (tried with dlopen: "Library not loaded"). The fallback now carries that framework and the copy of libfuse points at it (`@loader_path`). With it, libfuse loads and `fuse_version()` answers.
- The build no longer needs macFUSE installed: headers, libfuse and the framework come out of the installer package (`pkgutil --expand-full`), with a relocated `fuse.pc`. `build-core.sh` got `LTFS_CORE_SKIP_CHECK=1` because the staged programs only start once the app has its libfuse.
- `codesign` refused the app ("resource fork, Finder information, or similar detritus"): the installer file brings Finder attributes from its disk image; `xattr -cr` before signing.
- The packaged app had no offscreen platform plugin, so `--gui-test` and `--screenshots` aborted outside a desktop session; it is copied in now, as in the other packages.
- The window test expected Mount Tape to be enabled whenever ltfs is found; without macFUSE (or WinFsp) the app turns it off. The test follows that now and checks that Install macFUSE is offered.
- The Mount tab's note named the installer's full path; in the window it is now one sentence above the button (the self-test and the command line keep the path, as `open "<path>"`).

Result on the Mini (no macFUSE): 5/5 tests; libfuse in use is the copy in the app; mkltfs and ltfsck work on a file tape, ltfs starts; the programs load only macOS and the app; self-test names the installer; window test 17 passed, 0 failed ("Mount Tape is disabled ... mount prerequisites missing", "Install macFUSE is offered"); screenshot of the Mount tab looked at. From the finished disk image (77.9 MB; 1.0.0 was 53 MB): signature valid, mkltfs formats a file tape, the update check reaches GitHub, the installer package is still signed and notarised by its developer.

Not tried: clicking Install macFUSE and going through the installer (it needs an administrator and a restart), mounting, and a real drive on macOS.

## 2026-12-09: GitHub builders for 88074c6, and one installer version for every build

The macOS fixes were committed as 88074c6 on `release/1.0.1` and pushed. GitHub's Packages run for that commit: all 15 jobs passed (Windows, both AppImages, both .deb packages, the 8 bare-system AppImage checks, macOS Intel and macOS Apple Silicon). The Apple Silicon job was first cancelled for lack of a runner and passed on the re-run.

What the two macOS jobs showed (both builders have macFUSE installed through Homebrew):

- With macFUSE installed: libfuse in use is `/usr/local/lib/libfuse.2.dylib`; mkltfs and ltfsck work on a file tape, ltfs starts.
- With macFUSE put aside: libfuse in use is the copy in the app; the same core checks pass; the self-test names the installer; window test 17 passed, 0 failed, 16 skipped.

Found there: the two builders carried different installers. The Intel builder's Homebrew gave macFUSE 5.3.3 (14 MB), the Apple Silicon one 5.5.0 (21 MB), because the script took whatever the build machine's Homebrew had. Changed (not committed yet): `build-macos.sh` now downloads one named release (5.5.0) from macFUSE's GitHub releases into the build folder and stops when the SHA-256 is not the expected one; `MACFUSE_DMG` names a local copy to use instead (it is checked the same way), `MACFUSE_VERSION` and `MACFUSE_SHA256` choose another release. Address and checksum are the ones Homebrew's macfuse cask lists for 5.5.0.

Checked on the Intel Mac Mini (no macFUSE): the build downloaded 5.5.0, checksum as expected, the package is signed and notarised by its developer, 5/5 tests, fallback libfuse in use, core checks pass, window test 17 passed, 0 failed, disk image built.

Still not tried: Install macFUSE through the real installer (administrator and restart), mounting and a real drive on macOS, the Apple Silicon MacBook (it was offline).
