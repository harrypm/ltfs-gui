# 2026-12-10: "Eject Tape" in the file manager's right-click menu

Branch `release/1.0.1` (not committed at the time of writing).

## Request

> I need right click "Eject Tape" when I view the mounts in Windows same for MacOS and Linux

> for native finder apps

## What it does

Right-click the tape > **Eject Tape** opens a small LTFS Manager window that:

1. finds the LTFS mount that holds the clicked path;
2. unmounts it: LTFS writes its index to tape first (up to 30 minutes are waited for);
3. ejects the cartridge;
4. shows each step with the time and the result, and closes itself 10 s after a clean eject (a failure stays open).

It runs `ltfs-gui --eject-tape PATH`, without the main window.

| System | Where | How it is made |
|---|---|---|
| Windows | Explorer, right-click the tape's drive letter (This PC, the side bar) | A verb of the `Drive` class in `HKCU\Software\Classes\Drive\shell\LTFSManager.EjectTape`, limited by `AppliesTo` to the drive letters of LTFS tapes |
| macOS | Finder: select the tape, right-click > Services > Eject Tape | `NSServices` in the app's Info.plist; the app registers a services provider |
| Linux | Files (Nautilus), Dolphin, Nemo, Caja, Thunar | Files written for the file managers present (below) |

### Windows details

- Explorer's `AppliesTo` cannot test the file system: `System.Volume.FileSystem:="LTFS"` matched no drive, although Explorer reports `LTFS` for that property of `T:`. `System.ItemPathDisplay:="T:\"` works, and several joined with `OR` work. A condition naming no drive (`"LTFS-no-tape-mounted"`) hides the item everywhere. All checked with `Shell.Application` `Verbs()` on T:, C: and E:.
- So the item lists the drive letters LTFS Manager knows: every write of the mount records (`mounts.json`, by the GUI, the CLI or the agent of this version) updates `AppliesTo`, and the GUI writes it at start with the agent's letter.
- The agent's letter (T:) gets the item too; there the agent does the work (`eject` request: it unmounts, writes the index, ejects, and puts its placeholder back). From a window that is not elevated, as Explorer starts it.
- A tape mounted by LTFS Manager outside the agent: Ctrl+C to its `ltfs.exe`, wait for it to end, then the eject command. Those need Administrator rights for a real drive, so the window asks for them (UAC) first.
- The command is `"<dir>\ltfs-gui.exe" --eject-tape %1` with `%1` unquoted: Explorer passes `X:\`, and `"X:\"` reached the program as `X:"` (backslash-quote is an escaped quote on Windows command lines). Found in the first live test; the app also strips a trailing quote now.
- Installed by the GUI at every start (pointing at that copy; Settings > Right-click menu turns it off), by `ltfs-gui-cli shell-menu install`, and by the setup program; the uninstaller runs `shell-menu remove`.

### Linux details

Written only for the file managers that are installed (`shell-menu install`, or the GUI at start):

- Dolphin: service menu, `~/.local/share/kio/servicemenus` (KF6, executable) and `~/.local/share/kservices5/ServiceMenus` (KF5).
- Files (Nautilus): with `nautilus-python` installed, an extension in `~/.local/share/nautilus-python/extensions` that shows the item only on the mount point of an LTFS tape (from `/proc/self/mountinfo`, source `ltfs:...`); without it, a script under **Scripts**.
- Nemo: an action in `~/.local/share/nemo/actions`.
- Caja: a script under **Scripts**.
- Thunar: a custom action added to `~/.config/Thunar/uca.xml` (the file is copied to `uca.xml.before-ltfs-manager` first; a missing user file starts from `/etc/xdg/Thunar/uca.xml`, so Thunar's own actions stay); remove takes only ours out.
- Dolphin, Nemo and Thunar cannot ask whether a folder is a tape: they show the item on folders, and LTFS Manager says when the folder is not on a tape. The window changes directory to `/` first, so a file manager that started it from inside the tape does not keep the tape from unmounting.
- Unmount: `fusermount3 -u`, `fusermount -u`, then `umount`; wait while `ltfs` runs for that device; then the eject command to the drive.

### macOS details

- The service reads the selected volume's path from the pasteboard and opens the Eject Tape window in LTFS Manager (macOS starts it if needed).
- Unmount: `umount`, then `diskutil unmount`; wait while `ltfs` runs. macOS has no drive commands in LTFS Manager yet, so the cartridge is not ejected: the window says to press the drive's eject button.

## Files

- `gui/src/core/TapeEject.h/.cpp` (new): find the mount for a path, unmount, wait for the index, eject.
- `gui/src/core/ShellMenu.h/.cpp` (new): the Explorer verb, the Linux files, Thunar's uca.xml, quoting.
- `gui/src/app/EjectTapeDialog.h/.cpp` (new): the window.
- `gui/src/app/MacServices.h/.mm`, `gui/resources/macos/Info.plist.in` (new): the Finder service.
- `gui/src/app/main.cpp`: `--eject-tape PATH`; the item installed at start; the Finder service.
- `gui/src/app/SettingsTab.cpp`: Right-click menu.
- `gui/src/core/BackgroundMounts.cpp`: Explorer's letters follow the mount records.
- `gui/src/cli/main.cpp`: `shell-menu [status|install|remove]`.
- `packaging/windows/installer.nsi`: install and uninstall steps.
- `gui/CMakeLists.txt`: sources, Objective-C++ on macOS, the Info.plist template, AppKit.
- Tests: `ejectTapeMenu` (unit), two window-test checks.
- `README_LTFS_GUI.md`, `QUICKSTART.md`, `docs/INSTALL.md`.

## Results

- Windows: no compiler warnings; 25 unit tests; `ctest` 5/5; window test 29 passed, 0 failed, 16 skipped.
- Windows, live, on a simulated tape (file backend at X:, temporary `subst` drive), through Explorer's own verb (`Shell.Application` `DoIt()`, window offscreen): the item showed on X: and T:, not on C:; the window started, X: was unmounted with its index written ("It was a simulated tape: there is no cartridge to eject"), `mounts.json` and `AppliesTo` dropped X: and kept T:, and the window closed itself. The real tape at T: was not touched.
- The item is now registered for `dist/ltfs-gui-1.0.1-windows-x64/ltfs-gui.exe`, on T: only.
- Linux (Debian trixie container, Qt 6.8.2): no warnings; 25 unit tests; `ctest` 5/5; window test 28 passed, 0 failed. `shell-menu install` with stand-ins for all five file managers wrote every file as described; the script ran with a relative name, an absolute path and no argument and gave the right path each time; `sh -n` passes; `remove` left only the Thunar backup and put `uca.xml` back byte for byte; with `nautilus-python` present the extension was written instead of the script and compiles with `python3 -m py_compile`.
- macOS (Intel Mac Mini): builds (Objective-C++ file included); 25 unit tests; `ctest` 5/5; window test passed. `Info.plist` passes `plutil -lint` with the service in it, and after `lsregister` the service is in macOS's list (`pbs -dump_pboard`).

## Not verified

- **Eject Tape on the real tape at T:** (the agent path) and on a real tape mounted outside the agent (UAC, then eject). Needs the user: it ejects the cartridge.
- **macOS Finder service end to end.** Calling it (`NSPerformService` from a script, also from inside the desktop session) started LTFS Manager, but the handler did not run. On that Mac the display had been off for about 3.4 days, and the app's own 2-second timer never fired either (a 2 s sample showed one timer run where the 200 ms status-light timer alone should give ten), with App Nap turned off too. No normal start of this build on that Mac had been tried before, so there is nothing to compare: needs a try on a Mac with someone at it.
- Real file managers on Linux (only stand-ins), and Linux with a real drive.
- Windows 11's "Show more options" menu (the item is a classic verb).
