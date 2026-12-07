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
