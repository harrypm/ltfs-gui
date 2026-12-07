# ltfs-gui Qt6 port + Windows interaction mode: prompt log

Started 2026-12-06. Prompt log for the Qt6 port (input, decisions, findings, commands, what was and was not verified).

## Input

> I want to port https://github.com/harrypm/ltfs-gui to QT6, and begin implimenting a proper full Windows interaction mode

> I think its already cloned to my local unraid

## Repo state (verified)

- Working clone: a fresh clone from GitHub (2026-12-06), branch `master` at `2f54455`.
- The home server's copy is the bare Forgejo CI mirror, master at `2f54455` (same as GitHub). No working copy there.
- `harrypm/ltfs-manager` (GitHub + Forgejo mirror) holds only "Initial commit" (2025-06-15). Not the base.
- Fork of LinearTapeFileSystem/ltfs. Branch `origin/v2.4.8-windows-support` = upstream "Windows support (#520)": MSVC portability macros only (`src/libltfs/arch/ltfs_arch_ops.h`). No Windows tape driver, no WinFsp/Dokan layer.
- Repo rules: `CLAUDE.md` -> `@AGENTS.md` (upstream IBM rules: no direct commits to branches, must compile, message-number rules).

## Current GUI (verified)

- `ltfs_gui.py`: 5939 lines, tkinter, classes `LTFSManager` (backend, shells out) and `LTFSGui` (UI).
- Tabs: Drives, Mount/Unmount, Compression, Format, Status, Diagnostics, MAM (read/write/info), Log, Theme (incl. colour picker, dropper, widget colour inspector).
- Linux-only tools: `lsscsi`, `/sys/class/scsi_tape`, `mt`, `sg_inq`, `sg_vpd`, `sg_logs`, `sg_read_attr`, `sg_write_attr`, `tapeinfo`, `ltfs`, `mkltfs`, `fusermount`, `xdg-open`.
- No `sys.platform`/`os.name` branches at all. `.github/workflows/windows-exe.yml` only PyInstaller-wraps the Linux app.

## Windows facts on this PC (verified 2026-12-06)

- PnP: `HP Ultrium 5-SCSI` and `QUANTUM ULTRIUM 5` SCSI Sequential Devices (same SCSI addr `7&31487170&0&000500`), both status Unknown = not connected/powered now. `Win32_TapeDrive` empty for the same reason.
- HPE StoreOpen Software 3.5.0 at `C:\Program Files\HPE\LTFS\` (Windows build of the LTFS core: `libltfs.dll`, `bin_ltfs/mkltfs/ltfsck.dll`, `FUSE4Win.dll`, `umfsdk.sys`, `libdriver-ltotape-win.dll`).
  - GUI tools: LTFSConfigurator (drive-letter mapping service), Format/Unformat/Check wizards, CartridgeBrowser.
  - Documented CLIs: `ltfsattr` (xattrs), `ltfscopy`, `ltfslibutil`, `ltfslock`. No documented CLI for format/mount (README.windows).
- HPE Library and Tape Tools 6.4.8 installed.

## Commands run

- `gh repo view harrypm/ltfs-gui`, `git clone` to `C:\Users\Harry\ltfs-gui`
- Searched the home server's shares (over SSH, `find ... -iname "*ltfs*"`): only the Forgejo mirror.
- `git log/diff` of `origin/v2.4.8-windows-support`
- PowerShell: `Get-PnpDevice`, `Win32_TapeDrive`, uninstall registry keys, listing `C:\Program Files\HPE\LTFS`

## Further input (mid-task)

> We need a .deb .appimage, a portable and installer windows and a .app macos release also to keep it clean and unifyed 100% self contained

> Also core thing, make an full array of screenshots of the old version

## Decisions (harrypm, 2026-12-06)

- C++ Qt6 (not PySide6).
- Windows: native layer (tape API + SCSI pass-through) AND this repo's own LTFS core built for Windows (WinFsp + new Windows tape driver). Not a StoreOpen hand-off.
- Replace tkinter now (on branch `qt6-port`).
- Themes: System/Light/Dark only.

Choices I made (open to veto):
- One drive selector at the top of the window for every tab (legacy had a combo per tab).
- Compression = honest on/off (legacy offered 5 "modes" that all sent `mt compression 1/0`).
- Format: tape serial must be exactly 6 x A-Z/0-9 (the libltfs `ltfs_set_barcode()` rule); passed as `mkltfs -s`, which also writes MAM 0806h. Legacy did a separate, malformed MAM write.
- Read/Write test refuses to overwrite a cartridge with data unless "ERASE" is typed (legacy dd'd to /dev/st0 = start of tape, destroying LTFS).
- Default Linux mount point `~/LTFS/<label>` (no root, shows in file managers); legacy used sudo + /media.

## Legacy screenshots (done)

- `docs/legacy-tkinter/`: harness `capture_legacy_screenshots.py`, README index, 200 PNGs (17 views x 5 themes x Linux/Windows + natural size).
- Linux in ubuntu:24.04 container on Unraid (Xvfb, gsettings present); Windows via PrintWindow.
- Legacy bugs found: System theme KeyError 'tab_active' when gsettings exists; 800x600 cuts content off; clipped tab labels on Linux; permission dialog bullet formatting; emoji tofu; fake compression modes; MAM CDBs malformed (10-byte READ ATTRIBUTE, no WRITE ATTRIBUTE headers); writable list included device/medium attributes.

## Qt6 app (gui/)

- core/: Cdb, ScsiTypes (sense), ScsiParsers, LogPages (+TapeAlert), Mam (table/encode/coherency), TapeDrive, Diagnostics, LtfsTools, DriveInfo, Platform; ScsiDevice{Win,Linux,Unsupported}, DriveEnumerator{Win,Linux,Unsupported}.
- Formats cross-checked against libltfs source: READ/WRITE ATTRIBUTE layout (sg_tape.c), compression MODE SELECT bytes (sg_set_compression), MAM padding (tape.c parse_vol / TEXT NUL), coherency layout (tape_get_cart_coherency), READ POSITION long form.
- app/: MainWindow + 9 tabs, JobRunner (worker threads, per-drive lock, refuses mounted drives), AppLog (file + view), Theme (Fusion + proxy style for dark indicators).
- CLI: `--self-test [--out f]`, `--screenshots dir`, `--version`.

## Verified

- Windows (UCRT64, Qt 6.12, GCC 16.2): builds clean with -Wall -Wextra; 14/14 unit tests; self-test (no drives: both offline; not elevated); 22 offscreen screenshots.
- Linux (debian:trixie container, Qt 6.8.2): builds clean; 14/14 tests; self-test; 22 screenshots.
- Windows packages: dist/ltfs-gui-0.1.0-windows-x64-portable.zip (35.8 MB) and -setup.exe (25.4 MB, NSIS). Packaged exe self-tests from a clean Windows PATH (all DLLs bundled). Installer itself not run yet.
- Fixed on the way: --self-test now runs on QCoreApplication (the package has no offscreen plugin; Qt's "no platform plugin" box hung the first packaging run); packaging uses /usr/bin/timeout (plain `timeout` = Windows timeout.exe under a clean PATH); NSIS install folder always ends in "\LTFS Manager" before any RMDir /r.
- NOT verified: any real drive I/O (drives offline), Linux mount/format with real ltfs, Windows mount (no Windows core yet), macOS build, the CI workflow (not pushed).

## Follow-up 2026-12-06 evening

> build locally I want to see the new GUI / fix tab text spacing (i.g g / y are clipped on top buttons)

- Reproduced with the real Windows platform (offscreen renders hid it): descenders of g in Diagnostics/Settings/Log cut off, Segoe UI at 96 DPI. Fusion draws unselected tabs lower.
- Fix: ThemeStyle::sizeFromContents(CT_TabBarTab) adds fontMetrics.descent()+2 to the tab height (gui/src/app/Theme.cpp). Verified by zooming the tab bar, light and dark.
- Closed the running instance, copied the new exe into dist/ltfs-gui-0.1.0-windows-x64/ (same DLL set) and launched it. The portable zip and setup.exe in dist/ still hold the previous exe until packaging is re-run.

## Follow-up: merge, CLI, GUI test (2026-12-06 evening)

> Much cleaner, commit and push
> merge it into my main, add CLI --> GUI load function testing and clear full CLI

- Pushed qt6-port (f61bc22, 397d46a, 13c655c), then fast-forwarded master to 13c655c and pushed. GitHub CI on master: all green, including the first macOS build (gui-linux 124 s, gui-windows 198 s, gui-macos 38 s, ltfs-build x2) and the 7 legacy core build workflows.
- New work on branch `cli-gui-test`:
  - `ltfs-gui-cli` (gui/src/cli/main.cpp): console program, every GUI function as a command, grouped `--help`, `-d` drive resolver (index / path / LTFS devname / serial; required when several drives), `--yes` gates, `--yes-erase` for readwrite on a cartridge with data, refuses mounted drives, exit codes 0/1/2/3.
  - `ltfs-gui --gui-test` (gui/src/app/GuiTest.cpp): loads the window, checks tabs/sub-tabs, every button connected, tab labels drawn in full (pixel ink-height check), themes + rendering, drive scan, Status/Log, file save + report export, Mount/Format state vs LTFS tools; with a drive clicks 15 read-only drive functions. Modal-dialog watchdog. Settings isolated in a temp INI.
  - `ltfs-gui --drive X --tab NAME` opens the GUI on a drive/tab. The GUI exe attaches to the parent console only when stdout is not redirected.
  - Core: SelfTest.cpp (shared self-test report + resolveDrive). Widgets: dialog-free writeTextFile/writeReportFile.
  - CTest: core-unit-tests, cli-help, cli-self-test, cli-usage-error (WILL_FAIL), gui-test (offscreen). CI uses ctest on all 3 OSes. Windows packaging ships ltfs-gui-cli.exe and self-tests both from a clean PATH.
- Verifying the label check: a geometric check, then a 1 px-tolerant pixel check, both PASSED WITHOUT the fix (false negatives). Measured: without the fix, labels with descenders are 11 of 12 px (one row clipped). The exact pixel check FAILS without the fix (names Tape Drives, Compression, Diagnostics, Settings, Log) and PASSES with it, on the Windows platform and offscreen.
- Linux (debian:trixie, DejaVu, offscreen) first gave a false FAIL: 'Log' 10 of 12 px. The tab-bar image (LTFS_GUI_TEST_IMAGES) showed "Log" drawn in full; the thin "L" stem was antialiased to gray 108, above the ink cutoff of 100. Cutoff raised to 160 (frame lines ~191, background 226-243). Re-verified: Windows without the fix FAILS (5 labels named), with the fix PASSES (windows + offscreen), Linux PASSES (Log 12/12), ctest 5/5 on both.
- Linux CLI smoke: list 0, info 3 (no drive), mam attrs 0, tools 1 (no ltfs), format without --yes 2, unknown option 2.
- Linux build image with Qt deps baked in: local/ltfs-gui-build:trixie on the home server (fast reruns).
- Windows packages rebuilt with ltfs-gui-cli.exe (ctest 5/5, both exes self-test from a clean PATH); built just before the ink-cutoff change, which only affects --gui-test.
- Build note: this PC hit "cc1plus: out of memory" with full-parallel ninja (only ~3.8 GB commit free); `ninja -j4` works.

## Commands run (later)

- Builds: `MSYSTEM=UCRT64 bash -lc "bash scratchpad/build-ucrt64.sh <dir>"`; tests `ltfs-gui-tests.exe -o file,txt` (stdout is not visible from this shell).
- Linux: `docker run --rm -v <work dir>:/work debian:trixie bash /work/linux-build.sh` on the home server (installs Qt 6.8, builds, runs tests, self-test, screenshots).
- Packaging: `packaging/windows/build-windows.sh <build-dir>` (UCRT64) -> dist/*.zip, dist/*-setup.exe.

## Windows LTFS core (branch windows-core)

> ltfs.exe not found in the gui
> (WinFsp: yes, install it) (core base: merge upstream main) (cli-gui-test: commit, merge to master, push)
> What is upstream in this context? my repo shoud be core indepdent making use of upstream but more evolved
> (layout: keep the current fork layout)

- Committed cli-gui-test (ae7ee07, bf9a29e), fast-forwarded master to bf9a29e, pushed master and the branch.
- WinFsp 2.2 (winfsp-2.2.26323.msi from github.com/winfsp/winfsp, Authenticode valid, Navimatics LLC, SHA-256 36CE01F9...) installed with ADDLOCAL=ALL: headers in inc/fuse, fuse.pc, winfsp-x64.lib; WinFsp.Launcher running.
- Upstream facts: LinearTapeFileSystem/ltfs `main` is the released line (all releases up to v2.4.9.1-10524, 2026-11-11; IBM's MSVC arch_* portability; CMake build; no Windows tape driver or FUSE layer). `master` (= this fork's core) is the unreleased 2.5 dev line (incremental index, index mount mode, low-level index tool) and is NOT a subset of main. A blanket merge of main gave 62 files / ~190 hunks (141 non-trivial, mostly open->arch_open churn vs incremental-index code). Not done: the fork keeps its master core; upstream fixes get pulled selectively.
- Port plan: MinGW UCRT64 + small shim layer for missing POSIX headers + a mingw host case in configure.ac; Phase 1 core + mkltfs/ltfsck on the file tape backend, Phase 2 ltfs.exe via WinFsp, Phase 3 Windows SCSI tape backend, Phase 4 packaging.

### Windows core: status 2026-12-06 late evening (uncommitted, branch windows-core)

Built under MSYS2 UCRT64 with `./autogen.sh && ./configure --disable-snmp && make install`, staged as one folder (programs, libltfs-0.dll, plugins/, messages/*.dat, ltfs.conf, UCRT64 DLLs) and run with PATH reduced to System32 to prove it is self-contained.

Verified on a simulated tape (file backend, `-o devname=<folder>`), WinFsp 2.2, drive letter X::
- mkltfs formats, ltfsck checks ("Volume is consistent"), ltfs.exe mounts in ~0.3 s.
- Volume shows label = LTFS volume name, file system "LTFS", real size/free space; files owned by the mounting account.
- Write 64 MiB + text file + nested folders, SHA-256 match on the mounted copy; Ctrl+C unmount writes the index to both partitions; ltfsck consistent; remount, SHA-256 still matches. Probe writes of 100 KiB, 1 MiB and 3 MiB chunks read back byte-exact.

Bugs found and fixed on the way:
- `ltfs.exe` crashed (0xC0000005) right after mount, only without a debugger. Event log fault offset -> addr2line -> `ltfs_fuse_releasedir`. Cause: `FILEHANDLE_TO_STRUCT` picked 32-bit handles because `__WORDSIZE`/64-bit `long` is false on 64-bit Windows (LLP64): every handle pointer above 4 GB was cut. Fixed with `uintptr_t` casts (upstream main still has the bug).
- Every second 512 KiB of a 1 MiB write was lost with the unified I/O scheduler. `_unified_insert_new_request` returned `count` instead of the bytes it copied (one block). Linux FUSE never sends writes larger than a block, WinFsp passes 1 MiB writes through. Same fix as upstream release v2.4.9.0 (efc9e3a).
- statfs and the I/O-scheduler/statfs setup in `ltfs_fuse_mount` were compiled out for the old FUSE4Win port; enabled for WinFsp.
- Relative plugin paths in ltfs.conf were checked against the current directory (LTFS11277W when run from elsewhere); now resolved against the libltfs folder.
- `readlink` on a non-symlink crashed (strlen(NULL)); now returns an error.
- WinFsp options added by ltfs.exe on Windows unless the user gives them: `volname=<LTFS volume name>`, `ExactFileSystemName=LTFS`, `uid=-1`, `gid=-1`.
- The Windows layer reports unhandled exceptions (code, address, module+offset stack) on stderr.

GUI/CLI: ltfsck/mkltfs exit codes are PROG_* bit flags; 1 = treat as success (ltfsck returns it for a consistent volume). New `interpretToolExit()` used by the Format tab and `ltfs-gui-cli`; unit test `toolExitCodes`. ctest 5/5 pass.

Still to do: Windows SCSI tape backend (real drives), bundling the core under `ltfs/bin` in the Windows packages (+ WinFsp), Linux build check of the configure.ac changes, mkltfs/ltfsck Ctrl+C on Windows (signal handlers are no-ops there).

### Windows packages with the core (uncommitted, branch windows-core)

- `packaging/windows/build-core.sh` (new): copies the core sources to a build folder, autotools build + install, stages `ltfs.exe mkltfs.exe ltfsck.exe ltfsindextool.exe libltfs-0.dll plugins\ messages\ ltfs.conf` + their UCRT64 DLLs, checks `--version` of each from a clean PATH. `packaging/windows/ltfs.conf` (new) is the Windows config (relative plugin paths, file backend default until the SCSI backend exists).
- `build-windows.sh` now builds the core (or takes `LTFS_WINDOWS_CORE`), copies it to `ltfs\bin`, adds the WinFsp 2.2 MSI to `redist\` (pinned URL + SHA-256), collects licence files of every bundled MSYS2 package (`pacman -Qqo` per DLL) + WinFsp's into `licenses\`.
- `installer.nsi`: components page; "WinFsp" section installs the bundled MSI (`msiexec /passive`) only when WinFsp is missing; its description carries the WinFsp notice. Uninstall leaves WinFsp (shared).
- WinFsp's FLOSS exception requires the notice "WinFsp - Windows File System Proxy, Copyright (C) Bill Zissimopoulos" + repo link in the UI and user docs: Settings tab "About" box, README_LTFS_GUI.md, installer.
- ltfs.exe: message 14124E when WinFsp is missing (checked before the first fuse_* call); LANG set to en_US.UTF-8 by the Windows layer when unset (no 9015W on every run).
- GUI: Mount tab checks WinFsp (`platform::winFspInstallDir()`), self-test prints WinFsp state.
- Result: `dist/ltfs-gui-0.1.0-windows-x64-setup.exe` (28 MB) and `-portable.zip` (55 MB). Package self-test from a clean PATH finds ltfs/mkltfs/ltfsck in `ltfs\bin` and WinFsp. Mount cycle with the packaged core (format, 64 MiB write, unmount, ltfsck, remount, SHA-256): pass.

Linux check of the configure.ac changes: blocked. The home server's Docker image is full (50 GB, 100%), and the RockPro64 lacks libfuse/libxml2/libicu dev packages (needs sudo).
