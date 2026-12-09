# 2026-12-09: hash files on the Browser tab, and the bottom bar's "in use by another program"

Branch `release/1.0.1` (not committed at the time of writing).

## Request

> Add genarare hash files feature to the transfer/Browser page not just verify bottom bar is still bitching about in-use by anouther program so that bug needs squshing

## Bottom bar: "in use by another program"

Checked on the PC with the real drive, tape mounted by the agent at a drive letter:

- The open LTFS Manager window was version 0.1.0 (its log line: "LTFS Manager 0.1.0 started"), started from a taskbar pin that still pointed at the 0.1.0 folder in `dist/`. That version reads the recorded mounts differently and reports "is in use by another program (an LTFS service such as HPE StoreOpen, backup software, or another LTFS Manager)".
- The same question asked of both copies, side by side, tape still mounted:
  - `ltfs-gui-cli mounts` 1.0.0: `\\.\Tape0 on T: (LTFS (WinFsp))`. 0.1.0: `No LTFS volumes mounted.`
  - `ltfs-gui-cli list` 1.0.0: `access: Mounted by LTFS at T: (the drive tools are available again after unmounting).`
- A screenshot of the current build (`--screenshots`) shows the bottom bar as "Mounted by LTFS at T: (volume name)".

So the message came from the old copy, not from current code; no code change. The taskbar pin now points at the 1.0.1 folder (the old pin file is kept as a backup outside the repository).

Cause of the stale pin: every version is built into its own folder (`dist/ltfs-gui-<version>-windows-x64`), so a pin made for one version keeps starting it. The installer does not have this problem (one install folder).

## Hash files

What was there: the copier verified each copy by SHA-256 (read back and compare) and showed the hash in a tooltip. Nothing was written, so a tape could not be checked later.

Added:

- `gui/src/core/HashFiles.h/.cpp`
  - `hashfile::` format, parse, read, write, merged. Written as `<hex> *<path>` with forward slashes, UTF-8, LF, names with a backslash or line break escaped as `sha256sum` does. Read: that form, two spaces, one space or tab, CRLF, BOM, `#` and `;` comments, upper-case hex, and the BSD form `SHA256 (path) = hex`.
  - Hashes: SHA-256 (default), SHA-512, SHA-1, MD5 (extensions `.sha256 .sha512 .sha1 .md5`).
  - `HashEngine`: one file at a time, pause and cancel as the copier. Modes: one list for the selection (paths relative to a base folder, the list can be saved anywhere), a hash file beside each file, and check (reads the files a list names: match, differs, missing; the hash kind is taken from each hash's length).
- `gui/src/core/FileJob.h/.cpp`: what the copier and the hasher share (pause, cancel, the file listing, the `.ltfsgui-part` name, the "can I write here" probe).
- `CopyEngine`: `CopyOptions::hashFiles` (none, one list, beside each) and `hashAlgorithm` (also used for verifying). The list goes into the destination folder, named after the one thing copied (`Holiday.sha256`) or after the destination folder for several, and holds the hash of what was read from the source. A list that is already there is added to (same path replaced), so a copy that was cancelled and run again ends with one complete list. Skipped files that no list or hash file knows are counted in a message.
- Browser tab: a "Hash files:" row (what a copy writes, and the hash), a **Hash** button on each pane with a menu (one list for the selection..., a hash file beside each selected file, check files against a hash list...), results in the queue table (the Verify column shows match / differs / missing for a check). What a job said besides its per-file results (list written, read-only target, skipped files without a hash) now stays in the status line after the counts and is added to the warning box.
- Command line: `copy ... [--hash-files list|each] [--hash sha256|sha512|sha1|md5]`, `hash create SOURCE... (--list FILE | --each) [--hash ALG] [--base DIR]`, `hash check LISTFILE [--base DIR]`.
- Docs: README_LTFS_GUI.md, QUICKSTART.md, docs/INSTALL.md.

Decisions:

- A read-only tape cannot take hash files: creating stops before any reading with a message that says to save one list elsewhere. For a check with a list kept on the computer, the files are looked up in the folder the pane shows; a list in or under that folder names the files beside itself.
- A cancelled "one list" job still writes the list of what was hashed so far and says so.
- Hash files of the chosen kind are not hashed again by "beside each" (no `a.mkv.sha256.sha256`).

## Verification (Windows, UCRT64, Qt 6)

- Unit tests: 23 passed (3 new: `hashFileFormat`, `copyWritesHashFiles`, `hashEngineCreatesAndChecks`).
- Window test (`--gui-test`, offscreen): 23 passed, 0 failed, 16 skipped (drive actions: the tape was mounted). 7 new checks drive the Browser tab on real temporary files: the controls are there; a copy writes `Holiday.sha256` with the right two hashes; a copy writes `a.txt.sha512`; Hash > beside each; Hash > one list saved outside the folder; a check finds the one changed file ("differs|match", one warning box); a check passes when all match.
- `ctest`: 5/5.
- Command line on real files, cross-checked with other programs: a list written by `copy --hash-files list` passes `sha256sum -c` (3 files, one with a space and one with a non-ASCII name); files written by `hash create --each --hash md5` pass `md5sum -c`; a list written by `sha256sum` passes `hash check --base`; after one byte was changed and one file removed, `hash check` reports DIFFERS and MISSING and exits 1.
- The 1.0.1 folder in `dist/` holds the same program files as the tested build (SHA-256 compared).
- macOS (Intel Mac Mini, Homebrew Qt) and Linux (Debian trixie container, Qt 6.8.2): the changed GUI builds without warnings; 23 unit tests, `ctest` 5/5, the window test with the 7 Browser checks: 23 passed, 0 failed.

Not verified:

- By hand in the window: the Hash menu, the two file dialogs (save list, pick list), and all of it on a real tape (speed, a read-only mounted tape). The check on a real tape reads every file, so it takes as long as reading the tape.
- The README's Browser picture (`docs/images/ltfs-manager-browser.png`) still shows the layout without the Hash row and buttons.
