# LTFS Manager (Qt6)

A desktop app for LTO tape drives and LTFS volumes: find drives, mount and format LTFS tapes, read and write cartridge memory (MAM), and run drive diagnostics. It is written in C++ with Qt6 and replaces the earlier Python/tkinter GUI (`ltfs_gui.py`, removed). Screenshots of the old GUI are kept in [docs/legacy-tkinter](docs/legacy-tkinter/README.md).

The app talks to drives directly with SCSI commands (pass-through), so it needs no `mt`, `sg3-utils`, `lsscsi` or `tapeinfo`. Mounting, formatting and checking run this repository's own `ltfs`, `mkltfs` and `ltfsck`.

## Platform status

| | Linux | Windows | macOS |
|---|---|---|---|
| Find drives | sysfs (`st` and `sg`) | tape class driver (`\\.\TapeN`) and SCSI adapters | not yet |
| Drive tools (info, status, MAM, compression, diagnostics) | SG_IO on `/dev/sgN` | `IOCTL_SCSI_PASS_THROUGH_DIRECT` | not yet (IOKit planned) |
| Mount, format, check (LTFS core) | yes (FUSE) | in development (WinFsp port of the LTFS core) | needs macFUSE; packaging in progress |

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

## Command line

```
ltfs-gui --self-test [--out file]   # platform support, drives and LTFS tools found, then exit
ltfs-gui --screenshots <dir>        # PNG of every tab in light and dark, then exit
ltfs-gui --version
```

## Building

Requires CMake 3.21+ and Qt 6.5+ (Core, Gui, Widgets, Concurrent, Test).

```
cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/gui
./build/gui/ltfs-gui-tests        # core unit tests
```

- **Windows**: build in an MSYS2 UCRT64 shell (`mingw-w64-ucrt-x86_64-qt6-base`, `cmake`, `ninja`). `packaging/windows/build-windows.sh` makes the portable zip and the installer.
- **macOS**: `brew install qtbase ninja`, then add `-DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"`.

The LTFS core (`ltfs`, `mkltfs`, `ltfsck`) builds with autotools as described in [README.md](README.md).

## Quantum LTO-5

On Quantum drives, Format uses a 64 KiB block size when Block size is left on Automatic. See [QUANTUM_LTO5_COMPATIBILITY.md](QUANTUM_LTO5_COMPATIBILITY.md).
