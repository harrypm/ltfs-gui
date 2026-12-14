# Installing LTFS Manager

Step by step for each system, from getting the program to the first mounted tape, then updating, uninstalling, and (for maintainers) publishing a release.

| System | How it is installed |
|---|---|
| [Windows 10/11 x64](#windows) | Setup program or portable zip. Both hold everything: the app, the LTFS core and the WinFsp installer. |
| [Linux](#linux) | AppImage (x86_64, aarch64) or `.deb` (Ubuntu 24.04, Debian 13), each with the LTFS core; or built from source. |
| [macOS](#macos) | Disk image (Apple Silicon or Intel) with the app and the LTFS core. Drive tools are not there yet on macOS. |

What works on which system, and what was tested, is in [PLATFORMS.md](PLATFORMS.md). What the app does is in [README_LTFS_GUI.md](../README_LTFS_GUI.md).

## Windows

### 1. Get a package

Releases of LTFS Manager are on the repository's [Releases page](https://github.com/harrypm/ltfs-gui/releases), tagged `gui-v<version>` (the tags starting with `v2.` are the LTFS core's and have no Windows files). Each has:

- `ltfs-gui-<version>-windows-x64-setup.exe`: the setup program
- `ltfs-gui-<version>-windows-x64-portable.zip`: the same files as a folder to unzip
- `SHA256SUMS.txt`: checksums of every package of the release

Builds newer than the latest release come from either of these:

- **A CI build.** On GitHub: Actions > CI > the newest green run > Artifacts > `ltfs-gui-windows-x64`. You need to be signed in to GitHub; artifacts are kept for 90 days.
- **Your own build.** See [Building](../README_LTFS_GUI.md#building): `packaging/windows/build-windows.sh` writes both files to `dist/`.

To check a download, compare with the checksum file:

```
certutil -hashfile ltfs-gui-<version>-windows-x64-setup.exe SHA256
```

The files are not code-signed, so Windows SmartScreen may show "Windows protected your PC" for a downloaded setup program: **More info > Run anyway**.

### 2a. Setup program

1. Run the setup program and accept the Administrator prompt.
2. Choose the parts:
   - **LTFS Manager** (always): the app, `ltfs-gui-cli`, and the LTFS core (`ltfs`, `mkltfs`, `ltfsck`).
   - **WinFsp**: needed to mount a tape as a drive letter. Skipped by itself when WinFsp is already installed.
   - **Tape drive in Explorer (agent)**: optional; see [step 5](#5-optional-the-explorer-agent).
3. Keep or change the folder (it always ends in `LTFS Manager`), then Install.

It adds a Start menu entry and an entry under Apps for uninstalling.

### 2b. Portable zip

1. Unzip it where you can write, for example `C:\Tools`. You get a folder `ltfs-gui-<version>-windows-x64`. Updates unpack the next version beside it.
2. If WinFsp is not installed, run `redist\winfsp-<version>.msi` from that folder once. The app says so when WinFsp is missing.
3. Start `ltfs-gui.exe`.

The app writes only its settings and logs outside the folder, in your user profile. The optional agent adds a logon task.

### 3. First start

- **Administrator prompt.** Windows lets only Administrators send commands to tape drives, and a tape mounted without them does not show up in Explorer. LTFS Manager therefore asks at every start. Settings > Administrator rights turns that off.
- **The drive needs a tape driver.** A drive that Device Manager shows under "Other devices" has none. LTFS Manager lists it, says why it cannot be used, and offers to install Windows' own LTO driver for it. By hand: Device Manager > the drive > Update driver > Browse my computer > Let me pick from a list > Tape drives, then an LTO drive entry (Windows' LTO entries all use the same driver, `ltotape`).
- **Other tape software.** A program that holds the drive (HPE StoreOpen's LTFS service, backup software) keeps everyone else out. Close it or stop its service, then Refresh.
- **Check.** The Status tab, or `ltfs-gui-cli self-test` in the program folder, shows the drive, the LTFS programs found, WinFsp, and anything missing.

### 4. First tape

1. Load a cartridge and wait until the status bar names it.
2. **Mount/Unmount** tab: the drive letter is `T:` unless taken. Tick **Mount read-only** for a tape you only want to read. **Mount Tape**.
3. Mounting takes a minute or more: the drive positions the tape and LTFS reads the index. Then `T:` is in Explorer under the tape's name. The files have a small x on their icons: they are marked *offline*, which stops Explorer from reading them (and winding the tape) for thumbnails and properties while you browse. Opening or copying a file reads it as usual.
4. Copy with the **Browser** tab rather than with Explorer where you can: it copies one file at a time, verifies each, shows the seek and transfer time per file, and can write hash files (SHA3-256 by default, `sha256sum` format) to check the tape with later.
5. **Unmount Selected** when done and wait for the message that the drive is free. LTFS writes the index to the tape at that moment; do not eject or power off before. Or right-click the tape's drive letter in Explorer > **Eject Tape**: it unmounts, waits for the index and ejects the cartridge.

A mounted tape stays mounted when LTFS Manager closes. The status bar and the drive list then say "Mounted by LTFS at T:".

### 5. Optional: the Explorer agent

Settings > **Tape drive in Explorer (agent)**, or the setup program's option. The agent is a tray program that starts at logon. It keeps the drive letter in Explorer at all times, labelled with the drive's state (no cartridge, not LTFS, mounted, read-only), and mounts an LTFS cartridge when it is loaded, with the options of the last mount. That also brings a tape back after a restart. The tray icon has Mount, Unmount and Eject.

### 6. Updating

Settings > **Updates** > **Check for Updates**, or `ltfs-gui-cli update check`. Nothing is checked unless you ask or turn on the check at start.

| Installed with | **Download and Install** does |
|---|---|
| Setup program | Downloads the new setup program, verifies it and starts it. Unmount tapes first: it refuses otherwise, because the LTFS program in use is among the files replaced. Settings are kept. |
| Portable zip | Downloads the zip, verifies it and unpacks it into a new folder beside the running one, then offers to start the new version. Delete the old folder when the new one works. |

Installing a newer setup program by hand over an older installation works the same way.

### 7. Uninstalling

Unmount tapes first.

- **Setup program:** Settings > Apps > LTFS Manager > Uninstall (or the Start menu entry). It removes the program folder, the shortcuts and the agent's logon task. WinFsp stays, because other programs may use it; remove it under Apps if you want.
- **Portable:** turn the agent off in Settings if you turned it on (or `ltfs-gui-cli agent uninstall`), then delete the folder.

Left behind on purpose: your settings (registry `HKEY_CURRENT_USER\Software\ltfs-gui`) and logs (`%LOCALAPPDATA%\ltfs-gui`). If LTFS Manager replaced another program's Explorer label for the drive letter, `ltfs-gui-cli drive-icon T: --restore` puts that back; run it before uninstalling.

## Linux

### Packages

From the [Releases page](https://github.com/harrypm/ltfs-gui/releases):

- **AppImage** for any distribution with glibc 2.36 or newer (Debian 12, Ubuntu 22.10 and later, Fedora, openSUSE, Arch): `ltfs-gui-<version>-linux-x86_64.AppImage`, or `-aarch64` for 64-bit ARM. Make it executable and start it:
  ```bash
  chmod +x ltfs-gui-*-linux-*.AppImage
  ./ltfs-gui-*-linux-*.AppImage
  ```
  Nothing is installed, and nothing else has to be: the AppImage carries the LTFS core (`ltfs`, `mkltfs`, `ltfsck`), Qt and every other library it loads, also the X11, font and TLS libraries that a minimal installation does not have, and fonts for a system without any. Only the C library (glibc) and the C++ runtime come from the system. Every build is run on bare Debian, Ubuntu, Fedora, openSUSE and Arch systems before it is published.

  Two things cannot be inside an AppImage, because they belong to the system: FUSE (the kernel's `/dev/fuse` and the helper `fusermount`, from the `fuse3` or `fuse` package) and the access to the drive of [step 4](#4-give-your-user-the-tape-drive). FUSE is needed to mount a tape; the Mount tab says what is missing. If the AppImage itself does not start because FUSE is missing, `./ltfs-gui-*.AppImage --appimage-extract-and-run` runs it without.

  The command line is in the AppImage too: `./ltfs-gui-*.AppImage cli self-test` (any `ltfs-gui-cli` command after `cli`), or make a link named `ltfs-gui-cli` that points at the AppImage.
- **.deb** for Ubuntu 24.04 (`ltfs-gui-<version>-ubuntu-24.04-amd64.deb`) or Debian 13 (`...-debian-13-amd64.deb`):
  ```bash
  sudo apt install ./ltfs-gui-<version>-ubuntu-24.04-amd64.deb
  sudo usermod -aG tape "$USER"    # then log out and in
  ```
  It installs the app and `ltfs-gui-cli` in `/usr/bin`, the LTFS core in `/usr/lib/ltfs-gui`, and the udev rule and `sg` module setting of step 4. Qt, ICU, libxml2 and the FUSE helper (`fuse3`) come from the distribution: `apt` installs them along, also with `--no-install-recommends`. Remove it with `sudo apt remove ltfs-gui`.

Then [check](#5-check) and [mount a first tape](#6-first-tape).

### From source

Built from source: the LTFS core with autotools, LTFS Manager with CMake. The steps below were run in fresh containers of Ubuntu 24.04, Debian 13, Fedora 45, openSUSE Tumbleweed and Arch ([results](PLATFORMS.md#tested-distributions)); mounting and a real drive were not part of those runs.

Qt 6.4 or newer is needed. Ubuntu 22.04 and Debian 11 ship an older one; see [PLATFORMS.md](PLATFORMS.md#what-it-needs).

### 1. Get the source and the build packages

```bash
git clone https://github.com/harrypm/ltfs-gui.git
cd ltfs-gui
sudo packaging/linux/install-build-deps.sh --core --run
```

The script knows Debian/Ubuntu, Fedora/RHEL, openSUSE and Arch. `--core` adds what the LTFS core needs, `--run` the FUSE 2 mount helper. For another distribution, [PLATFORMS.md](PLATFORMS.md#what-it-needs) lists the packages.

### 2. Build and install the LTFS core

```bash
./autogen.sh
./configure --disable-snmp
make -j"$(nproc)"
sudo make install
sudo ldconfig
```

This puts `ltfs`, `mkltfs` and `ltfsck` in `/usr/local/bin`. Leave out `--disable-snmp` if you want SNMP traps and have net-snmp's development package installed.

### 3. Build and install LTFS Manager

```bash
cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/gui
QT_QPA_PLATFORM=offscreen ctest --test-dir build/gui --output-on-failure
sudo cmake --install build/gui
```

This installs `ltfs-gui` and `ltfs-gui-cli` in `/usr/local/bin`, plus a menu entry and icon. To try it without installing, run `build/gui/ltfs-gui`.

### 4. Give your user the tape drive

```bash
# the SCSI generic driver, now and at every boot
sudo modprobe sg
sudo install -m 0644 packaging/linux/ltfs-gui-sg.conf /etc/modules-load.d/

# access for the group "tape"
getent group tape || sudo groupadd -r tape
sudo usermod -aG tape "$USER"
```

Log out and in again for the group to take effect. If the drive's `/dev/sg*` node is still root-only afterwards, also install the udev rule:

```bash
sudo install -m 0644 packaging/linux/60-ltfs-gui-tape.rules /etc/udev/rules.d/
sudo udevadm control --reload && sudo udevadm trigger --subsystem-match=scsi_generic
```

### 5. Check

```bash
ltfs-gui-cli self-test
```

It should list your drive without an access error, show the three LTFS programs, and end with `Mount prerequisites: ok`. Each thing that is missing is named with what to do about it.

### 6. First tape

Start **LTFS Manager** from the menu (or `ltfs-gui`). Load a cartridge, open **Mount/Unmount**, and **Mount Tape**: the tape appears as a folder under `~/LTFS`. Unmount there when done and wait until the app says the drive is free.

### Updating and uninstalling

- **Update:** `git pull`, then repeat steps 2 and 3. Settings > Updates (or `ltfs-gui-cli update check`) tells you when a newer version is published and opens its page; it does not replace a build you made yourself.
- **Uninstall:** `sudo xargs rm < build/gui/install_manifest.txt` removes LTFS Manager; `sudo make uninstall` in the source folder removes the LTFS core. Settings are in `~/.config/ltfs-gui`, logs in `~/.local/share/ltfs-gui`.

## macOS

What you get today: the app, the file browser and copier, the update check, a list of attached tape drives, and the LTFS core (`ltfs`, `mkltfs`, `ltfsck`, with the IOKit tape backend) inside the app. Not yet: the drive tools (status, cartridge memory, diagnostics, encryption), and a test with a real drive.

### Disk image

1. From the [Releases page](https://github.com/harrypm/ltfs-gui/releases): `ltfs-gui-<version>-macos-arm64.dmg` for Apple Silicon, `...-macos-x86_64.dmg` for Intel. macOS 15 or newer.
2. Open it and drag **LTFS Manager** to Applications.
3. The app is signed ad hoc, not with an Apple Developer ID, so the first start is refused. Allow it once: right-click the app, **Open**, then **Open** again (or System Settings > Privacy & Security > **Open Anyway**).
4. To mount tapes, install **macFUSE**. Its installer comes inside the app: the Mount tab shows **Install macFUSE...** while macFUSE is missing. Afterwards allow its system extension (System Settings > Privacy & Security, then restart). Everything else, also formatting and checking a tape, works without macFUSE. (macFUSE is its developer's software, passed on unchanged under its licence; a newer version is at https://macfuse.github.io.)

`/Applications/LTFS\ Manager.app/Contents/MacOS/ltfs-gui-cli self-test` says what is present.

### From source

```bash
brew install qtbase ninja
git clone https://github.com/harrypm/ltfs-gui.git
cd ltfs-gui
cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(brew --prefix qtbase)"
cmake --build build/gui
QT_QPA_PLATFORM=offscreen ctest --test-dir build/gui --output-on-failure
open build/gui/ltfs-gui.app
```

To mount tapes you also need:

- **macFUSE** from https://macfuse.github.io, with its system extension allowed in System Settings > Privacy & Security, and a restart.
- **The LTFS programs**, built from this repository as the [main README](../README.md#build-and-install-on-osx-macos) describes. With `ltfs`, `mkltfs` and `ltfsck` on `PATH`, or their folder set in Settings, Mount and Format use them.

`build/gui/ltfs-gui-cli self-test` says what is present. Both Intel and Apple Silicon build and pass the tests; the application is not signed or notarised.

## For maintainers: publishing a release

The update check in the app only sees published releases whose tag is `gui-v<version>`.

1. Set the version in `gui/VERSION` and commit it.
2. Tag that commit and push the tag:
   ```bash
   git tag "gui-v$(head -n 1 gui/VERSION)"
   git push origin "gui-v$(head -n 1 gui/VERSION)"
   ```
3. The workflow **Release LTFS Manager** (`.github/workflows/release-gui.yml`) starts on the tag. It stops if the tag and `gui/VERSION` differ. Otherwise it runs **Packages** (`.github/workflows/packages.yml`), which builds, tests and checks every package, each with the LTFS core inside: Windows (`packaging/windows/build-windows.sh`), the AppImages for x86_64 and aarch64 (`packaging/linux/build-appimage.sh`, in Debian 12), the `.deb` for Ubuntu 24.04 and Debian 13 (`packaging/linux/build-deb.sh`, then installed and tried in the same container) and the macOS disk images for arm64 and x86_64 (`packaging/macos/build-macos.sh`). It attaches all of them and one `SHA256SUMS.txt` to a **draft** release.
4. Open the draft on the Releases page, write the notes, and publish it. From then on installed copies find it.

Notes:

- **Packages** also runs on pushes to a `release/...` branch and by hand (Actions > Packages > Run workflow), so the recipes can be tried before a tag; the packages are kept as artifacts of the run. The CI job **Windows packages** runs the Windows build on every push.
- The workflow can also be started by hand for an existing tag (Actions > Release LTFS Manager > Run workflow), once the workflow file is on the default branch.
- Without GitHub Actions: each script builds its package into `dist/` on a machine of its kind (`build-windows.sh` in MSYS2 UCRT64, `build-appimage.sh` and `build-deb.sh` on Linux, `build-macos.sh` on a Mac); then `gh release create gui-v<version> dist/<packages> --draft`.
- The updater can be tried against a release list in a file before anything is published: see `LTFS_GUI_UPDATE_FEED` in [README_LTFS_GUI.md](../README_LTFS_GUI.md#gui-options-and-testing).
