# LTFS Manager: platform notes

What works where, what each system needs, and what was actually tested. For the app itself see [README_LTFS_GUI.md](../README_LTFS_GUI.md).

"Tested" below means built and run with the results shown, on the date given. Where something was only built, or not tried with a real tape drive, it says so.

## Summary

| | Windows 10/11 x64 | Linux | macOS (Intel and Apple Silicon) |
|---|---|---|---|
| GUI, CLI, tests | yes | yes | yes |
| Find tape drives | yes | yes | listed only |
| Drive tools (status, MAM, compression, encryption, diagnostics) | yes | yes | no (not written yet) |
| Mount, format, check | yes (WinFsp) | yes (FUSE 2) | LTFS core not packaged |
| Packages | portable zip, setup program | none yet: build from source | none yet: build from source |
| In-app update | yes | check only | check only |

`ltfs-gui-cli self-test` prints what the running system supports and what is missing (drive access, the LTFS programs, mount prerequisites). Start there when something does not work.

## Linux

### What it needs

| | Needed | Notes |
|---|---|---|
| Qt | 6.4 or newer: Core, Gui, Widgets, Concurrent, Network, Test | Ubuntu 24.04 and Debian 12 ship 6.4. Ubuntu 22.04 and Debian 11 ship 6.2, which is too old: use Qt's own installer (or `aqtinstall`), as the `gui-linux` CI job does. |
| Compiler, build tools | C++20 (GCC 13 and newer were tested), CMake 3.21+, Ninja or Make | |
| LTFS core | autotools, libtool, pkg-config, FUSE 2 development files, libxml2, libuuid, ICU with its tools (`genrb`) | `genrb` is in a separate package on some distributions (see the table). net-snmp only if you do not pass `--disable-snmp`. |
| To mount | the kernel's FUSE (`/dev/fuse`) and the FUSE 2 helper `fusermount` | The LTFS core uses the FUSE 2 API. Distributions have moved to FUSE 3, so the helper may not be installed. |
| To reach a drive | the `sg` kernel module, and read/write access to the drive's `/dev/sg*` | See below. |

`packaging/linux/install-build-deps.sh` installs the build packages for the families in the table (`--core` adds the LTFS core's, `--run` the mount helper).

| Family | GUI | LTFS core (added by `--core`) | Mount helper (`--run`) |
|---|---|---|---|
| Debian, Ubuntu | `build-essential cmake ninja-build qt6-base-dev qt6-base-dev-tools libgl-dev` | `automake autoconf libtool pkg-config libfuse-dev libxml2-dev uuid-dev libicu-dev icu-devtools` | `fuse3` (provides `fusermount`; older releases: `fuse`) |
| Fedora, RHEL | `gcc-c++ cmake ninja-build qt6-qtbase-devel` | `make automake autoconf libtool pkgconf-pkg-config fuse-devel libxml2-devel libuuid-devel libicu-devel icu redhat-rpm-config` | `fuse` |
| openSUSE | `gcc-c++ cmake ninja qt6-base-devel` | `make automake autoconf libtool pkg-config fuse-devel libxml2-devel libuuid-devel libicu-devel icu` | `fuse` |
| Arch | `base-devel cmake ninja qt6-base` | `fuse2 libxml2 icu util-linux-libs` | `fuse2` |

### Tested distributions

Each row is a fresh container of that distribution (x86_64) on 2026-12-07, set up only with `packaging/linux/install-build-deps.sh --core --run`: the GUI, CLI and tests built with the distribution's Qt and compiler, the LTFS core built with autotools, and a simulated tape formatted with `mkltfs` and checked with `ltfsck` (file backend).

| Distribution | Qt | GCC | GUI builds (warnings) | Test groups passed | LTFS core builds | Simulated tape format + check | Update check over https |
|---|---|---|---|---|---|---|---|
| Ubuntu 24.04.5 LTS | 6.4.2 | 13.3.0 | yes (0) | 5 of 5 | yes | yes | yes |
| Debian 13 (trixie) | 6.8.2 | 14.2.0 | yes (0) | 5 of 5 | yes | yes | yes |
| Fedora Linux 45 | 6.11.2 | 16.2.1 | yes (0) | 5 of 5 | yes | yes | yes |
| openSUSE Tumbleweed | 6.12.1 | 16.2.1 | yes (0) | 5 of 5 | yes | yes | yes |
| Arch Linux | 6.12.1 | 16.2.1 | yes (0) | 5 of 5 | yes | yes | yes |

The containers have no tape drive and no `/dev/fuse`, so mounting and real drives are not part of this. `ltfsck` ends with exit code 1 on the simulated tape although it reports the volume consistent (it also logs LTFS30061E, "Cannot unlock medium", from the file backend); the app treats that exit code of `ltfsck` as success.

Debian 12 has the same Qt as Ubuntu 24.04 (6.4) and was not run separately.

### Tape drive access

LTFS and LTFS Manager talk to a drive through its SCSI generic node (`/dev/sgN`), not through `/dev/st*`.

- **The `sg` module.** Fedora, RHEL, Arch and others do not load it by themselves; without it a drive shows up as `/dev/st0` only and the app lists it with the note that it has no `/dev/sg*` node. `sudo modprobe sg` loads it now; `packaging/linux/ltfs-gui-sg.conf` in `/etc/modules-load.d/` loads it at every boot.
- **Permissions.** systemd's udev rules give tape drives' `sg` nodes to the group `tape` on most distributions: `sudo usermod -aG tape "$USER"`, then log out and in. When opening the drive fails, the app names the group that owns the node on your system. Where the node is root-only, install `packaging/linux/60-ltfs-gui-tape.rules` (the file says how).
- A package should install both files: configure with `-DLTFS_GUI_INSTALL_SYSTEM_FILES=ON` (they go to `lib/udev/rules.d` and `lib/modules-load.d` under the prefix).

### Mounting

- `/dev/fuse` missing: `sudo modprobe fuse`.
- `fusermount` missing: install the package from the table. FUSE 3 alone installs `fusermount3`, which libfuse 2 does not use, on distributions that do not add the compatibility link.
- Unmounting tries `fusermount3 -u`, `fusermount -u`, then `umount`, so either helper is enough for that.
- The Mount tab stays usable when a prerequisite looks missing and says what it found, because the check cannot see every setup (containers, unusual paths). On Windows and macOS the same check blocks mounting, since there it is exact.

### Where the app looks for ltfs, mkltfs and ltfsck

In this order: the folder set in Settings (or `--tools-dir`), the program's own folder, `../lib/ltfs-gui/bin`, `ltfs/bin` next to the program, `../Resources/ltfs/bin` (macOS bundle), then `PATH`. A distribution package can therefore depend on a separate LTFS package (found on `PATH`) or carry its own core in `/usr/lib/ltfs-gui/bin`.

### Not there yet

- Packages: an AppImage for x86_64 and aarch64 (built in Debian 12, so glibc 2.36 or newer) and a `.deb` each for Ubuntu 24.04 and Debian 13, all with the LTFS core inside (`packaging/linux/build-appimage.sh`, `build-deb.sh`). The AppImage takes only glibc and the C++ runtime from the system; `packaging/linux/check-appimage.sh` runs each build on bare Debian, Ubuntu, Fedora, openSUSE and Arch images (no X11 libraries, no fonts, no FUSE), once on an X server and once without the system's OpenSSL. The `.deb` depends on `fuse3 | fuse`. No `.rpm` yet: Fedora, openSUSE and Arch use the AppImage or build from source.
- Only x86_64 was tested. Nothing in the GUI is specific to it, and the LTFS core supports arm64, but neither was tried here.
- The container tests have no tape drive and no `/dev/fuse`: they cover building, the unit tests, the GUI test and a simulated tape (`mkltfs`/`ltfsck` with the file backend), not mounting or a real drive.

## macOS

- **Builds and runs** on Intel and Apple Silicon with Homebrew's Qt (`brew install qtbase ninja`, then `-DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"`). CI builds and tests both. Tested here: macOS 15 on Intel, Qt 6.12, Apple clang 17, on 2026-12-07: no warnings, 5 of 5 test groups pass, the update check reaches GitHub.
- **Drives are listed** from the I/O Registry, the same way the LTFS core's `iokit` backend finds them, so the device name shown is the one `ltfs -o devname=` takes (the drive's index). This was written against the LTFS source and ran on a Mac without a tape drive: it has not seen a real drive yet.
- **Drive tools are not written.** Direct SCSI commands need an IOKit SCSITask user client; until then the Drives, Diagnostics, MAM, Compression and Encryption functions say that the platform has no drive access.
- **Mounting needs macFUSE**, including the approval of its system extension in System Settings and a restart. Its installer is inside the disk image's app (`Contents/Resources/macfuse`, passed on unchanged under macFUSE's licence), and the Mount tab offers **Install macFUSE...** while it is missing; the self-test says so too. An own build points at https://macfuse.github.io instead.
- **The LTFS core is inside the app** (`Contents/Resources/ltfs`: `ltfs`, `mkltfs`, `ltfsck`, the IOKit and file tape backends), with its Homebrew libraries; `mkltfs` and `ltfsck` were run from the packaged app on a simulated tape. The core programs use the libfuse of an installed macFUSE (`/usr/local/lib`, the one that matches the installed extension) and a copy inside the app (`Contents/Resources/ltfs/lib/fuse`, with the macFUSE framework that library loads) when there is none, so `mkltfs` and `ltfsck` also start on a Mac without macFUSE; the package build checks both cases. The package build takes the headers and libraries out of the macFUSE installer, so macFUSE need not be installed on the Mac that builds. Not yet tried with a real drive.
- **Disk images** for arm64 and x86_64 (`packaging/macos/build-macos.sh`), macOS 15 or newer (the Homebrew libraries they carry are built for it). The app is signed ad hoc, not with a Developer ID, and not notarised: the first start needs **Open** from the context menu.

## Windows

- Windows 10 or 11, 64-bit (x64). Windows on Arm was not tried.
- Tape drive commands and global drive letters need Administrator rights, so the app asks for them at start (Settings can turn that off).
- A drive needs a tape class driver to appear as `\\.\TapeN`. Windows' own LTO driver does not claim every drive by itself; the app lists such a drive, says why it cannot be used and offers to install the built-in driver for it.
- Mounting goes through WinFsp, which the setup program installs when it is missing (the portable zip has its installer in `redist\`).
- Files on a mounted tape are reported as offline, so Explorer does not read them while folders are browsed. WinFsp's FUSE layer has no way to say that, so `ltfs.exe` adds the attribute one level below it (`src/ltfs_winfsp.c`); if a future WinFsp is not recognised there, the mount works as before without the attribute and the log says so (LTFS14127W). Tested on a simulated tape with WinFsp 2.2: an Explorer window in extra large icons read nothing, and a sweep of every property column and a thumbnail for 13 files made 7 read requests instead of 6802. Not yet tried on a real tape.
- Linux and macOS file managers have no such attribute: their thumbnailers read files on a mounted tape like on any disk. Turn thumbnails off for the tape's folder there, or use the app's Browser tab, which never opens files to list them.
- Tested with a real drive (HP LTO-5, Microsoft's LTO driver) on Windows 10: read-only mount of a write-protected cartridge, file read with matching SHA-256, unmount, the Explorer agent mounting on load. Writing to a real tape, setting an encryption key on a drive and the driver installation have not been run on hardware yet; writing was tested on a simulated tape.
- The details are in [README_LTFS_GUI.md](../README_LTFS_GUI.md#windows-ltfs-core-and-winfsp).

## Updates

The check works everywhere; what happens next depends on how the copy was installed. See [Updates](../README_LTFS_GUI.md#updates).

| Copy | Detected by | Update |
|---|---|---|
| Windows setup program | the install folder recorded in the registry is the folder the program runs from | new setup program, verified, started |
| Windows portable folder | licence texts and `ltfs\bin` next to the program | new folder unpacked beside the old one |
| Linux AppImage | the `APPIMAGE` environment variable | new AppImage saved beside the old one |
| macOS app | the program runs from an `.app` bundle that is not a build folder | new disk image, verified, opened |
| Anything else (.deb, own build) | none of the above | release page |

Releases of LTFS Manager are tagged `gui-v<version>`, matching `gui/VERSION`. Pushing such a tag starts `.github/workflows/release-gui.yml`, which builds the packages for Windows, Linux and macOS (`packages.yml`) and attaches them to a draft release; the update check only sees it once the draft is published.
