<p align="center">
  <img src="gui/resources/ltfs-gui.png" alt="LTFS Manager" width="110">
</p>

<h1 align="center">LTFS Manager</h1>

<p align="center">
  LTO tape drives and LTFS tapes on Windows, Linux and macOS: mount a tape as a drive or folder, copy files on and off it safely, and look after the drive and the cartridge.
</p>

<p align="center">
  <a href="https://github.com/harrypm/ltfs-gui/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/harrypm/ltfs-gui?filter=gui-v*&label=release"></a>
  <a href="https://github.com/harrypm/ltfs-gui/actions/workflows/ci.yml"><img alt="CI" src="https://github.com/harrypm/ltfs-gui/actions/workflows/ci.yml/badge.svg?branch=master"></a>
  <img alt="Platforms" src="https://img.shields.io/badge/platforms-Windows%20%7C%20Linux%20%7C%20macOS-blue">
  <img alt="Qt 6" src="https://img.shields.io/badge/Qt-6.4%2B-41cd52">
  <a href="LICENSE"><img alt="License: BSD" src="https://img.shields.io/badge/license-BSD-blue.svg"></a>
</p>

<p align="center">
  <a href="https://github.com/harrypm/ltfs-gui/releases"><b>Download</b></a> ·
  <a href="QUICKSTART.md">Quick start</a> ·
  <a href="docs/INSTALL.md">Install</a> ·
  <a href="README_LTFS_GUI.md">User guide</a> ·
  <a href="docs/PLATFORMS.md">Platforms</a> ·
  <a href="README_LTFS_GUI.md#building">Building</a>
</p>

<p align="center">
  <img src="docs/images/ltfs-manager-browser.png" alt="LTFS Manager on Windows: the Browser tab, a project folder on the computer side and the same files on a mounted LTFS tape, with the tape-safe copier and its hash-file options below, and the drive light in the bottom bar" width="900">
</p>

---

## Summary

This repository holds two things:

- **LTFS Manager** (`gui/`): a Qt 6 desktop app and command line (`ltfs-gui-cli`) for LTO drives and LTFS tapes. It mounts, formats and checks tapes, copies files on and off them one at a time with verification and per-file seek and transfer times, and talks to the drive directly for status, cartridge memory (MAM), hardware encryption, compression and diagnostics.
- **The LTFS core** (`ltfs`, `mkltfs`, `ltfsck`): a fork of the reference implementation at [LinearTapeFileSystem/ltfs](https://github.com/LinearTapeFileSystem/ltfs), with a Windows build added (MinGW-w64, mounted through [WinFsp](https://github.com/winfsp/winfsp), with a Windows SCSI tape backend) and the fixes found on the way. LTFS Manager carries it in its Windows packages.

On Windows a tape becomes a drive letter (`T:` by default) that stays mounted when the window closes, and an optional tray agent keeps the drive in Explorer with its state and mounts a cartridge when it is loaded, also after a restart.

## Download

Releases of LTFS Manager are tagged `gui-v<version>` on the [releases page](https://github.com/harrypm/ltfs-gui/releases). The tags starting with `v2.` come from the LTFS core's history and have no LTFS Manager packages.

| System | Package |
|---|---|
| Windows 10 / 11, x64 | Setup program `ltfs-gui-<version>-windows-x64-setup.exe`, or the portable `...-portable.zip`. Both hold the app, the LTFS core and the WinFsp installer. |
| Linux x86_64 and arm64 | AppImage `ltfs-gui-<version>-linux-x86_64.AppImage` (or `-aarch64`) for any distribution with glibc 2.36 or newer, or the `.deb` for Ubuntu 24.04 or Debian 13. Both hold the app and the LTFS core. Other distributions: [build from source](docs/INSTALL.md#from-source). |
| macOS, Apple Silicon and Intel | Disk image `ltfs-gui-<version>-macos-arm64.dmg` (or `-x86_64`), macOS 15 or newer, with the app, the LTFS core and the macFUSE installer (mounting needs macFUSE: **Install macFUSE** on the Mount tab). The drive tools are not there yet on macOS ([details](docs/INSTALL.md#macos)). |

Each release has these packages and a `SHA256SUMS.txt` with their checksums. Builds newer than the latest release come from the CI artifacts or your own build: see [docs/INSTALL.md](docs/INSTALL.md#1-get-a-package). Installed copies check for updates when asked (Settings > Updates) and verify every download against its SHA-256.

## Screenshots

| | |
|:---:|:---:|
| <img src="docs/images/ltfs-manager-mount.png" alt="Mount/Unmount tab" width="440"><br>**Mount/Unmount**: drive letter or folder, when the index is written, read-only; mounted tapes stay mounted | <img src="docs/images/ltfs-manager-encryption.png" alt="Encryption tab" width="440"><br>**Encryption**: LTO hardware encryption (AES-256-GCM), keys, modes and the matching LTFS options |
| <img src="docs/images/ltfs-manager-format.png" alt="Format and Check tab" width="440"><br>**Format & Check**: `mkltfs`, unformat, `ltfsck` check, deep recovery and rollback | <img src="docs/images/ltfs-manager-mam.png" alt="MAM tab" width="440"><br>**MAM**: read and write cartridge memory attributes, summaries and reports |
| <img src="docs/images/ltfs-manager-diagnostics.png" alt="Diagnostics tab" width="440"><br>**Diagnostics**: drive and tape status, log pages, error counters, seek and read/write tests | <img src="docs/images/ltfs-manager-settings.png" alt="Settings tab" width="440"><br>**Settings**: theme, LTFS core folder, Administrator rights, the Explorer agent, updates |

The pictures show LTFS Manager 1.0.1 on Windows in its dark theme, with a simulated tape (LTFS's file backend) mounted at `X:` as demo content; its files were put there with LTFS Manager's own verified copy and a hash list. The bottom bar shows the drive light (green: connected; it flickers while the tape is read or written) and the drive's generation. They are made with `ltfs-gui --screenshots <folder>`, which saves every tab in the light and the dark theme.

## Documentation

| To | Read |
|---|---|
| install it and mount a first tape | [QUICKSTART.md](QUICKSTART.md) |
| install step by step, update, uninstall, publish a release | [docs/INSTALL.md](docs/INSTALL.md) |
| see what LTFS Manager does, its command line, how to build it | [README_LTFS_GUI.md](README_LTFS_GUI.md) |
| see what works on your system and what was tested | [docs/PLATFORMS.md](docs/PLATFORMS.md) |
| use or build the LTFS core by itself | the rest of this file |

The rest of this file is the LTFS core's README from upstream, corrected where this fork differs.

# About the LTFS core in this repository

The core follows upstream's `master` branch, which is used for version 2.5 development and is less settled than a release. Upstream's `v2.4-stable` branch has the stable code.

# What is the Linear Tape File System (LTFS)

The Linear Tape File System (LTFS) is a filesystem to mount a LTFS formatted tape in a tape drive. Once LTFS mounts a LTFS formatted tape as filesystem, user can access to the tape via filesystem API.

Objective of this project is being the reference implementation of the LTFS format Specifications in [SNIA](https://www.snia.org/tech_activities/standards/curr_standards/ltfs).

At this time, the target of this project to meet is the [LTFS format specifications 2.5](https://www.snia.org/sites/default/files/technical_work/LTFS/LTFS_Format_v2.5_Technical_Position.pdf).

## Supported Tape Drives

  | Vendor  | Drive Type              | Minimum F/W Level |
  |:-------:|:-----------------------:|:-----------------:|
  | IBM     | LTO5                    | B170              |
  | IBM     | LTO6                    | None              |
  | IBM     | LTO7                    | None              |
  | IBM     | LTO8                    | HB81              |
  | IBM     | LTO9                    | None              |
  | IBM     | TS1140                  | 3694              |
  | IBM     | TS1150                  | None              |
  | IBM     | TS1155                  | None              |
  | IBM     | TS1160                  | None              |
  | HP      | LTO5                    | T.B.D.            |
  | HP      | LTO6                    | T.B.D.            |
  | HP      | LTO7                    | T.B.D.            |
  | HP      | LTO8                    | T.B.D.            |
  | HP      | LTO9                    | T.B.D.            |
  | Quantum | LTO5 (Only Half Height) | T.B.D.            |
  | Quantum | LTO6 (Only Half Height) | T.B.D.            |
  | Quantum | LTO7 (Only Half Height) | T.B.D.            |
  | Quantum | LTO8 (Only Half Height) | T.B.D.            |
  | Quantum | LTO9 (Only Half Height) | T.B.D.            |

**Note**: Quantum LTO-5 drives require specific block size settings for optimal compatibility. See [Quantum LTO-5 Compatibility Notes](QUANTUM_LTO5_COMPATIBILITY.md) for details.

## LTFS Format Specifications

LTFS Format Specification is specified data placement, shape of index and names of extended attributes for LTFS. This specification is defined in [SNIA](https://www.snia.org/tech_activities/standards/curr_standards/ltfs) first and then it is forwarded to [ISO](https://www.iso.org/home.html) as ISO/IEC 20919 from version 2.2.

The table below show status of the LTFS format Specification

  | Version | Status of SNIA                                                                                                        | Status of ISO                                                        |
  |:-------:|:---------------------------------------------------------------------------------------------------------------------:|:--------------------------------------------------------------------:|
  | 2.2     | [Published](http://snia.org/sites/default/files/LTFS_Format_2.2.0_Technical_Position.pdf)                             | [Published as `20919:2016`](https://www.iso.org/standard/69458.html) |
  | 2.3.1   | [Published](https://www.snia.org/sites/default/files/technical_work/LTFS/LTFS_Format_2.3.1_TechPosition.PDF)          | -                                                                    |
  | 2.4     | [Published](https://www.snia.org/sites/default/files/technical_work/LTFS/LTFS_Format_2.4.0_TechPosition.pdf)          | -                                                                    |
  | 2.5.1   | [Published](https://www.snia.org/sites/default/files/technical-work/ltfs/release/SNIA-LTFS-Format-2-5-1-Standard.pdf) | [Published as `20919:2021`](https://www.iso.org/standard/80598.html) |

# How to use the LTFS (Quick start)

This section is for a person who already has a machine with the LTFS installed. Instructions on how to use the LTFS is also available on [Wiki](https://github.com/LinearTapeFileSystem/ltfs/wiki).

## Step1: List tape drives

`# ltfs -o device_list`

The output is as follows. You have 3 drives in this example and you can use "Device Name" field, like `/dev/sg43` in this case, as the argument of ltfs command to mount the tape drive.

```
50c4 LTFS14000I LTFS starting, LTFS version 2.4.0.0 (10022), log level 2.
50c4 LTFS14058I LTFS Format Specification version 2.4.0.
50c4 LTFS14104I Launched by "/home/piste/ltfsoss/bin/ltfs -o device_list".
50c4 LTFS14105I This binary is built for Linux (x86_64).
50c4 LTFS14106I GCC version is 4.8.5 20150623 (Red Hat 4.8.5-11).
50c4 LTFS17087I Kernel version: Linux version 3.10.0-514.10.2.el7.x86_64 (mockbuild@x86-039.build.eng.bos.redhat.com) (gcc version 4.8.5 20150623 (Red Hat 4.8.5-11) (GCC) ) #1 SMP Mon Feb 20 02:37:52 EST 2017 i386.
50c4 LTFS17089I Distribution: NAME="Red Hat Enterprise Linux Server".
50c4 LTFS17089I Distribution: Red Hat Enterprise Linux Server release 7.3 (Maipo).
50c4 LTFS17089I Distribution: Red Hat Enterprise Linux Server release 7.3 (Maipo).
50c4 LTFS17085I Plugin: Loading "sg" tape backend.
Tape Device list:.
Device Name = /dev/sg43, Vender ID = IBM    , Product ID = ULTRIUM-TD5    , Serial Number = 9A700L0077, Product Name = [ULTRIUM-TD5] .
Device Name = /dev/sg38, Vender ID = IBM    , Product ID = ULT3580-TD6    , Serial Number = 00013B0119, Product Name = [ULT3580-TD6] .
Device Name = /dev/sg37, Vender ID = IBM    , Product ID = ULT3580-TD7    , Serial Number = 00078D00C2, Product Name = [ULT3580-TD7] .
```

## Step2: Format a tape

As described in the LTFS format specifications, LTFS uses the partition feature of the tape drive. This means you can't use a tape just after you purchase a tape. You need format the tape before using it on LTFS.

To format a tape, you can use `mkltfs` command like

`# mkltfs -d 9A700L0077`

In this case, `mkltfs` tries to format a tape in the tape drive `9A700L0077`. You can use the device name `/dev/sg43` instead.

## Step3: Mount a tape through a tape drive

After you prepared a formatted tape, you can mount it through a tape drive like

`# ltfs -o devname=9A700L0077 /ltfs`

In this command, the ltfs command will try to mount the tape in the tape drive `9A700L0077` to `/ltfs` directory. Of course, you can use a device name `/dev/sg43` instead.

If the mount process is successfully done, you can access to the LTFS tape through `/ltfs` directory.

You must not touch any `st` devices while ltfs is mounting a tape.

## Step4: Unmount the tape drive

You can use following command when you want to unmount the tape. The ltfs command try to write the current meta-data to the tape and close the tape cleanly.

`# umount /ltfs`

One thing you need to pay attention to here is, that the unmount command continues to work in the background after it returns. It just initiates a trigger to notify the the ltfs command of the unmount request. Actual unmount is completed when the ltfs command is finished.

## The `ltfs_ordered_copy` utility

The [`ltfs_ordered_copy`](https://github.com/LinearTapeFileSystem/ltfs/wiki/ltfs_ordered_copy) is a program to copy files from source to destination with LTFS  order  optimization.

It is written in python and it can work with both python2 and python3 (Python 2.7 or later is strongly recommended). You need to install the `pyxattr` module for both python2 and python3.

# Building the LTFS from this GitHub project

These instructions will get a copy of the project up and running on your local machine for development and testing purposes.

## Prerequisites for build

### System Requirements

- Linux kernel 2.6 or later with FUSE support
- GCC 4.8 or later (or Clang)
- Python only for the `ltfs_ordered_copy` utility
- Tape drive with SCSI Generic (sg) support

### Required Dependencies

Before building LTFS, you need to install the following dependencies.

On Debian/Ubuntu, Fedora/RHEL, openSUSE and Arch, `sudo packaging/linux/install-build-deps.sh --core` installs them in one step (`--run` adds the FUSE 2 mount helper, and without `--core` it installs only what LTFS Manager needs). The commands below do the same by hand.

#### Ubuntu/Debian/Linux Mint Systems

```bash
# Update package list
sudo apt update

# Install build tools
sudo apt install build-essential autotools-dev automake libtool pkg-config

# Install core dependencies
sudo apt install libfuse-dev libxml2-dev uuid-dev libicu-dev

# Install ICU development tools
sudo apt install icu-devtools libicu-dev

# Install additional required libraries
sudo apt install libpthread-stubs0-dev

# Install SNMP support (optional but recommended)
sudo apt install libsnmp-dev

# For Ubuntu 20.04/22.04 and Debian 10/11 - fix missing icu-config
sudo apt install libicu-dev
# If icu-config is still missing, create a dummy:
if ! command -v icu-config &> /dev/null; then
    echo '#!/bin/bash' | sudo tee /usr/local/bin/icu-config
    echo 'pkg-config "$@" icu-i18n icu-uc icu-io' | sudo tee -a /usr/local/bin/icu-config
    sudo chmod +x /usr/local/bin/icu-config
fi
```

#### RHEL/CentOS/Rocky Linux/Fedora Systems

```bash
# For RHEL 8/CentOS 8/Rocky Linux
sudo dnf groupinstall "Development Tools"
sudo dnf install autoconf automake libtool pkgconfig
sudo dnf install fuse-devel libxml2-devel libuuid-devel libicu-devel
sudo dnf install net-snmp-devel
# genrb (ICU's resource compiler) is in its own package
sudo dnf install icu

# For CentOS 7 (older)
sudo yum groupinstall "Development Tools"
sudo yum install autoconf automake libtool pkgconfig
sudo yum install fuse-devel libxml2-devel libuuid-devel libicu-devel
sudo yum install net-snmp-devel

# For Fedora (latest)
sudo dnf groupinstall "Development Tools" "Development Libraries"
sudo dnf install autoconf automake libtool pkgconfig
sudo dnf install fuse-devel libxml2-devel libuuid-devel libicu-devel
sudo dnf install net-snmp-devel
# genrb is in "icu"; ICU's pkgdata compiles the message bundles with Fedora's
# hardening flags, which come with redhat-rpm-config
sudo dnf install icu redhat-rpm-config
```

#### ArchLinux

```bash
sudo pacman -S base-devel autoconf automake libtool pkgconfig
sudo pacman -S fuse2 libxml2 util-linux-libs icu
sudo pacman -S net-snmp
```

### Minimum Version Requirements

- **FUSE**: >= 2.6.0
- **libxml2**: >= 2.6.16
- **UUID library**: >= 1.36 (Linux), >= 1.6 (macOS)
- **ICU**: >= 0.21
- **net-snmp**: >= 5.3 (optional)

## Build and install on Linux

### Step 1: Prepare the Build Environment

```bash
# Clone the repository (if not already done)
git clone https://github.com/harrypm/ltfs-gui.git
cd ltfs-gui

# Generate configure script
./autogen.sh
```

### Step 2: Configure the Build

```bash
# Basic configuration
./configure

# Or with custom options:
./configure --prefix=/usr/local --enable-lintape

# For systems without SNMP (like macOS):
./configure --disable-snmp

# For debug build:
./configure --enable-debug
```

**Common configure options:**
- `--prefix=PATH`: Installation prefix (default: /usr/local)
- `--enable-lintape`: Enable IBM lin_tape driver support
- `--disable-snmp`: Disable SNMP support
- `--enable-debug`: Compile with debug symbols
- `--enable-fast`: Enable optimizations
- `--help`: Show all options

### Step 3: Build

```bash
# Build using all available CPU cores
make -j$(nproc)

# Or build with single thread (if errors occur)
make
```

### Step 4: Install

```bash
# Install to system
sudo make install

# Update library cache
sudo ldconfig -v
```

### Step 5: Post-Installation Setup

#### 1. Set up user permissions

```bash
# Add your user to the tape group
sudo usermod -a -G tape $USER

# Create tape group if it doesn't exist
if ! getent group tape > /dev/null; then
    sudo groupadd tape
    sudo usermod -a -G tape $USER
fi

# Log out and back in for changes to take effect
```

#### 2. Verify installation

```bash
# Check LTFS version
ltfs --version

# Check available commands
which ltfs mkltfs

# List tape drives (requires tape drive connected)
ltfs -o device_list
```

#### 3. Build and install LTFS Manager (optional)

The desktop app and its command line, `ltfs-gui` and `ltfs-gui-cli`. Needs Qt 6.4 or newer; `packaging/linux/install-build-deps.sh` installs it.

```bash
cmake -S gui -B build/gui -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/gui
sudo cmake --install build/gui

# what it found: drives, the LTFS programs, anything missing for mounting
ltfs-gui-cli self-test
```

[docs/INSTALL.md](docs/INSTALL.md#linux) has the whole sequence, including access to the drive.

## Troubleshooting Common Issues

### FUSE Issues

#### Problem: "fuse: failed to open /dev/fuse: Permission denied"

**Solution:**
```bash
# Check if FUSE is loaded
lsmod | grep fuse

# Load FUSE module if not loaded
sudo modprobe fuse

# Add to auto-load at boot
echo 'fuse' | sudo tee -a /etc/modules

# Check FUSE device permissions
ls -la /dev/fuse

# Fix permissions if needed
sudo chmod 666 /dev/fuse
```

#### Problem: "configure: error: Package requirements (fuse >= 2.6.0) were not met"

**Solution:**
```bash
# Ubuntu/Debian
sudo apt install libfuse-dev

# RHEL/CentOS/Fedora
sudo dnf install fuse-devel  # or yum install fuse-devel

# Verify FUSE version
pkg-config --modversion fuse
```

### ICU Issues

#### Problem: "icu-config not found" or "ICU not detected"

**Solution for Ubuntu 20.04+/Debian 10+:**
```bash
# Install ICU development package
sudo apt install libicu-dev icu-devtools

# Create dummy icu-config if still missing
if ! command -v icu-config &> /dev/null; then
    cat << 'EOF' | sudo tee /usr/local/bin/icu-config
#!/bin/bash
pkg-config "$@" icu-i18n icu-uc icu-io
EOF
    sudo chmod +x /usr/local/bin/icu-config
fi

# Verify ICU
pkg-config --modversion icu-i18n
```

**Solution for RHEL/CentOS:**
```bash
# Install ICU
sudo dnf install libicu-devel  # or yum install libicu-devel

# Set PKG_CONFIG_PATH if needed
export PKG_CONFIG_PATH="/usr/lib64/pkgconfig:$PKG_CONFIG_PATH"
```

### Tape Device Issues

#### Problem: "No tape drives found" or permission errors

**Solution:**
```bash
# Check for SCSI tape devices
ls -la /dev/st* /dev/nst* /dev/sg*

# Check tape device permissions
ls -la /dev/sg*

# Add user to tape group (if not done already)
sudo usermod -a -G tape $USER

# Set proper udev rules for tape devices
echo 'SUBSYSTEM=="scsi_generic", GROUP="tape", MODE="0664"' | sudo tee /etc/udev/rules.d/60-tape.rules
echo 'SUBSYSTEM=="scsi_tape", GROUP="tape", MODE="0664"' | sudo tee -a /etc/udev/rules.d/60-tape.rules

# Reload udev rules
sudo udevadm control --reload-rules
sudo udevadm trigger
```

### Build Issues

#### Problem: "genrb not found" or "pkgdata not found"

**Solution:**
```bash
# Ubuntu/Debian
sudo apt install icu-devtools

# RHEL/CentOS/Fedora, openSUSE: the tools are in "icu", not in libicu-devel
sudo dnf install icu

# Verify tools are available
which genrb pkgdata
```

#### Problem: "cannot read spec file '/usr/lib/rpm/redhat/redhat-hardened-cc1'" (Fedora)

ICU's `pkgdata` compiles the message bundles with the distribution's hardening flags.

**Solution:**
```bash
sudo dnf install redhat-rpm-config
```

#### Problem: "undefined reference to `ures_getStringByKey_...'" or "`ucnv_fromUChars_...'" when linking libltfs

The link line has `-licui18n` without `-licuuc` (Arch, openSUSE). This fork's `configure.ac` asks for both; run `./autogen.sh` and `./configure` again after updating the source.

#### Problem: Compilation errors with newer GCC

**Solution:**
```bash
# Use older GCC version if available
sudo apt install gcc-8 g++-8  # Ubuntu/Debian
export CC=gcc-8
export CXX=g++-8
./configure

# Or disable specific warnings
export CFLAGS="-Wno-error=stringop-truncation"
./configure
```

### LTFS Manager Issues

#### Problem: the app does not find the drive, the LTFS programs, or cannot mount

**Solution:**
```bash
# Prints the drives with any access error, where ltfs/mkltfs/ltfsck were
# found, and what is missing for mounting, each with what to do about it
ltfs-gui-cli self-test
```

[QUICKSTART.md](QUICKSTART.md#when-something-does-not-work) lists the usual causes.

### Runtime Issues

#### Problem: "ltfs: command not found" after installation

**Solution:**
```bash
# Check installation location
which ltfs || echo "Not in PATH"

# Add to PATH if installed in /usr/local
echo 'export PATH="/usr/local/bin:$PATH"' >> ~/.bashrc
source ~/.bashrc

# Or create symlinks
sudo ln -sf /usr/local/bin/ltfs /usr/bin/ltfs
sudo ln -sf /usr/local/bin/mkltfs /usr/bin/mkltfs
```

#### Problem: "error while loading shared libraries"

**Solution:**
```bash
# Update library cache
sudo ldconfig -v

# Add library path if needed
echo '/usr/local/lib' | sudo tee -a /etc/ld.so.conf
sudo ldconfig

# Or set LD_LIBRARY_PATH
export LD_LIBRARY_PATH="/usr/local/lib:$LD_LIBRARY_PATH"
```

## Testing the Installation

```bash
# Test basic functionality
ltfs --version
mkltfs --help

# Test device detection (with tape drive connected)
ltfs -o device_list

# LTFS Manager (if installed): drives, LTFS programs and mount prerequisites
ltfs-gui-cli self-test
```

### Buildable Linux distributions

This fork's CI builds the core on Ubuntu 22.04 and 24.04, Debian 13, Fedora, openSUSE Tumbleweed and Arch, and formats a simulated tape with it ([docs/PLATFORMS.md](docs/PLATFORMS.md#tested-distributions)). The table below is upstream's.

  | Dist                               | Arch    | Status                                                                                                                           |
  |:----------------------------------:|:-------:|:--------------------------------------------------------------------------------------------------------------------------------:|
  | RHEL 8                             | x86\_64 | OK - Not checked automatically                                                                                                   |
  | RHEL 8                             | ppc64le | OK - Not checked automatically                                                                                                   |
  | CentOS 8 (Rocky Linux)             | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-centos8.yml/badge.svg)        |
  | CentOS 8 (Rocky Linux)             | ppc64le | OK - Not checked automatically                                                                                                   |
  | Fedora 28                          | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-fedora28.yml/badge.svg)       |
  | Ubuntu 16.04 LTS                   | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-ubuntu-xeneal.yml/badge.svg) |
  | Ubuntu 16.04 LTS                   | ppc64le | OK - Not checked automatically                                                                                                   |
  | Ubuntu 18.04 LTS                   | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-ubuntu-bionic.yml/badge.svg) |
  | Ubuntu 18.04 LTS                   | ppc64le | OK - Not checked automatically                                                                                                   |
  | Ubuntu 20.04 LTS (Need icu-config) | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-ubuntu-focal.yml/badge.svg) |
  | Debian 9                           | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-debian9.yml/badge.svg)        |
  | Debian 10 (Need icu-config)        | x86\_64 | ![GH Action status](https://github.com/LinearTapeFileSystem/ltfs/actions/workflows/build-debian10.yml/badge.svg)       |
  | ArchLinux 2018.08.01               | x86\_64 | OK - Not checked automatically                                                                                                   |
  | ArchLinux 2018.12.31 (rolling)     | x86\_64 | OK - Not checked automatically                                                                                                   |

Currently, automatic build checking is working on GitHub Actions and Travis CI.

For Ubuntu20.04 and Debian10, dummy `icu-config` is needed in the build machine. See Issue [#153](https://github.com/LinearTapeFileSystem/ltfs/issues/153).

## Build on Windows

The core builds for Windows in an MSYS2 UCRT64 shell (MinGW-w64), against WinFsp's FUSE headers, and is mounted as a drive letter through WinFsp. `packaging/windows/build-core.sh` builds it and stages `ltfs.exe`, `mkltfs.exe`, `ltfsck.exe`, the plugins and message files as one relocatable folder; `packaging/windows/build-windows.sh` builds that together with LTFS Manager into the portable zip and the setup program. What is needed is listed in [README_LTFS_GUI.md](README_LTFS_GUI.md#building).

## Build and install on OSX (macOS)

### Recent Homebrew system setup

Before build on macOS, you need to configure the environment like below.

```
export ICU_PATH="/usr/local/opt/icu4c/bin"
export LIBXML2_PATH="/usr/local/opt/libxml2/bin"
export PKG_CONFIG_PATH="/usr/local/opt/icu4c/lib/pkgconfig:/usr/local/opt/libxml2/lib/pkgconfig"
export PATH="$PATH:$ICU_PATH:$LIBXML2_PATH"
```

### Old Homebrew system setup
Before build on OSX (macOS), some include path adjustment is required.

```
brew link --force icu4c
brew link --force libxml2
```

### Building LTFS
On OSX (macOS), snmp cannot be supported, you need to disable it on configure script. And may be, you need to specify LDFLAGS while running configure script to link some required frameworks, CoreFundation and IOKit.

```
./autogen.sh
LDFLAGS="-framework CoreFoundation -framework IOKit" ./configure --disable-snmp
make
make install
```

`./configure --help` shows various options for build and install.

#### Buildable macOS systems

  | OS            | Xcode | Package system | Status                                                                                                                                |
  |:-------------:|:-----:|:--------------:|:-------------------------------------------------------------------------------------------------------------------------------------:|
  | macOS 10.14.6 | 11.3  | Homebrew       | OK - Not checked automatically                                                                                                        |
  | macOS 10.15   | 12.4  | Homebrew       | OK - Not checked automatically                                                                                                        |
  | macOS 11      | 12.4  | Homebrew       | OK - Not checked automatically                                                                                                        |

## Build and install on FreeBSD

Note that on FreeBSD, the usual 3rd party man directory is /usr/local/man. Configure defaults to using /usr/local/share/man.  So, override it on the command line to avoid having man pages put in the wrong place.

```
./autogen.sh
./configure --prefix=/usr/local --mandir=/usr/local/man
make
make install
```

#### Buildable versions

  | Version | Arch    | Status                         |
  |:-------:|:-------:|:------------------------------:|
  | 11      | x86\_64 | OK - Not checked automatically |
  | 12      | x86\_64 | OK - Not checked automatically |

### Build and install on NetBSD

```
./autogen.sh
./configure
make
make install
```

#### Buildable versions

  | Version | Arch  | Status                         |
  |:-------:|:-----:|:------------------------------:|
  | 8.1     | amd64 | OK - Not checked automatically |
  | 8.0     | i386  | OK - Not checked automatically |
  | 7.2     | amd64 | OK - Not checked automatically |

## Contributing

Please read [CONTRIBUTING.md](.github/CONTRIBUTING.md) for details on our code of conduct, and the process for submitting pull requests to us.

## License

This project is licensed under the BSD License - see the [LICENSE](LICENSE) file for details
