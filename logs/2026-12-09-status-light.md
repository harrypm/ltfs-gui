# 2026-12-09: drive light in the bottom bar

Branch `release/1.0.1` (not committed at the time of writing).

## Request

> commit all work, then lets fix the bottom info readout on the GUI with an status indicator light of "LTO X Drive Connected" and flicker when reading/writing

Followed by a picture of the window whose bottom bar read "\\.\Tape0 is in use by another program (an LTFS service such as HPE StoreOpen, backup software, or another LTFS Manager)." with the words "right now this is not very helpful".

## Commits made first

- `89ea139` macOS package: download a pinned macFUSE release and verify its checksum
- `9f57420` Browser: generate and check hash files (SHA-256, SHA-512, SHA-1, MD5)

Not pushed.

## The picture

The window in the picture was still the old 0.1.0 copy: the only `ltfs-gui.exe` running was the process whose start the log records as "LTFS Manager 0.1.0 started", and no newer copy had been started since. 0.1.0 does not know about mounts made in the background, so it reports a tape that LTFS has mounted as "in use by another program". The right end of the bottom bar now shows the version ("1.0.1"), so an old copy left open can be told from a new one. (Tried first in the title bar: Qt adds the application's name to every window title, which gave "LTFS Manager 1.0.1 - LTFS Manager".)

One real fault showed up on the way: with the tape mounted, the drive's generation was empty (the Generation column, and so the new bar text). The generation was only worked out after the drive answered an INQUIRY, and a mounted drive cannot be opened. `identifyDrive()` now takes it from the name the operating system has for the drive ("Ultrium 5-SCSI" gives LTO-5) when the drive cannot be asked.

## What the bottom bar shows now

`(light) LTO-5 Drive Connected   <cartridge or mount or reason>            <activity>`

| Light | Meaning |
|---|---|
| Green | The drive is connected and can be used, or LTFS has its tape mounted |
| Amber | Connected, but it cannot be used from here: the text beside it says why |
| Grey | No tape drive found ("No tape drive connected") |

- A drive whose name does not give a generation reads "Tape Drive Connected".
- The text beside it is what was there before: the cartridge ("LTO-5 cartridge ABC123L5 'name', LTFS"), "Mounted by LTFS at T: (name)", or why the drive cannot be used. It is cut short with "..." when the window is too narrow, in place of forcing the window wider; the full text is its tooltip.
- "No cartridge" style answers from a drive that works are now in the plain colour; the warning colour is kept for a drive that cannot be opened.
- Right end: "Scanning for drives...", "Writing to tape", "Reading from tape", "Tape drive active", "Working...", then the version.

## How activity is seen

A mounted drive cannot be asked anything (LTFS has it open). Measured on the PC with the real drive (HP LTO-5, tape mounted by the agent), using the I/O counters Windows keeps for the `ltfs.exe` process:

| Action | "Other" operations (device requests) |
|---|---|
| Idle, 6 s | no change |
| List the tape's top folder, ask for free space | no change |
| 25 lookups of names that do not exist | no change |
| Now and then, nothing started from here | +2, with 2 log lines from LTFS about SCSI command 0x4d (LOG SENSE) |

So each SCSI command LTFS sends the drive is one "other" operation of 64 bytes, and file-system traffic through WinFsp is not counted there. Those pairs came 11 s apart and, in one burst, 1 to 2 s apart. LOG SENSE is how LTFS asks the drive for its remaining capacity, so they are taken to be a program asking the tape for its free space; which program was not traced.

- **Windows**: `GetProcessIoCounters` on the ltfs process recorded for the mount (`mounts.json`). `PROCESS_QUERY_LIMITED_INFORMATION` is enough, also from a window that is not elevated (checked against the elevated ltfs process).
- **Linux**: `/sys/bus/scsi/devices/<h:c:t:l>/iorequest_cnt`, the kernel's count of commands sent to the device, by any program. Seen on a Linux 6.6 machine for disks (`0x52483` form). Read only while the tape is mounted: when it is not, LTFS Manager's own 5-second look at the drive would count.
- **macOS**: no such counter found. Only LTFS Manager's own jobs show.
- **This window's own copy and hash jobs** on the mounted tape flicker the light for as long as they run and are not paused (also while the drive winds to a file), and give the direction: "Writing to tape" or "Reading from tape".
- **Not mounted**: the light flickers while a drive command, format or check started from the window runs.

`activity::Meter` decides when counted commands mean reading or writing: more than 6 commands within one second, and for as long as they keep arriving (0.6 s). The free-space pairs stay under that. A single small read (two or three commands) stays under it as well and does not flicker the light unless it is this window's own job.

The light is sampled five times a second; one sample is one `OpenProcess` and one counter read, or one small file read.

## Files

- `gui/src/core/DriveActivity.h/.cpp` (new): `activity::ofProcess`, `ofScsiAddress`, `parseCounter`, `ofMountedDrive`, `isUnder`, `Meter`.
- `gui/src/app/StatusLight.h/.cpp` (new): the light. `setState(Off | Ok | Warning)`, `pulse(ms)`, a fixed uneven on/off pattern at 70 ms steps while flickering.
- `gui/src/app/Widgets.h/.cpp`: `ElidedLabel`.
- `gui/src/app/MainWindow.h/.cpp`: the bar, `updateDriveStatus()`, `sampleActivity()`, `updateActivityText()`, version at the right end.
- `gui/src/app/BrowserTab.h/.cpp`: `jobFolders()` (what the running job reads and writes).
- `gui/src/app/JobRunner.h/.cpp`: the status poll also says whether the drive could be opened (amber light if not).
- `gui/src/core/LtfsTools.h/.cpp`: `ltfsMountPidOf()`.
- `gui/src/core/TapeDrive.cpp`: generation from the drive's name when it cannot be opened.
- `gui/CMakeLists.txt`, `gui/tests/test_core.cpp` (`driveActivity`), `gui/src/app/GuiTest.cpp` (4 checks).
- `README_LTFS_GUI.md`, `QUICKSTART.md`.

## Commands

```sh
# Windows, MSYS2 UCRT64
cmake -S gui -B build/windows -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/windows -j4
cd build/windows
./ltfs-gui-tests.exe -o tests-out.txt,txt
ctest
QT_QPA_PLATFORM=offscreen ./ltfs-gui.exe --gui-test --out gt.txt
QT_QPA_PLATFORM=offscreen ./ltfs-gui.exe --screenshots <folder>
```

## Results

- Windows: no compiler warnings; 24 unit tests pass (1 new); `ctest` 5/5; window test 27 passed, 0 failed, 16 skipped (drive actions, the tape is mounted). With the real tape mounted the test reads `"LTO-5 Drive Connected", light green` and finds "Mounted by LTFS at ..." beside it. A picture from `--screenshots` shows the same.
- macOS (Intel Mac Mini, Homebrew Qt): no compiler warnings; 24 unit tests; `ctest` 5/5; window test 27 passed, 0 failed; it reads `"No tape drive connected", light off`.
- Linux (Debian trixie container, Qt 6.8.2): no compiler warnings; 24 unit tests; `ctest` 5/5; window test 26 passed, 0 failed, same reading. This run was of the sources just before the version moved from the title bar to the bottom bar (one label); the final sources were rebuilt and retested on Windows and macOS.
- The real window (1.0.1, not elevated, tape mounted, nothing copying) used 188 ms of processor time in 30 s: 0.6 % of one core.
- A recorder beside it saw the drive get 2 commands at a time, about 30 s apart, while nothing was copied: under the threshold, so the light stays steady.

## Not verified

- The flicker on real reading and writing of the tape. Nothing here read or wrote the tape: the counter was only watched while the drive was idle and while folders were listed. The threshold (more than 6 commands a second) comes from that and from the block size LTFS uses, not from a measured copy.
- The amber state on a real drive held by other tape software.
- Linux with a real drive (the counter file was read for disks only; the test uses a folder standing in for `/sys`).
- The README pictures in `docs/images` still show the old bottom bar.

## Confirmed by the user (2026-12-09)

"flicker works": harrypm copied to the mounted tape from the 1.0.1 window and saw the light flicker.

Drive commands recorded alongside (one line per second in which the drive got commands; the PC's ltfs process counter):

- Idle: 2 commands every 10 to 30 s.
- A run of 1 to 2 commands per second for about 10 s (08:55:43 to 08:55:54), cause not traced: under the threshold of more than 6 in a second, so it does not flicker the light.
- The copy: 6, then 103 and 112 commands in the next two seconds (a small file). Far above the threshold.

Only one small copy was recorded, so the threshold is confirmed for this case, not tuned across file sizes. Reads by another program (Explorer) were not recorded.

## Restore point

Source at `ed31e75` (the tested and pushed commit) as a zip: `dist/restore-points/ltfs-gui-ed31e75-status-light-confirmed.zip` (`dist/` is not tracked by git). A copy of this note is in the AI Notebook.

## 2026-12-10: 1.0.1 released, README pictures

- "commit push and trigger a release": tag `gui-v1.0.1` on `4f3637d`; the Release workflow built all packages (every job green) into a draft. Two duplicate branch Packages runs were cancelled.
- "fix the gh release downloads": nothing was broken in the files (all 8 downloaded with `gh` match `SHA256SUMS.txt`); they returned 404 only because the release was still a draft.
- "publish and mirror misrc gui downloads style": release notes rewritten in MISRC GUI's layout (Highlights, a Downloads table of platform by x86_64 / arm64 with direct links, What's Changed, Full Changelog), then published as Latest. Anonymous downloads return 200. File names kept: the in-app updater finds packages by their name endings.
- "update demo tab screnshots on readme": the seven `docs/images` pictures retaken with the 1.0.1 build (dark theme, `--screenshots`, offscreen) on the same demo scene as before: a `subst` drive with a demo project folder and the 1.0.1 package, a simulated tape "Archive 2024" (file backend) mounted at X:, filled with `ltfs-gui-cli copy ... --hash-files list`. They show the Hash row and buttons, the drive light and "LTO-5 Drive Connected", and the version in the bottom bar. Every picture was looked at before use. The bottom bar and the Settings tab also show the real drive's mounted tape label, as the earlier pictures did.
