# LTFS Manager (Qt6)

A desktop app for LTO tape drives and LTFS volumes: find drives, mount and format LTFS tapes, read and write cartridge memory (MAM), and run drive diagnostics. It is written in C++ with Qt6 and replaces the earlier Python/tkinter GUI (`ltfs_gui.py`, removed). Screenshots of the old GUI are kept in [docs/legacy-tkinter](docs/legacy-tkinter/README.md).

The app talks to drives directly with SCSI commands (pass-through), so it needs no `mt`, `sg3-utils`, `lsscsi` or `tapeinfo`. Mounting, formatting and checking run this repository's own `ltfs`, `mkltfs` and `ltfsck`.

## Platform status

| | Linux | Windows | macOS |
|---|---|---|---|
| Find drives | sysfs (`st` and `sg`) | tape class driver (`\\.\TapeN`) and SCSI adapters | not yet |
| Drive tools (info, status, MAM, compression, diagnostics) | SG_IO on `/dev/sgN` | `IOCTL_SCSI_PASS_THROUGH_DIRECT` | not yet (IOKit planned) |
| Mount, format, check (LTFS core) | yes (FUSE) | LTFS core ported (WinFsp, drive letters); works with a simulated tape, tape drives need the Windows SCSI backend (in development) | needs macFUSE; packaging in progress |

## Tabs

- **Tape Drives**: every tape drive with generation, serial, firmware and device paths. Drive Info, Load, Eject and Rewind.
- **Mount/Unmount**: mounts a cartridge with `ltfs` (Linux: a folder under `~/LTFS`; Windows: a drive letter). It also sets when the index is written, read-only and eject-on-unmount. After an unmount the app waits for LTFS to finish writing the index before the drive can be used again.
- **Compression**: shows and sets the drive's hardware compression (on or off; LTO has no compression levels).
- **Format & Check**: `mkltfs` (tape serial, volume name, block size, compression), unformat, and `ltfsck` check, deep recovery, rollback points and rollback.
- **Status**: app, OS, LTFS core and drive summary.
- **Diagnostics**: drive and tape status, position, hardware and firmware information, log pages, error counters, TapeAlert, cleaning status, seek test, load/unload test, and a read/write test that refuses to overwrite a cartridge holding data unless you type ERASE. Results can be saved or exported as HTML.
- **MAM**: reads any cartridge-memory attribute (device, medium and host groups, per partition); writes host attributes (08xxh) with read-back; summary, full dump, space usage and validation.
- **Settings**: System, Light or Dark theme; a different LTFS core folder; status-bar polling.
- **Log**: everything the app did, also kept in a log file.

The drive chosen at the top of the window is used by every tab. The status bar shows the loaded cartridge (generation, barcode, volume name), checked every 5 seconds while the drive is idle.

## Permissions

- **Linux**: your user needs read/write access to `/dev/sg*` for the drive. On most distributions that is the `tape` group: `sudo usermod -aG tape $USER`, then log out and in.
- **Windows**: direct drive commands need Administrator rights. Use **Restart as Administrator** in the toolbar. A drive in use by another program (for example the HPE StoreOpen LTFS service) cannot be opened until that program releases it.

## Windows: LTFS core and WinFsp

The Windows packages carry this repository's LTFS core (`ltfs.exe`, `mkltfs.exe`, `ltfsck.exe`, plugins, message files and `ltfs.conf`) in `ltfs\bin`. `ltfs.exe` mounts a tape as a drive letter through WinFsp:

> WinFsp - Windows File System Proxy, Copyright (C) Bill Zissimopoulos. https://github.com/winfsp/winfsp

The installer installs WinFsp when it is missing (the WinFsp installer is also in `redist\` of the portable zip). WinFsp is used under its FLOSS licence exception; its licence is in `licenses\winfsp`.

On Windows, `ltfs.exe` labels the drive letter with the tape's volume name, reports the file system as LTFS, and gives the files to the account that mounted the tape. Unmount by stopping `ltfs.exe` with Ctrl+C (the app does this for tapes it mounted); LTFS writes the index before it exits.

## Command line: ltfs-gui-cli

Every function of the app is also a command of `ltfs-gui-cli`, a console program built from the same core, for scripts, SSH sessions and machines without a desktop. `ltfs-gui-cli --help` lists everything:

| Area | Commands |
|---|---|
| Drives | `list`, `info`, `status`, `tape`, `position`, `hardware`, `firmware`, `logpages [--page HEX]`, `errors`, `cleaning`, `load`, `eject`, `rewind`, `retension`, `reset --yes`, `compression [on\|off]` |
| Cartridge memory | `mam read [ID ...]`, `mam write ID VALUE [--hex\|--decimal] --yes`, `mam summary`, `mam dump`, `mam space`, `mam validate`, `mam attrs` |
| Tests | `test seek`, `test load-unload --yes`, `test readwrite --yes [--yes-erase]`, `test full [--yes]` |
| LTFS volumes | `tools`, `mounts`, `mount MOUNTPOINT [--ro] [--sync TYPE] [--eject] [-o OPTS]`, `unmount MOUNTPOINT`, `format --yes [--serial ABC123] [--name NAME] [--block-size N] [--no-compression] [--force]`, `unformat --yes`, `check [--deep] [--salvage]`, `rollback-points`, `rollback GEN [--erase-history --yes]` |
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

`ctest` runs the core unit tests, the CLI checks and the GUI test; CI runs them on Linux, Windows and macOS.

## Building

Requires CMake 3.21+ and Qt 6.5+ (Core, Gui, Widgets, Concurrent, Test).

```
cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/gui
QT_QPA_PLATFORM=offscreen ctest --test-dir build/gui --output-on-failure
```

This builds `ltfs-gui` (the app), `ltfs-gui-cli` (the command line) and `ltfs-gui-tests` (core unit tests).

- **Windows**: build in an MSYS2 UCRT64 shell (`mingw-w64-ucrt-x86_64-qt6-base`, `cmake`, `ninja`). `packaging/windows/build-windows.sh` makes the portable zip and the installer; it builds the LTFS core with `packaging/windows/build-core.sh`, which also needs WinFsp with its developer files and the UCRT64 packages `autotools`, `libtool`, `pkgconf`, `icu` and `libxml2`.
- **macOS**: `brew install qtbase ninja`, then add `-DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"`.

The LTFS core (`ltfs`, `mkltfs`, `ltfsck`) builds with autotools as described in [README.md](README.md).

## Quantum LTO-5

On Quantum drives, Format uses a 64 KiB block size when Block size is left on Automatic. See [QUANTUM_LTO5_COMPATIBILITY.md](QUANTUM_LTO5_COMPATIBILITY.md).
