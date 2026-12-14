# LTFS Manager: quick start

From nothing to a mounted tape. The full install steps, with updating and uninstalling, are in [docs/INSTALL.md](docs/INSTALL.md); what the app can do is in [README_LTFS_GUI.md](README_LTFS_GUI.md).

## 1. Install

**Windows 10/11 (x64)**

1. Get `ltfs-gui-<version>-windows-x64-setup.exe` (or the portable zip) from the [Releases page](https://github.com/harrypm/ltfs-gui/releases), from a release tagged `gui-v...`. Newer than the latest release: [a CI build or your own build](docs/INSTALL.md#1-get-a-package).
2. Run it. It installs LTFS Manager, the LTFS core and, if missing, WinFsp.
3. Start **LTFS Manager** and accept the Administrator prompt (tape drives need it on Windows).

**Linux**: the AppImage (`chmod +x`, then run it) or, on Ubuntu 24.04 / Debian 13, `sudo apt install ./ltfs-gui-<version>-<distribution>-amd64.deb`; both carry the LTFS core. Then `sudo usermod -aG tape "$USER"` and log out and in. [Details](docs/INSTALL.md#linux).

From source (Ubuntu 24.04, Debian 12 or newer, Fedora, openSUSE, Arch):

```bash
git clone https://github.com/harrypm/ltfs-gui.git && cd ltfs-gui
sudo packaging/linux/install-build-deps.sh --core --run

./autogen.sh && ./configure --disable-snmp && make -j"$(nproc)" && sudo make install && sudo ldconfig

cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/gui && sudo cmake --install build/gui

sudo modprobe sg
sudo usermod -aG tape "$USER"    # then log out and in
```

**macOS**: the disk image for Apple Silicon or Intel; to mount, install macFUSE with **Install macFUSE** on the Mount tab (the installer is inside the app). The drive tools are not there yet on macOS. See [docs/INSTALL.md](docs/INSTALL.md#macos).

## 2. Check that everything is found

```
ltfs-gui-cli self-test
```

You want to see your drive without an access error, `ltfs`, `mkltfs` and `ltfsck` with a path, and `Mount prerequisites: ok`. Anything missing is named with the fix. The app's Status tab shows the same.

## 3. Mount a tape

1. Load the cartridge. The status bar at the bottom shows a green light with "LTO-5 Drive Connected" (your drive's generation) and, when the drive is ready, the cartridge's generation, barcode and volume name. The light flickers while the drive reads or writes.
2. **Mount/Unmount** tab. Windows: drive letter `T:`. Linux: a folder under `~/LTFS`. Tick **Mount read-only** if you only want to read.
3. **Mount Tape**, and give it a minute or more: the drive positions the tape and LTFS reads the index.

On Windows the files then show a small x on their icons (the *offline* attribute). That is intended: it keeps Explorer from reading every file for thumbnails and properties, so browsing folders does not move the tape.

## 4. Copy files

Use the **Browser** tab: this computer on one side, the tape on the other. It copies one file at a time in large blocks, checks each copy, and shows per file how long the tape took to reach it (seek) and to transfer it. Explorer or a file manager also works for copying.

To be able to check the tape later, choose **Hash files: One hash list for the copy** before copying: the copy then leaves a list such as `Holiday.sha3-256` beside the folder on the tape (SHA3-256 by default, in the format of `sha256sum`; pick SHA-256 next to it for lists that `sha256sum -c` can check on any computer). The **Hash** button above each file list writes such files for what is already there, and checks files against a list.

## 5. Unmount

**Unmount Selected**, then wait for the message that the drive is free. LTFS writes the index to tape at unmount: do not eject the cartridge or switch the drive off before that.

Or from the file manager: right-click the tape > **Eject Tape** (Windows: the drive letter in Explorer; macOS: Finder > Services > Eject Tape; Linux: Files, Dolphin, Nemo, Caja or Thunar). It unmounts, waits for the index, and ejects the cartridge (on macOS press the drive's eject button afterwards).

## A new tape

**Format & Check** > **Format Tape** writes an empty LTFS volume. It takes a tape serial (six characters, normally the first six of the barcode label) and a volume name. Formatting erases the cartridge.

## The same from a console

```
ltfs-gui-cli list                      # drives
ltfs-gui-cli tape                      # the loaded cartridge
ltfs-gui-cli mount T: --ro             # Linux: a folder instead of T:
ltfs-gui-cli copy T:\Photos D:\Restore
ltfs-gui-cli copy D:\Photos T:\ --hash-files list   # also writes T:\Photos.sha3-256
ltfs-gui-cli hash check T:\Photos.sha3-256           # read the tape's files and compare
ltfs-gui-cli unmount T:
ltfs-gui-cli format --serial ABC123 --name "Archive 3" --yes
```

On Windows run these from an Administrator prompt, and add `--background` to `mount` to get the prompt back while the tape stays mounted. With more than one drive, pick one with `-d` (index from `list`, device path or serial). `ltfs-gui-cli --help` lists everything.

## When something does not work

| What you see | What to do |
|---|---|
| No usable tape drive (Windows) | Device Manager shows the drive under "Other devices": it has no tape driver. LTFS Manager offers to install Windows' LTO driver for it. |
| Access denied, needs Administrator (Windows) | **Restart as Administrator** in the toolbar. |
| "in use by another program" | Other tape software holds the drive (HPE StoreOpen's LTFS service, backup software). Close it or stop its service, then Refresh. |
| "Mounted by LTFS at T:" | Not a fault: LTFS has the tape. The drive tools are available again after unmounting. |
| Permission denied on `/dev/sg*` (Linux) | You are not yet in the group that owns the node (usually `tape`): `sudo usermod -aG tape "$USER"`, then log out and in. |
| Drive listed without `/dev/sg*` (Linux) | `sudo modprobe sg`. Fedora, Arch and others do not load it by themselves. |
| `fusermount` or `/dev/fuse` missing (Linux) | Install the FUSE 2 package of your distribution; `sudo modprobe fuse`. [Details](docs/PLATFORMS.md#mounting). |
| WinFsp missing (Windows) | Run the setup program again, or `redist\winfsp-<version>.msi` from the portable folder. |
| Mount fails | The output under the mounted list on the Mount tab has LTFS's own messages. `ltfs-gui-cli check` runs `ltfsck` on the tape. |

The Log tab keeps everything the app did; the same text is in the log file in the app's data folder.
