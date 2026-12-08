# 2026-12-07 Windows tape drive setup (uncommitted, branch windows-core)

> Tape drive is connected but driver is not loading correctly and not presented in list
> It should run as admin by stock from the sounds of it, and add auto driver loading prompt also so it's intuative to setup a tape drive

Findings (verified with Get-PnpDevice / tape.inf):
- HP Ultrium 5-SCSI on a Dell PERC H200 (LSI SAS2) was a driverless devnode (compatible ID SCSI\RAW, Device Manager "Other devices"). Windows' inbox tape.inf (ltotape, "LTO Tape drive") lists HP Ultrium 1 and 3 and QUANTUM ULTRIUM 5, not HP Ultrium 5, so nothing matched.
- After the user picked "LTO Tape drive" in Device Manager: class TapeDrive, service ltotape, \.\Tape0. A non-administrator cannot open \.\Tape0 at all (even with access 0).
- "Restart as Administrator" from a development build failed with "Entry Point Not Found" (Qt DLLs came from a PATH that the elevated relaunch does not inherit). Packaged builds carry their DLLs.

Changes:
- Drive discovery step 3 (Plug and Play): driverless SCSI sequential devices are listed with the reason (reachable=false); JobRunner/CLI report that reason instead of "not found". \.\TapeN is named without opening when unambiguous.
- GUI asks for Administrator rights at start on Windows (setting "Ask for Administrator rights when LTFS Manager starts", default on; --no-elevate; never in --gui-test/--screenshots).
- Driver setup (core/DriverSetup): selects tape.inf's ltotape_Inst for the device (DI_ENUMSINGLEINF + DI_FLAGSEX_ALLOWEXCLUDEDDRVS, class set to Tape drives when the device has none) and installs it with DiInstallDevice. GUI: automatic prompt once per drive per session + "Install Driver" button on Tape Drives; not elevated -> offers restart as Administrator. CLI: `driver`, `driver install --yes`.
- Verified: `ltfs-gui-cli driver -d 0` finds "LTO Tape drive" (tape.inf) for the real drive; ctest 5/5. NOT verified: the install itself (needs Administrator and a driverless drive).

## Windows SCSI tape backend (libtape-sg.dll)

> (log) ltfs.exe -o devname=\.\Tape0 ... -> "Opening a device through generic file driver (\.Tape0)" ... LTFS10004E

- Cause 1: bundled ltfs.conf defaulted to the file (simulated tape) backend; no Windows tape backend existed.
- Cause 2: FUSE's -o parser drops single backslashes (\.\Tape0 -> \.Tape0).
- New `src/tape_drivers/windows/sg/`: builds the Linux sg backend sources (sg_tape.c, sg_scsi_tape.c, vendor files) for Windows with a force-included `sg_win.h` that routes open/close/fcntl/ioctl on tape devices to `sg_win.c` (CreateFile; SG_IO -> IOCTL_SCSI_PASS_THROUGH_DIRECT with aligned bounce buffer, ms->s timeouts, sense/status/resid mapping, Windows errors -> Linux host/driver codes; SG_GET_SCSI_ID via IOCTL_SCSI_GET_ADDRESS; reserved size = adapter max transfer). Device names: \.\TapeN, //./TapeN, TapeN, \.TapeN (FUSE-mangled), scsi:P:B:T:L, \?\ interface paths. Mount opens exclusively.
- sg_tape.c (mingw_PLATFORM only): device-name check instead of stat(), Windows device list (TapeN + unclaimed sequential devices on adapters), max block size capped by the adapter's transfer limit, message bundle loaded by name.
- packaging/windows/ltfs.conf: default tape backend sg; file backend via -o tape_backend=file.
- GUI/CLI mountArguments escapes '\' and ',' in devname (unit test added).
- Verified: core builds, libtape-sg.dll loads (`ltfs -o device_list` runs; empty when not elevated). File backend regression (format, 64 MiB, unmount, ltfsck -e file consistent, remount SHA-256): pass. NOT verified: any real-drive I/O (needs elevation; harrypm to test).

## First real-drive mount (harrypm's log) and fixes

- sg backend on \.\Tape0 worked: drive identified (HP Ultrium 5-SCSI, Z5AD), cartridge loaded, index parsing started; failed at a short index block: `LTFS30216W Length mismatch (Act = 524288, resid = 0, resid_sense = 206702)`.
- Cause: on CHECK CONDITION + ILI the Windows tape driver leaves DataTransferLength at the full request; Linux sg reports the residual. sg_win.c now takes the residual from the sense INFORMATION field (fixed-format sense, VALID + ILI); over-runs pass the negative value so sg_tape.c reports EDEV_OVERRUN. (Upstream has the same issue for USB/Thunderbolt SAS bridges: SUPPORT_BUGGY_IFS.)
- Packaged libtape-sg.dll replaced in place (GUI window left open: closing it was refused).

## Encryption tab

> Also I need an encryption tab for hardware encription control modes

- core: cdb::securityProtocolIn/Out; core/Encryption (SSC-4 protocol 20h: pages 0000h/0010h/0020h/0021h parsed; Set Data Encryption page built like LTFS sg_set_key: scope All I_T Nexus, plain key, DKi as descriptor 01h; keys hex or LTFS base64, DKi 3 chars + 18 hex; CSPRNG key generation; SHA-256 fingerprint; ltfs kmi options); diag::encryptionStatus / applyEncryption.
- GUI tab "Encryption": Read Status; writing on/off; reading mixed/decrypt/raw/off; algorithm (from capabilities); key (show/generate/load/save, file with key=, kmi_dk=, dki=); key identifier; scope; clear key on unload (CKOD); Apply (confirmation when turning encryption on); Turn Off (clear key); LTFS mount options with Copy. Keys never logged or stored in settings.
- CLI: `encryption [status] | set (--key|--key-file) [--dki] [--write] [--read] [--scope] [--algorithm] [--clear-on-unload] --yes | off --yes | new-key [--dki]`. Fixed --opt=value parsing to keep '=' in values (base64).
- Tests: encryptionPages, encryptionSetPage (bytes match LTFS's page); GUI test includes the tab and Encryption > Read Status. ctest 5/5. NOT verified against the drive yet (needs elevation).

## First successful real-drive mount, drive letter visibility

- harrypm: read-only mount of FA0002 succeeded ("Volume mounted successfully. FA0002 : Gen = 179", medium write protected -> read-only, WinFsp service started) -> the residual fix works on the HP over \.\Tape0. Explorer: "T:\ is unavailable".
- Cause (verified): the elevated ltfs.exe created T: in the elevated logon session only; Test-Path T:\ from a non-elevated process = False.
- WinFsp accepts \.\X: as a global mount point (Mount Manager): memfs and ltfs with \.\Q: from a non-elevated process fail with c0000022 (access denied), not "invalid mount point" -> needs Administrator, which the GUI has.
- GUI/CLI: MountOptions.globalDriveLetter (set when elevated on Windows) -> mount point passed as \.\T:. Default drive letter T: when free (harrypm). Mounted list shows the real device name. Failed Windows mount now shows a dialog (busy / c0000022 hints).
- ltfs.exe: exit code 1 when fuse_main fails (was 0).
- harrypm also hit LTFS30210I (16) = EBUSY on the first try: the drive was still open by another command.

## Real end-to-end check (packaged app, elevated, read-only), 2026-12-07 05:09

> do a real end to end check then update the tool

Package rebuilt first (ctest 5/5). Elevated script (UAC) using only dist/: ltfs-gui-cli list/info/encryption status, ltfs.exe -o devname=\\.\Tape0 -o ro \.\T:, browse/read, refused write, Ctrl+C unmount; a non-elevated session checked T: meanwhile.
- list/info: HP Ultrium 5-SCSI (LTO-5) S/N HU1235PYMT, \.\Tape0, 0:0:4:0, FW Z5AD; cartridge FA0002 'LTO5_FA0002' write protected.
- encryption status: Algorithm 1 AES-256-GCM 256-bit, encrypt/decrypt capable; encryption off, decryption off; host may change settings.
- mount: T: in 24 s; volume 'LTO5_FA0002', file system LTFS, 1335.8 GB, 126.7 GB free.
- NON-ELEVATED session: T: visible = True, lists the volume's top-level folders -> global drive letter fixes Explorer visibility.
- read: a 70.5 MiB file in 5.9 s; second read same SHA-256. Write on the read-only mount refused ("The media is write protected").
- unmount: Ctrl+C, ltfs exit 0, T: gone; no index write (not dirty).
- Remaining info-level notes: LOGSENSE page 0x37 and one MODESENSE page are not supported by the HP (Invalid Field in CDB) - harmless.
- Not covered: writing (FA0002 is write protected) and encryption set/clear on the drive.

## Cleanup pass, Linux distributions, macOS, updater

> Do a cleanup pass, add considerations for wide Linux distro support and MacOS support
> Add update call and check function, I assume windwos build has a portable and an installer also

(Yes: `packaging/windows/build-windows.sh` makes both `ltfs-gui-<version>-windows-x64-portable.zip` and `...-setup.exe`.)

### Cleanup

- Removed dead code (`ToolProcess::useHiddenConsole/interrupt`), one helper for "does the agent hold this letter" in the Mount tab, registry access through one function, `schtasks` helper Windows-only.
- Bug: a GUI mount could overwrite the agent's status icon (ownership test only knew `ltfs-gui.exe`); the letter note called our own label "another program's". Both fixed.
- macOS showed two real faults: `CopyEngine` trusted `QStorageInfo::isReadOnly()`, which answers for the sealed system volume there (every copy refused: "0 copied"); it now tries to create a file before believing "read-only". The GUI test looked for a dialog *title*, which macOS message boxes do not have; it checks the text now.
- `ltfs-gui-cli tools` printed LTFS's locale warning as the version; it prints the version line.
- Unused lambda capture (clang warning), stale comments, `include(GNUInstallDirs)` before its first use, README platform table (it still said the Windows SCSI backend was "in development").
- CLI help: the update lines had landed inside the agent lines.

### Linux distributions

- Qt minimum lowered to 6.4 (Ubuntu 24.04, Debian 12): `colorScheme()` fallback in Theme.cpp.
- `mountPrerequisiteProblems()`: `/dev/fuse`, the FUSE 2 helper `fusermount` (FUSE 3 alone installs only `fusermount3` on some distributions), WinFsp, macFUSE. Advisory on Linux, blocking on Windows/macOS. In the self-test.
- Drives without a `/dev/sg*` node are listed with the reason (`sg` module not loaded: Fedora, Arch); the permission hint names the group that really owns the node.
- `packaging/linux`: `60-ltfs-gui-tape.rules`, `ltfs-gui-sg.conf` (CMake `-DLTFS_GUI_INSTALL_SYSTEM_FILES=ON`), `install-build-deps.sh` (Debian/Ubuntu, Fedora/RHEL, openSUSE, Arch; `--core`, `--run`).
- `.gitattributes`: a Windows checkout handed `autogen.sh` to Linux with CRLF ("required file not found").
- Tested in containers (x86_64, distribution packages only, 2026-12-07):

  - Ubuntu 24.04.5 LTS: Qt 6.4.2, GCC 13.3.0; GUI build ok (0 warnings), tests 5 of 5; LTFS core builds; simulated tape ok; dependency script ok.
  - Debian 13 (trixie): Qt 6.8.2, GCC 14.2.0; GUI build ok (0 warnings), tests 5 of 5; LTFS core builds; simulated tape ok; dependency script ok.
  - Fedora Linux 45: Qt 6.11.2, GCC 16.2.1; GUI build ok (0 warnings), tests 5 of 5; LTFS core builds; simulated tape ok; dependency script ok.
  - openSUSE Tumbleweed: Qt 6.12.1, GCC 16.2.1; GUI build ok (0 warnings), tests 5 of 5; LTFS core builds; simulated tape ok; dependency script ok.
  - Arch Linux: Qt 6.12.1, GCC 16.2.1; GUI build ok (0 warnings), tests 5 of 5; LTFS core builds; simulated tape ok; dependency script ok.

  Containers have no tape drive and no `/dev/fuse`: building, tests, simulated tape only.

### macOS

- Drive listing from the I/O Registry (`DriveEnumeratorMac.cpp`, same match as the LTFS `iokit` backend, device name = index). Compiled and run on an Intel Mac without a tape drive: empty list, never seen a real drive.
- `ltfsProcessRunning` without `/proc` (`ps`), `diskutil unmount` as second unmount command, macFUSE check.
- Intel Mac, macOS 15.8.2, Homebrew qtbase 6.12.1, Apple clang 17: builds without warnings, ctest 5/5, `update check` reaches GitHub.
- Still missing: drive tools (IOKit SCSITask), LTFS core build/bundle, signed .app/.dmg.

### Updater (core/Updater, Settings > Updates, `ltfs-gui-cli update`)

- This fork's GitHub releases are the LTFS core's tags (`v2.4.9.1-10524` ...), and it has none of its own yet. LTFS Manager's releases are `gui-v<version>`; everything else is ignored, drafts too.
- Check: one anonymous GET of `api.github.com/repos/harrypm/ltfs-gui/releases` (User-Agent `LTFS-Manager/<version>`), only on request; the at-start check is off by default and at most daily.
- Install kind decides the package: setup program (registry `HKLM\Software\ltfs-gui\InstallDir` == program folder), portable (LICENSE.txt + `ltfs\bin` next to the program), AppImage (`$APPIMAGE`), else release page.
- A download is kept only if its SHA-256 equals the release API's `digest` for the asset (GitHub computes it; seen on a real release: the WinFsp MSI's digest equals the hash pinned in build-windows.sh), else a `SHA256SUMS*` asset. `.part` file, removed on any failure. Downloads only from https github.com.
- Install: setup program started through the shell (it elevates itself) with the file locked and re-hashed first; refused while a tape is mounted. Portable: zip unpacked (`tar.exe`, else PowerShell) into a new folder next to the running one, never over an existing folder; the agent's logon task is re-pointed only if it starts the agent of *this* folder.
- Installer: waits (Retry/Cancel) while `ltfs-gui.exe`, the agent or `ltfs.exe` of the old version is running, instead of replacing half a folder; an update leaves the Explorer agent off if it was off.
- `LTFS_GUI_UPDATE_FEED=<file or URL>` reads a release list from elsewhere: the unit test (`updateDownload`) and the end-to-end test use it with `file:` addresses.
- Verified on Windows from a freshly built package: live check ("No LTFS Manager release has been published yet"), and against a local 9.9.9 feed: check, download of the setup program (same bytes, not run), wrong digest refused and nothing left behind, portable install into `ltfs-gui-9.9.9-windows-x64` (169 of 169 files, its CLI runs with a clean PATH), second install refused before downloading, the real agent task untouched.
- Not run: the setup program started by the updater (it would open the installer on the desktop), the Settings buttons by hand, AppImage/macOS paths beyond the unit test, the release workflow.

### CI

- `ci.yml`: new `linux-distros` matrix (ubuntu:24.04, debian:13, fedora, openSUSE Tumbleweed, Arch: GUI + tests + LTFS core + simulated tape), macOS on `macos-15-intel` and `macos-latest`, and `windows-package`: WinFsp + the Windows LTFS core + portable zip + setup program, the release recipe without the release. Also runs on pushes to `windows-core`.
- `release-gui.yml`: tag `gui-v*` -> Windows packages -> draft release. Same steps as `windows-package`; the release step itself has never run.
- `docs/PLATFORMS.md`: per-platform status, packages per distribution, device access, what is missing.

## "In use by another program" when it is only LTFS

> continue and tidy up the in-use by anouther program warning when its just LTFS

- Cause: LTFS Manager started while the agent (or an earlier LTFS Manager) has the tape mounted lists the drive, cannot open it (LTFS owns it: sharing violation), and showed the operating system's reason in red in the status bar, the Drives tab and the log: "\\.\Tape0 is in use by another program (an LTFS service such as HPE StoreOpen, backup software, or another LTFS Manager)".
- `ltfsMountPointOf(drive)` / `markLtfsMounts(drives)` (core/LtfsTools): FUSE mounts plus the recorded background mounts. `DriveInfo::mountedAt`, `DriveInfo::accessText()`.
- Now: drive list "... (mounted at T:)", Drives tab "Mounted by LTFS at T:", status bar "Mounted by LTFS at T: (volume name)" in the normal colour and shown at once (it asks the drive nothing, so it does not wait for the 5 s poll or the polling setting). When the tape is unmounted the drive is looked at again by itself. CLI `list` and the self-test say the same.
- The real "someone else has it" text is shorter and says what to do. A mount that fails because LTFS already has the tape says where it is mounted.
- Agent: a tape mounted at another letter from the Mount tab is "Tape mounted at X:" with the mounted icon (new state `mountedElsewhere`), not "Tape drive in use" with the warning icon.
- Checked with the real drive while the agent had the tape mounted read-only at T: (non-elevated dev build): `ltfs-gui-cli list` prints "access: Mounted by LTFS at T: (the drive tools are available again after unmounting)."; screenshots show the combo, the Drives tab and a green status bar with the volume name. Not checked: the transition back after an unmount, and the agent's new state (no second mount was made).

### Found by the distribution runs (LTFS core)

- Arch and openSUSE: `libltfs` did not link (`undefined reference to ures_getStringByKey_78`, `ucnv_fromUChars_78`). `configure.ac` asked pkg-config for `icu-i18n` only; there that gives `-licui18n` without `-licuuc`. It asks for `icu-i18n icu-uc` now.
- Fedora: ICU's `pkgdata` compiles the message bundles with Fedora's hardening flags, which need the `redhat-rpm-config` package; `genrb` itself is in `icu`. Both are in `install-build-deps.sh` and docs/PLATFORMS.md.
- Arch and openSUSE (GUI test): "tab labels are drawn in full" failed with 0 px for the first three tabs. Their default font is wider, the tab bar no longer fits the window and scrolls, and the test measured tabs that were scrolled out of view. The test now selects such a tab (which scrolls it in) before measuring.
- openSUSE on GitHub's runner: after `zypper install git`, the image has `busybox-gawk`, which conflicts with the real `gawk` Qt's development packages need, and zypper stops to ask. `install-build-deps.sh` swaps it first. Reproduced and checked in a local container.

## Commit, push, GitHub CI

> fix the bugs update release actions and CI tests commit and push

- `258fc92` on `windows-core`, pushed. CI now also runs on pushes to that branch.
- GitHub CI on `258fc92`: 11 of 12 jobs passed: GUI on Windows, on Linux (Qt 6.8.3), on macOS Intel and Apple Silicon (the previous macOS failure on master was the dialog-title test); GUI + LTFS core in ubuntu:24.04, debian:13, fedora and archlinux containers; the LTFS build checks; and `windows-package` (WinFsp from Chocolatey, the Windows LTFS core, portable zip and setup program built on the runner, so the release recipe works there). Failed: openSUSE Tumbleweed, the `busybox-gawk` conflict above; fixed in the follow-up commit.
- The upstream build jobs (CentOS 8, Debian 9/10, Fedora 28, Ubuntu 16.04/18.04/20.04) passed as before.

- GitHub CI on the follow-up commit `e7904e0`: all 12 jobs passed, openSUSE included.

## README and install documents

> Update readme and install workflow docs

- `docs/INSTALL.md` (new): Windows (where the packages come from before and after the first release, setup program, portable zip, first start, first tape, agent, updating, uninstalling), Linux and macOS from source, and how a release is published (tag `gui-v<version>` -> workflow -> draft -> publish).
- `QUICKSTART.md`: rewritten. It still described the removed Python/tkinter GUI (`install_ltfs_gui.sh`, `python3-tk`).
- `README.md`: opens with what this repository is (LTFS core fork + LTFS Manager) and where to read what; upstream's badges for upstream's repository removed; the Python GUI steps and troubleshooting replaced by LTFS Manager's; a "one-command install" pointing at a script that never existed removed; clone address, Fedora packages (`icu`, `redhat-rpm-config`), the ICU link error and a Windows build section added.
- `README_LTFS_GUI.md`: Install section; Windows permissions as they are now (asks at start; "Mounted by LTFS at T:").
- `MOUNTING_FIXES_SUMMARY.md` marked historical (it is about `ltfs_gui.py`); `docs/README.md` lists the new documents.
- The Windows package now carries `README_LTFS_GUI.md`, `QUICKSTART.md`, `docs/INSTALL.md` and `docs/PLATFORMS.md` under their repository names (it had the app README renamed to `README.md`, which broke the links between them).
- Checked: every relative link and anchor in the seven documents resolves (script); the package build passes and contains the four files. The install steps themselves are the ones the container runs and the Windows tests exercised; nobody has followed the written guide start to finish on a clean machine.

## Main branch, upstream pull request (2026-12-08)

> good commit and push my main, and make a PR for upstream for all the fixes for the core binarys

- `master` fast-forwarded to `windows-core` (e2f407c) and pushed.
- Upstream's active branch is `main` (releases, 2.4.9.x); this fork's core follows upstream's older `master` (2.5 development). Checked each core fix against `main`:
  - already there: the unified I/O scheduler returning the bytes it took (v2.4.9.0), linking both ICU libraries;
  - not applicable: everything that is the MinGW-w64/WinFsp port (`main` has no WinFsp layer and its own MSVC Windows code), which would be a feature to propose separately, rebased on `main`;
  - still needed: `ltfs_fsops_readlink_path()` not closing the dentry on its early returns and using the target of a non-symlink, and the `%ld` format for `seekLatency` in the file backend.
- Pull request with those: https://github.com/LinearTapeFileSystem/ltfs/pull/674 (branch `fix/readlink-handle-leak` in this fork, from upstream `main`). Built on `main` at 41b843f in an Ubuntu 24.04 container, no warnings in the changed files; simulated tape mounted through FUSE there: readlink of a symlink (200 times), readlink of a regular file, the `seekLatency` attribute, clean unmount, `ltfsck` consistent.
- The same review found a third early return in the fork's copy of that function (live link branch) that still did not close the dentry: fixed here too.
- Correction to the README entry above: the "one-command install" it removed pointed at upstream's repository, where there is no such script. This fork does have `scripts/install-ubuntu.sh`; it dates from the Python GUI (it installs python3-tk and looks for `ltfs_gui.py`) and is left as it is.

## Explorer reading files while browsing

> I want to also fix file system interaction i.g unless exploer opens a file dont start a seek action while browsing etc this wastes tape ware life and also buggs out windows finder.

- Cause: Explorer reads file contents for thumbnails, icons and the properties behind columns and tooltips. On tape each read is a seek.
- Windows has an attribute for this, FILE_ATTRIBUTE_OFFLINE; tape and HSM file systems set it (HPE StoreOpen's x on the icons). WinFsp's FUSE layer cannot report it: `st_flags` maps only hidden, read-only, system and archive (checked in the installed headers and in WinFsp's `fuse_intf.c`).
- `src/ltfs_winfsp.c`: the FUSE layer is itself a WinFsp file system with a public callback table (`FSP_FILE_SYSTEM_INTERFACE`). `ltfs.exe` replaces that table with a copy whose callbacks call the original and add OFFLINE to the file information they return (open, create, get/set info, directory listings) for files that hold data. The `FSP_FILE_SYSTEM` object is private to WinFsp's `struct fuse`; it is found by content (a pointer in that struct to a readable object whose `UserContext` points back at it), not by an offset. Not found: nothing changes, warning 14127W.
- Installed from the first requests (WinFsp creates the object after the FUSE init callback). Option `-o nooffline_attr`; default on. Messages 14126I/14127W.
- `winfsp/winfsp.h` under MinGW: it declares `_ReadWriteBarrier()` as a function where MinGW has a macro; handled in the one file that includes it.
- Tested with WinFsp 2.2 on simulated tapes (13 files: JPEG, WAV, EXE, TTF, text, one empty):
  - files have Offline (`attrib` shows O), folders and the empty file do not;
  - a real Explorer window on the folder, extra large icons, 12 to 15 s: 0 read requests with the attribute (two runs); 10 without it in the default view;
  - the shell asked directly for every detail column and a thumbnail of each file: 7 read requests with the attribute (the four JPEGs, thumbnail factory called directly), 6802 without;
  - opening a file reads it, content hash matches; write, overwrite, rename, delete, unmount, `ltfsck`, read-only remount, verified copy with `ltfs-gui-cli copy`: all as before.
- Not tested: a real tape and drive; Explorer's preview pane; third-party shell extensions.

## README header and screenshots

> update my main branch readme with the Vrecord style of icon at top and Images of the GUI app etc

- README.md now opens like the Vrecord fork's: centred icon (`gui/resources/ltfs-gui.png`), name, one-line description, badges (CI, platforms, Qt 6.4+, licence), link row, the Browser tab as the main picture; then summary, download table, six screenshots, documentation table; the LTFS core's README follows. No release badge: there is no `gui-v` release yet and it would show "no releases found".
- Screenshots (`docs/images/ltfs-manager-*.png`): Windows build, dark theme, `ltfs-gui --screenshots`, offscreen. Only demo content: a simulated tape "Archive 2024" mounted at X: from a temporary `subst` drive, a demo project folder, tool paths under that drive. Every image was looked at before committing; the first attempt showed the real tape's folder on the tape side and was not used.
- New options `--browse FOLDER` and `--browse-tape FOLDER` (Browser tab), needed to point the panes at the demo folders.
- Committed and pushed as a2e0031 on `windows-core` and `master`. The README leaves out the offline attribute, which is not committed yet.

### Bugs found while doing it (fixed, not committed yet)

- A disconnected mapped network drive made every volume query wait about 84 s (GetVolumeInformation, error 53). The Browser tab queried every drive letter when the window opened, and the status bar's mount check enumerated every volume every 5 s: the GUI test took 702 s instead of 3 s, the self-test 509 s. Now: on Windows the LTFS mount list comes from the recorded mounts only, and the Browser lists network drives without querying them. GUI test 2.6 to 4.6 s with the disconnected drive still mapped.
- A tape mounted without Administrator rights (a WinFsp drive letter of this session only) was invisible to the Browser: QStorageInfo goes through the volume's GUID name, which such a mount does not have. The Browser now asks Windows for the file system directly.
- `ltfs-gui-cli mounts` listed nothing on Windows; it now lists the recorded mounts.
- The packaged app has no offscreen Qt platform plugin, so `QT_QPA_PLATFORM=offscreen` with the package shows Qt's (hidden) error box and waits. Only matters for scripted screenshots; the scratch copy got `qoffscreen.dll`.

### 2026-12-08: Linux check of the uncommitted changes interrupted

- The Ubuntu 24.04 container build of the working tree (with `src/ltfs_winfsp.c`) stopped at its build step at 02:29; the build host froze about 02:31 and was restarted about 04:57. That build ran uncapped (10 compile jobs) next to two other CI builds on a 16 GB host without swap, so it most likely added to the freeze.
- The check scripts on the build host are now capped: `docker run --cpus=2 --memory=3g --memory-swap=3g`, `ninja -j2`, `make -j2`. The rerun waits until the host is quiet (load under 6, no compiles, parity check finished).
- Static check meanwhile: `src/ltfs_winfsp.c` is wrapped in `#ifdef mingw_PLATFORM` (an empty unit on Linux and macOS). The calls in `ltfs_fuse.c` become a no-op macro outside `mingw_PLATFORM && FSP_FUSE_API`, and `priv` is still used in those functions. The `offline_attr` option parses on every platform and only has an effect on Windows.

### 2026-12-08: v1.0.0 for Windows, Linux and macOS

Request: "rebuild my local, commit, push and cut a v1.0.0 release", then "I want a full Win/Macos/Linux release btw not just windows".

- `gui/VERSION` 1.0.0. Local Windows package built with `packaging/windows/build-windows.sh` (5/5 tests, self-test from a clean PATH) into `dist/ltfs-gui-1.0.0-windows-x64`. The tape on T: was unmounted through the old agent ("Volume unmounted successfully"), the old agent stopped, and `ltfs-gui-cli agent install` from the 1.0.0 folder (UAC) re-pointed the logon task. The 1.0.0 agent mounted FA0002 read-only again, and the log shows `LTFS14126I Files are reported as offline` on the real tape.
- Core (Linux, macOS): `config_file.c` finds `../etc/ltfs.conf` beside the program (or `LTFS_CONFIG_FILE`), and relative plugin and include paths are taken from the configuration file's folder, so the core can be one relocatable folder.
- New: `packaging/unix/build-core.sh` (core staged as bin/lib/lib/ltfs/etc with relative run paths, checked with mkltfs + ltfsck on a file tape), `packaging/linux/build-appimage.sh` (linuxdeploy, in Debian 12 for glibc 2.36), `packaging/linux/build-deb.sh` (core in /usr/lib/ltfs-gui, dpkg-shlibdeps), `packaging/macos/build-macos.sh` (macdeployqt, core in Contents/Resources/ltfs with its Homebrew libraries, ad hoc signed, dmg). `.github/workflows/packages.yml` builds all of them; `release-gui.yml` calls it and drafts the release with one SHA256SUMS.txt.
- CI fixes on the way: format-truncation under -Werror (CentOS 8 job), non-square icon (linuxdeploy), Qt 6.8.3 arm64 qmake crash on Ubuntu 22.04 (moved to Debian 12 + its Qt 6.4), `. /etc/os-release` overwrote `VERSION` in build-deb.sh, mkltfs writes its messages to stderr, macOS libtoolize (Homebrew's gnubin), macFUSE's libfuse and library ids counted as Homebrew leftovers, hdiutil "Resource busy" (retry).
- Results on branch `release/1.0.0` (4944f6d): Windows, AppImage x86_64 + aarch64, .deb Ubuntu 24.04 + Debian 13 (installed and checked in the container), macOS x86_64 (minimum macOS 15.0) all pass. macOS arm64: GitHub had no Apple Silicon runner from about 08:30 ("not acquired ... capacity constraints"), on both macos-latest and macos-15; re-run automatically. The M1 MacBook runner was offline.
- Build server: my earlier uncapped Ubuntu check build ran during the 02:31 freeze; the check scripts on the server are now capped to 2 CPUs / 3 GB.
- macOS arm64 passed on the 8th automatic re-run (12:10): 5/5 tests, bundled mkltfs found, minimum macOS 15.0. All 7 package jobs green on 4944f6d, so release/1.0.0 was fast-forwarded to windows-core and master and tagged gui-v1.0.0.
