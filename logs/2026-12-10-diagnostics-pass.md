# 2026-12-10: debug pass, diagnostics and readouts without a cartridge

Branch `release/1.0.1` (not committed at the time of writing).

## Request

> eject command iworked well, do a overall debug pass and test all diagnostics features and readouts without a tape loaded

## Eject Tape confirmed

"eject command worked well": Explorer > right-click T: > Eject Tape on the real tape, through the agent. The app log has the start and, 77 s later, "The tape is unmounted and the cartridge is ejected." Restore point of the working tree (not committed yet): `dist/restore-points/ltfs-gui-worktree-eject-tape-confirmed-2026-12-10.zip` (`dist/` is not tracked).

## The pass

Drive: HP Ultrium 5-SCSI (LTO-5), no cartridge, the agent holding its drive letter with the placeholder. Run as Administrator (drive commands need it), from a script, twice: before and after the fixes.

- `ltfs-gui-cli`, 26 commands: `list`, `info`, `status`, `tape`, `position`, `hardware`, `firmware`, `logpages`, `logpages --page 2E`, `errors`, `cleaning`, `compression`, `driver`, `encryption status`, `mam read`, `mam read 0806 0803`, `mam summary`, `mam dump`, `mam space`, `mam validate`, `mam attrs`, `test seek`, `test full`, `tools`, `mounts`, `agent status`. Each took 23 to 165 ms; none hung or crashed.
- The window test, elevated: 43 passed, 0 failed, 0 skipped. With Administrator rights it also clicks the 16 read-only drive buttons (Drive Info, Compression, Encryption status, the 8 Diagnostics readouts, the 5 MAM readouts): all answered in 0.1 to 0.2 s and said "no cartridge" where one is needed.
- Not run: anything that moves or writes (Load, Eject, Rewind, Retension, Reset, the read/write and load/unload tests, Format, Check, Mount): no cartridge, and not asked for.

## Faults found and fixed

| Where | Before | Now |
|---|---|---|
| Log page 17h Volume statistics | Names one parameter late ("Page valid: 4", "Thread count: 539028", "Total fatal suspended writes: 8107") and none after 000Ah | SSC-4 names from 0000h: page valid 1, thread count 4, data sets written 539028, data sets read 8107, read retries 12 (the same 12 as the read error page), and the rest: last mount and lifetime MB, compression ratios, mount time, native capacity, serial, barcode, manufacturer, personality, write protect, WORM, passes |
| Text parameters of 8 bytes or less (17h 0041 lot, 0043 manufacturer, 0044 licence code) | Shown as numbers (6068698681659438128) | Shown as text ("QUANTUM", "U109") |
| 17h 0202/0203 per-partition capacities | One 18-digit number | "partition 0: 38247" |
| Log page 0Ch capacities without a cartridge | 4294967295 | "not available (no cartridge)" |
| Log page 14h Device statistics | 5 names, 19 "Parameter" | All SSC-4 names (head hours since cleanings, power cycles, hard read/write errors, duty cycles, serial numbers) |
| Log pages 1Bh and 32h Data compression | "Parameter" | Read/write compression ratio, MB and bytes to and from host and medium |
| Vendor pages with empty text values (33h, 35h) | `""` | `0` |
| Position, MAM readouts without a cartridge | "READ POSITION: CHECK CONDITION - NOT READY: Medium not present (3A/00)" | "No cartridge loaded: READ POSITION needs one in the drive." |
| Error statistics, page 06h on a drive without it | "not available: CHECK CONDITION - ILLEGAL REQUEST..." | "not supported by this drive" |
| `mam summary`, `dump`, `space`, `validate` without a cartridge | exit 0 (while `mam read` gave 1) | exit 1 with "No cartridge loaded" |

The names were checked against the drive's own numbers: data sets written 539028 fits the 1.3 TB used; 1Bh "MB sent to the host" 1917 over "MB read from the medium" 1398 is the 1.37 that the ratio parameter gives; 14h "Volume loads since the last parameter reset" equals the lifetime loads (770).

Files: `gui/src/core/LogPages.cpp`, `gui/src/core/Diagnostics.cpp`, `gui/src/cli/main.cpp`, `gui/tests/test_core.cpp` (log page cases added to `logPagesAndTapeAlert`).

## Seen, not changed

- The drive keeps the volume statistics (17h) of the last cartridge after it is ejected, including its barcode and serial: the page is shown as the drive gives it.
- The drive reports 64 C on the temperature page (0Dh), no reference temperature, no TapeAlert, "maximum recommended mechanism temperature exceeded" 0.
- Device statistics: 26 hard write errors and 30 hard read errors over the drive's life (112994 power-on hours, 770 loads, 39 cleanings).
- `tape` and `position` exit 0 without a cartridge (they report the state; left as they were).
- Vendor pages 11h, 12h, 13h, 15h, 16h, 18h, 30h, 33h to 35h, 3Eh stay undecoded.
- `tools` exits 1 in the build folder (no LTFS core beside the build): expected there.

## Results

- Windows: no compiler warnings; 25 unit tests; `ctest` 5/5; window test not elevated 29 passed / 16 skipped, elevated 43 passed / 0 skipped.
- macOS (Intel Mac Mini): builds without warnings; 25 unit tests; `ctest` 5/5.
- Linux: not rebuilt after these fixes (the last Linux run was before them; the changed files are plain C++ shared by all three).

## Not verified

- The same readouts with a cartridge loaded after these fixes (the names for a loaded tape come from the same table; the values will differ).
- Drives of other makers: IBM and Quantum use other vendor pages.
