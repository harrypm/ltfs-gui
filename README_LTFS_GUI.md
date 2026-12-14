# LTFS Manager (Qt6)

A desktop app for LTO tape drives and LTFS volumes: find drives, mount and format LTFS tapes, read and write cartridge memory (MAM), and run drive diagnostics. It is written in C++ with Qt6 and replaces the earlier Python/tkinter GUI (`ltfs_gui.py`, removed). Screenshots of the old GUI are kept in [docs/legacy-tkinter](docs/legacy-tkinter/README.md).

The app talks to drives directly with SCSI commands (pass-through), so it needs no `mt`, `sg3-utils`, `lsscsi` or `tapeinfo`. Mounting, formatting and checking run this repository's own `ltfs`, `mkltfs` and `ltfsck`.

## Install

- **Windows**: the setup program or the portable zip from a release tagged `gui-v...` on the [Releases page](https://github.com/harrypm/ltfs-gui/releases). Both hold the app, the LTFS core and the WinFsp installer.
- **Linux**: the AppImage (x86_64 or aarch64, any distribution with glibc 2.36 or newer) or the `.deb` for Ubuntu 24.04 / Debian 13, from the same page. Both carry the LTFS core. Other distributions build from source.
- **macOS**: the disk image for Apple Silicon or Intel (macOS 15 or newer), with the LTFS core inside the app. Mounting needs macFUSE; its installer comes inside the app (**Install macFUSE** on the Mount tab).

[QUICKSTART.md](QUICKSTART.md) is the short version; [docs/INSTALL.md](docs/INSTALL.md) has every step, where to get a Windows build newer than the latest release, updating, uninstalling and how a release is made.

## Platform status

| | Linux | Windows | macOS |
|---|---|---|---|
| Find drives | sysfs (`st` and `sg`) | tape class driver (`\\.\TapeN`), SCSI adapters, and drives that still lack a driver | I/O Registry (listed, with the name LTFS uses) |
| Drive tools (info, status, MAM, compression, encryption, diagnostics) | SG_IO on `/dev/sgN` | `IOCTL_SCSI_PASS_THROUGH_DIRECT` | not yet (IOKit SCSITask planned) |
| Mount, format, check (LTFS core) | yes (FUSE 2) | yes: this repository's core with a Windows SCSI backend, mounted as a drive letter through WinFsp | the core is in the app (IOKit tape backend); format and check need nothing else, mounting needs macFUSE (installer inside the app); not yet tried with a real drive |
| File browser and copier | yes | yes | yes |
| Explorer agent (drive status, mount on load and after a restart) | n/a | yes | n/a |
| Packages | AppImage (x86_64, aarch64), .deb (Ubuntu 24.04, Debian 13), or build from source ([distributions](docs/PLATFORMS.md)) | portable zip and setup program | disk image (arm64, x86_64) |
| Update check | yes (the AppImage downloads its successor; .deb and own builds open the release page) | yes (portable and setup program update themselves) | yes (downloads and opens the new disk image) |

[docs/PLATFORMS.md](docs/PLATFORMS.md) has the details per platform: tested distributions and their packages, FUSE, device permissions, and what is still missing.

## Tabs

- **Tape Drives**: every tape drive with generation, serial, firmware and device paths. Drive Info, Load, Eject and Rewind.
- **Mount/Unmount**: mounts a cartridge with `ltfs` (Linux: a folder under `~/LTFS`; Windows: a drive letter). It also sets when the index is written, read-only and eject-on-unmount. After an unmount the app waits for LTFS to finish writing the index before the drive can be used again.
- **Browser**: this computer on the left, a mounted tape on the right, with a tape-safe copier between them: one file at a time in large blocks, into a temporary name that becomes the real name only when the file is complete, file times kept, existing files skipped or replaced, and each copy read back and checked (SHA3-256 by default; also SHA3-384, SHA3-512, SHA-256, SHA-512, and the legacy SHA-1 and MD5). Reading, hashing and writing run in threads of their own at the same time. For every file it shows the seek (time until the first data arrived: on tape, positioning plus the first read) and the transfer time, with progress, speed and time left; Pause and Cancel stop between blocks. The same copier is `ltfs-gui-cli copy`.
- **Hash files** (Browser tab): text files in the format of `sha256sum` and `md5sum`, so a tape can be checked later. With the default SHA3-256 they are named `Holiday.sha3-256`; LTFS Manager checks them on any system (the Hash button, `ltfs-gui-cli hash check`), and so does GNU coreutils 9.8 or newer (`cksum -a sha3 -l 256 --check Holiday.sha3-256`; Debian 13, Ubuntu 24.04 and Windows have no SHA-3 tool of their own). Choose SHA-256 for lists that `sha256sum -c` checks on any system. A copy can write them, holding the hash of what was read from the source: one list for the whole copy in the destination folder, named after what is copied (a list that is already there is added to, so a copy that was cancelled and run again ends with one complete list), or `name.sha3-256` beside every copy. Each pane's **Hash** button does the same for files that are already there (one list for the selection, saved where you choose, or a hash file beside each file) and checks files against a hash list: every file read one at a time, with match, differs or missing per file. Lists of other tools are read too (two-space and BSD `SHA256 (name) = ...` forms, and OpenSSL's `SHA3-256(name)= ...`). SHA-3 lists have their own extensions (`.sha3-256`, `.sha3-384`, `.sha3-512`), because SHA3-256 and SHA3-512 hashes are as long as SHA-256 and SHA-512 ones; a list whose name and lines do not say which (`checksums.txt`) is checked with both in the same read of each file. On the command line: `ltfs-gui-cli copy --hash-files list|each`, `ltfs-gui-cli hash create` and `ltfs-gui-cli hash check`.
- **Eject Tape** in the file manager's right-click menu: unmounts the tape (LTFS writes its index first) and ejects the cartridge, in a small window that shows each step and closes itself when done.
  - **Windows**: right-click the tape's drive letter in Explorer. The item appears on the drive letters of LTFS tapes only (those LTFS Manager or its agent mounted), including the agent's letter, and follows them as tapes are mounted and unmounted.
  - **macOS**: select the tape in Finder (on the desktop or under Locations), then right-click > **Services** > **Eject Tape**. macOS starts LTFS Manager if it is not running. The cartridge is not ejected on macOS yet (no drive commands there): press the drive's eject button after the unmount.
  - **Linux**: Files (Nautilus) shows it on the tape itself when `nautilus-python` is installed, else under **Scripts**; Dolphin, Nemo and Thunar show it on folders (they cannot tell a tape from a folder; on a folder that is not on a tape LTFS Manager says so); Caja under **Scripts**. Written for the file managers present.
  - Settings > **Right-click menu** turns it off and on (Windows and Linux); `ltfs-gui-cli shell-menu install|remove` does the same, and the Windows setup program adds it and its uninstaller removes it. It runs `ltfs-gui --eject-tape PATH`.
- **Encryption**: LTO hardware encryption (AES-256-GCM): what the drive supports, the current modes, and whether the block at the tape position is encrypted; set the writing and reading modes and the key (generate, load, save; hex or the LTFS base64 form), a key identifier, and clear the key. Shows the matching LTFS mount options.
- **Compression**: shows and sets the drive's hardware compression (on or off; LTO has no compression levels).
- **Format & Check**: `mkltfs` (tape serial, volume name, block size, compression), unformat, and `ltfsck` check, deep recovery, rollback points and rollback.
- **Status**: app, OS, LTFS core and drive summary.
- **Diagnostics**: drive and tape status, position, hardware and firmware information, log pages, error counters, TapeAlert, cleaning status, seek test, load/unload test, and a read/write test that refuses to overwrite a cartridge holding data unless you type ERASE. Results can be saved or exported as HTML.
- **MAM**: reads any cartridge-memory attribute (device, medium and host groups, per partition); writes host attributes (08xxh) with read-back; summary, full dump, space usage and validation.
- **Settings**: System, Light or Dark theme; a different LTFS core folder; status-bar polling; Eject Tape in the right-click menu; updates; on Windows also Administrator rights and the Explorer agent.
- **Log**: everything the app did, also kept in a log file.

The drive chosen at the top of the window is used by every tab. The status bar at the bottom starts with a drive light and the drive's generation ("LTO-5 Drive Connected"):

- **Green**: the drive is connected and can be used, or LTFS has its tape mounted.
- **Amber**: the drive is connected but cannot be used from here; the text beside it says why (other tape software has it, no driver, no Administrator rights).
- **Grey**: no tape drive was found.

The light flickers while the drive works. For a mounted tape that is any program's reading or writing (Explorer, a backup tool, LTFS Manager's own copies) on Windows and Linux, counted from the commands LTFS sends the drive; on macOS only LTFS Manager's own copy and hash jobs are seen. Listing folders does not move the tape and does not flicker the light. Beside the light is the loaded cartridge (generation, barcode, volume name), checked every 5 seconds while the drive is idle, or where its tape is mounted. The right end of the bar shows the version of LTFS Manager.

## Permissions

- **Linux**: your user needs read/write access to `/dev/sg*` for the drive. On most distributions that is the `tape` group: `sudo usermod -aG tape $USER`, then log out and in. Where the drive's `/dev/sg*` node belongs to another group, or does not exist because the `sg` module is not loaded, the app says so; `packaging/linux` has a udev rule and a modules-load file for both ([details](docs/PLATFORMS.md)).
- **Windows**: drive commands, and drive letters that Explorer can see, need Administrator rights, so LTFS Manager asks for them when it starts (Settings can turn that off; **Restart as Administrator** in the toolbar gets them later). A drive in use by another program (for example the HPE StoreOpen LTFS service) cannot be opened until that program releases it. A drive that LTFS itself has mounted is shown as "Mounted by LTFS at T:"; its drive tools are available again after unmounting.

## Windows: LTFS core and WinFsp

The Windows packages carry this repository's LTFS core (`ltfs.exe`, `mkltfs.exe`, `ltfsck.exe`, plugins, message files and `ltfs.conf`) in `ltfs\bin`. `ltfs.exe` mounts a tape as a drive letter through WinFsp:

> WinFsp - Windows File System Proxy, Copyright (C) Bill Zissimopoulos. https://github.com/winfsp/winfsp

The installer installs WinFsp when it is missing (the WinFsp installer is also in `redist\` of the portable zip). WinFsp is used under its FLOSS licence exception; its licence is in `licenses\winfsp`.

On Windows, `ltfs.exe` labels the drive letter with the tape's volume name, reports the file system as LTFS, and gives the files to the account that mounted the tape. Unmount by stopping `ltfs.exe` with Ctrl+C (the app does this for tapes it mounted); LTFS writes the index before it exits.

- **Mounts stay when the window closes.** LTFS Manager starts `ltfs.exe` in the background (log in the app's data folder) and finds its mounts again at the next start; unmount them on the Mount/Unmount tab. `ltfs-gui-cli mount T: --background` does the same, and `ltfs-gui-cli unmount T:` unmounts.
- **Drive letter T:** is the default. LTFS Manager runs as Administrator (tape drives need it) and mounts with a global drive letter (`\\.\T:`), so Explorer sees it.
- **"Unsupported Cartridge" in Explorer:** HPE StoreOpen registers its own label and icon for its drive letter (registry `HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\Explorer\DriveIcons\<letter>`), and Explorer shows that instead of the tape's name. The Mount tab says so when the chosen letter has such an entry and offers **Use LTFS Manager's Icon and the Tape's Name**; the other program's entry is saved first and `ltfs-gui-cli drive-icon T: --restore` puts it back.
- **Explorer agent** (Settings, or the setup program's option): a small tray program that keeps the tape drive's letter in Explorer at all times with its state as label and icon badge (no cartridge, not LTFS, mounted, read-only, busy), and mounts an LTFS cartridge when it is loaded, with the options of the last mount. It starts at logon, so a tape that was mounted before a restart is mounted again. `ltfs-gui-cli agent` controls it.
- **Read-only mounts** are enforced by LTFS itself on Windows (WinFsp has no read-only option): writes are refused and nothing is written to tape.
- **Browsing does not move the tape.** Files on a mounted tape carry Windows' *offline* attribute, shown as a small x on the icon. Explorer then does not read file contents for thumbnails, icons or the properties behind columns and tooltips while you look through folders; without it every such read is a seek to that file, which costs minutes per folder, wears tape and drive, and stalls Explorer. A file is read when it is opened or copied, as before. `-o nooffline_attr` (Mount tab > Advanced options) turns this off.

## Command line: ltfs-gui-cli

Every function of the app is also a command of `ltfs-gui-cli`, a console program built from the same core, for scripts, SSH sessions and machines without a desktop. `ltfs-gui-cli --help` lists everything:

| Area | Commands |
|---|---|
| Drives | `list`, `info`, `status`, `tape`, `position`, `hardware`, `firmware`, `logpages [--page HEX]`, `errors`, `cleaning`, `load`, `eject`, `rewind`, `retension`, `reset --yes`, `compression [on\|off]` |
| Cartridge memory | `mam read [ID ...]`, `mam write ID VALUE [--hex\|--decimal] --yes`, `mam summary`, `mam dump`, `mam space`, `mam validate`, `mam attrs` |
| Tests | `test seek`, `test load-unload --yes`, `test readwrite --yes [--yes-erase]`, `test full [--yes]` |
| LTFS volumes | `tools`, `mounts`, `mount MOUNTPOINT [--ro] [--sync TYPE] [--eject] [-o OPTS]`, `unmount MOUNTPOINT`, `format --yes [--serial ABC123] [--name NAME] [--block-size N] [--no-compression] [--force]`, `unformat --yes`, `check [--deep] [--salvage]`, `rollback-points`, `rollback GEN [--erase-history --yes]` |
| Files | `copy SOURCE... FOLDER [--no-verify] [--overwrite newer\|skip\|all] [--hash-files list\|each] [--hash sha3-256\|sha3-384\|sha3-512\|sha256\|sha512\|sha1\|md5]` (default sha3-256), `hash create SOURCE... (--list FILE \| --each) [--hash ALG] [--base DIR]`, `hash check LISTFILE [--base DIR]` |
| Encryption | `encryption [status]`, `encryption set (--key K \| --key-file F) [--dki ID] [--write on\|off] [--read mixed\|decrypt\|raw\|off] --yes`, `encryption off --yes`, `encryption new-key` |
| File manager | `shell-menu [status\|install\|remove]`: "Eject Tape" in the right-click menu (Windows, Linux) |
| Windows | `driver`, `driver install --yes`, `agent [status\|mount\|unmount\|eject\|auto on\|off\|install\|uninstall\|start\|stop]`, `drive-icon [LETTER] [--restore]`, `mount T: --background` |
| Updates | `update [check] [--pre]`, `update download [--dir DIR] [--kind installer\|portable\|appimage\|mac]`, `update install` |
| Other | `self-test`, `help`, `version` |

- `-d, --drive` picks the drive: an index from `list`, a device path (`/dev/sg3`, `\\.\Tape0`), the LTFS device name or the drive serial. It is required when more than one drive is attached.
- Anything that changes the cartridge or the drive needs `--yes`. `test readwrite` on a cartridge that holds data also needs `--yes-erase`.
- Drive commands refuse to run while LTFS has the drive mounted.
- Exit codes: 0 done, 1 failed, 2 usage error, 3 drive not found.

```
ltfs-gui-cli list
ltfs-gui-cli -d 0 mam read 0806 0803
ltfs-gui-cli -d /dev/sg3 format --serial ABC123 --name "Archive 3" --yes
ltfs-gui-cli -d HU1234ABCD logpages --page 2E
```

## Updates

LTFS Manager's releases are the tags `gui-v<version>` of this repository (the other tags, `v2.4...`, are the LTFS core's). Nothing is checked unless you ask: **Settings > Updates > Check for Updates**, the optional check at start (off by default, at most once a day), or `ltfs-gui-cli update check`. A check is one anonymous request to api.github.com for the list of releases; it carries the program's version and nothing about the computer or its tapes.

**Download and Install** fetches the package that matches how this copy was installed and uses it only if its SHA-256 equals the one GitHub publishes for the file (or, failing that, the release's `SHA256SUMS` file). That catches damaged and incomplete downloads; it is not a signature.

| This copy | What an update does |
|---|---|
| Windows, setup program | Downloads the new setup program and starts it; LTFS Manager closes. Refused while a tape is mounted, because `ltfs.exe` runs from the folder being replaced. Settings and the Explorer agent choice are kept. |
| Windows, portable folder | Downloads the zip and unpacks it into a new folder next to the running one, which is not changed. The Explorer agent, if it runs from this folder, is pointed at the new one. |
| Linux AppImage | Saves the new AppImage next to the running one and makes it executable. |
| macOS app | Downloads the new disk image and opens it: quit LTFS Manager and drag the new one to Applications. |
| .deb, own build | Says that a newer version exists and opens the release page. |

## GUI options and testing

```
ltfs-gui [--drive DRIVE] [--tab NAME]  # open with a drive selected and/or on a tab (e.g. --tab mam)
ltfs-gui --gui-test [--drive DRIVE] [--out file]
ltfs-gui --self-test [--out file]      # platform support, drives and LTFS tools found
ltfs-gui --screenshots <dir>           # PNG of every tab in light and dark
```

`--gui-test` loads the real window and works it in-process, then prints PASS, FAIL or SKIP per check and exits with 1 if anything failed. It checks:

- every tab and sub-tab exists, and every button is connected to an action;
- every tab label is drawn in full, measured in pixels;
- both themes apply, and every tab renders;
- the Status and Log tabs work, and saving and HTML/text export write correct files;
- the Mount and Format buttons match the LTFS programs found.

With a drive attached it also clicks every read-only drive function (Drive Info, all diagnostics, compression read and the MAM reads) and checks that each one answers. Functions that move or write the tape are only checked for being connected. The test keeps its settings in a temporary folder, so your theme and paths are not touched. If the label check fails, set `LTFS_GUI_TEST_IMAGES=<dir>` to save the tab-bar images it measured.

`ctest` runs the core unit tests, the CLI checks and the GUI test; CI runs them on Windows, on macOS (Intel and Apple Silicon) and on Linux with the distribution's own Qt (Ubuntu, Debian, Fedora, openSUSE Tumbleweed, Arch), where it also builds the LTFS core.

The updater can be tried without publishing anything: set `LTFS_GUI_UPDATE_FEED` to a file or address that holds a release list in GitHub's format (`GET /repos/.../releases`), and the check, download, verification and install read from there. The unit tests do this with `file:` addresses.

## Building

Requires CMake 3.21+, a C++20 compiler and Qt 6.4 or newer (Core, Gui, Widgets, Concurrent, Network, Test).

```
cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/gui
QT_QPA_PLATFORM=offscreen ctest --test-dir build/gui --output-on-failure
```

This builds `ltfs-gui` (the app), `ltfs-gui-cli` (the command line) and `ltfs-gui-tests` (core unit tests).

- **Linux**: `packaging/linux/install-build-deps.sh` installs the build packages on Debian/Ubuntu, Fedora, openSUSE and Arch (`--core` adds what the LTFS core needs). The distribution's own Qt is enough from Ubuntu 24.04 and Debian 12 on. For a package, `-DLTFS_GUI_INSTALL_SYSTEM_FILES=ON` also installs the udev rule and the `sg` module file from `packaging/linux`. See [docs/PLATFORMS.md](docs/PLATFORMS.md).
- **Windows**: build in an MSYS2 UCRT64 shell (`mingw-w64-ucrt-x86_64-qt6-base`, `cmake`, `ninja`). `packaging/windows/build-windows.sh` makes the portable zip and the installer; it builds the LTFS core with `packaging/windows/build-core.sh`, which also needs WinFsp with its developer files and the UCRT64 packages `autotools`, `libtool`, `pkgconf`, `icu` and `libxml2`.
- **macOS**: `brew install qtbase ninja`, then add `-DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"`.

The LTFS core (`ltfs`, `mkltfs`, `ltfsck`) builds with autotools as described in [README.md](README.md).

## Quantum LTO-5

On Quantum drives, Format uses a 64 KiB block size when Block size is left on Automatic. See [QUANTUM_LTO5_COMPATIBILITY.md](QUANTUM_LTO5_COMPATIBILITY.md).
