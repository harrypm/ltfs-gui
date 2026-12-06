# Legacy tkinter GUI: screenshot reference

Every tab, sub-tab and pop-up window of the Python/tkinter `ltfs_gui.py` at commit `2f54455` (the last tkinter version), in all five of its themes, on Linux and Windows. This is the parity reference for the Qt6 port.

- **Linux:** Ubuntu 24.04 container, Tk 8.6.14, Xvfb, no window manager (client area only). `gsettings` installed, as on GNOME/Cinnamon/Mint desktops.
- **Windows:** Windows 10, Python 3.12, Tk 8.6, captured with PrintWindow (title bar included).
- **State:** a fresh launch with no tape drive present, so drive lists are empty. Default 800x600 window, plus Light at the window's natural size (`light-natural-size`).
- **Regenerate:** `git show 2f54455:ltfs_gui.py > /tmp/ltfs_gui.py`, then `python3 capture_legacy_screenshots.py /tmp/ltfs_gui.py screenshots --natural-size light` (on Linux under `xvfb-run`). The harness only selects tabs in-process; it sends no keys or clicks.

## Legacy bugs these captures show

1. **System Default theme crashes when `gsettings` exists** (every GNOME/Cinnamon/Mint desktop, and Windows with MSYS2 on PATH): `apply_selected_theme()` raises `KeyError: 'tab_active'`, because `detect_system_colors()` returns a dict without `tab_active`/`button_hover`. The `system` screenshots show the half-applied result.
2. **The default 800x600 window cuts off content.** The bottom bar (tape status, theme dropdown, Auto-Detect, Dark Mode) is never visible, and Diagnostics loses half its buttons and the results box. The natural size is about 976x1250 on Windows.
3. **Tab labels are clipped on Linux** at 800 px (`Tape Drive`, `Mount/Unmoun`, `Log`).
4. **The permission dialog mis-formats the device list** (`•` on its own line, then `/dev/st0  • /dev/nst0`). Here the dialog is fed example devices; it only opens when access fails.
5. **Emoji in labels render as boxes on Linux Tk** (Mount Tape button).
6. **Compression Modes offers five modes, but only on/off reaches the drive:** Default, High, Fast and Legacy all run `mt compression 1`; None runs `mt compression 0` (LTO hardware compression is on/off).

## Views

Each view shows Linux and Windows in the Light theme, then links to the other themes.

### Tape Drives

| Linux (Light) | Windows (Light) |
|---|---|
| ![Tape Drives](screenshots/linux/light/01_Tape-Drives.png) | ![Tape Drives](screenshots/windows/light/01_Tape-Drives.png) |

Other themes: [linux system](screenshots/linux/system/01_Tape-Drives.png) · [linux dark](screenshots/linux/dark/01_Tape-Drives.png) · [linux blue_dark](screenshots/linux/blue_dark/01_Tape-Drives.png) · [linux high_contrast](screenshots/linux/high_contrast/01_Tape-Drives.png) · [linux light-natural-size](screenshots/linux/light-natural-size/01_Tape-Drives.png) · [windows system](screenshots/windows/system/01_Tape-Drives.png) · [windows dark](screenshots/windows/dark/01_Tape-Drives.png) · [windows blue_dark](screenshots/windows/blue_dark/01_Tape-Drives.png) · [windows high_contrast](screenshots/windows/high_contrast/01_Tape-Drives.png) · [windows light-natural-size](screenshots/windows/light-natural-size/01_Tape-Drives.png)

### Mount/Unmount

| Linux (Light) | Windows (Light) |
|---|---|
| ![Mount/Unmount](screenshots/linux/light/02_MountUnmount.png) | ![Mount/Unmount](screenshots/windows/light/02_MountUnmount.png) |

Other themes: [linux system](screenshots/linux/system/02_MountUnmount.png) · [linux dark](screenshots/linux/dark/02_MountUnmount.png) · [linux blue_dark](screenshots/linux/blue_dark/02_MountUnmount.png) · [linux high_contrast](screenshots/linux/high_contrast/02_MountUnmount.png) · [linux light-natural-size](screenshots/linux/light-natural-size/02_MountUnmount.png) · [windows system](screenshots/windows/system/02_MountUnmount.png) · [windows dark](screenshots/windows/dark/02_MountUnmount.png) · [windows blue_dark](screenshots/windows/blue_dark/02_MountUnmount.png) · [windows high_contrast](screenshots/windows/high_contrast/02_MountUnmount.png) · [windows light-natural-size](screenshots/windows/light-natural-size/02_MountUnmount.png)

### Compression Modes

| Linux (Light) | Windows (Light) |
|---|---|
| ![Compression Modes](screenshots/linux/light/03_Compression-Modes.png) | ![Compression Modes](screenshots/windows/light/03_Compression-Modes.png) |

Other themes: [linux system](screenshots/linux/system/03_Compression-Modes.png) · [linux dark](screenshots/linux/dark/03_Compression-Modes.png) · [linux blue_dark](screenshots/linux/blue_dark/03_Compression-Modes.png) · [linux high_contrast](screenshots/linux/high_contrast/03_Compression-Modes.png) · [linux light-natural-size](screenshots/linux/light-natural-size/03_Compression-Modes.png) · [windows system](screenshots/windows/system/03_Compression-Modes.png) · [windows dark](screenshots/windows/dark/03_Compression-Modes.png) · [windows blue_dark](screenshots/windows/blue_dark/03_Compression-Modes.png) · [windows high_contrast](screenshots/windows/high_contrast/03_Compression-Modes.png) · [windows light-natural-size](screenshots/windows/light-natural-size/03_Compression-Modes.png)

### Format Tape

| Linux (Light) | Windows (Light) |
|---|---|
| ![Format Tape](screenshots/linux/light/04_Format-Tape.png) | ![Format Tape](screenshots/windows/light/04_Format-Tape.png) |

Other themes: [linux system](screenshots/linux/system/04_Format-Tape.png) · [linux dark](screenshots/linux/dark/04_Format-Tape.png) · [linux blue_dark](screenshots/linux/blue_dark/04_Format-Tape.png) · [linux high_contrast](screenshots/linux/high_contrast/04_Format-Tape.png) · [linux light-natural-size](screenshots/linux/light-natural-size/04_Format-Tape.png) · [windows system](screenshots/windows/system/04_Format-Tape.png) · [windows dark](screenshots/windows/dark/04_Format-Tape.png) · [windows blue_dark](screenshots/windows/blue_dark/04_Format-Tape.png) · [windows high_contrast](screenshots/windows/high_contrast/04_Format-Tape.png) · [windows light-natural-size](screenshots/windows/light-natural-size/04_Format-Tape.png)

### Status

| Linux (Light) | Windows (Light) |
|---|---|
| ![Status](screenshots/linux/light/05_Status.png) | ![Status](screenshots/windows/light/05_Status.png) |

Other themes: [linux system](screenshots/linux/system/05_Status.png) · [linux dark](screenshots/linux/dark/05_Status.png) · [linux blue_dark](screenshots/linux/blue_dark/05_Status.png) · [linux high_contrast](screenshots/linux/high_contrast/05_Status.png) · [linux light-natural-size](screenshots/linux/light-natural-size/05_Status.png) · [windows system](screenshots/windows/system/05_Status.png) · [windows dark](screenshots/windows/dark/05_Status.png) · [windows blue_dark](screenshots/windows/blue_dark/05_Status.png) · [windows high_contrast](screenshots/windows/high_contrast/05_Status.png) · [windows light-natural-size](screenshots/windows/light-natural-size/05_Status.png)

### Diagnostics

| Linux (Light) | Windows (Light) |
|---|---|
| ![Diagnostics](screenshots/linux/light/06_Diagnostics.png) | ![Diagnostics](screenshots/windows/light/06_Diagnostics.png) |

Other themes: [linux system](screenshots/linux/system/06_Diagnostics.png) · [linux dark](screenshots/linux/dark/06_Diagnostics.png) · [linux blue_dark](screenshots/linux/blue_dark/06_Diagnostics.png) · [linux high_contrast](screenshots/linux/high_contrast/06_Diagnostics.png) · [linux light-natural-size](screenshots/linux/light-natural-size/06_Diagnostics.png) · [windows system](screenshots/windows/system/06_Diagnostics.png) · [windows dark](screenshots/windows/dark/06_Diagnostics.png) · [windows blue_dark](screenshots/windows/blue_dark/06_Diagnostics.png) · [windows high_contrast](screenshots/windows/high_contrast/06_Diagnostics.png) · [windows light-natural-size](screenshots/windows/light-natural-size/06_Diagnostics.png)

### MAM > Read MAM

| Linux (Light) | Windows (Light) |
|---|---|
| ![MAM > Read MAM](screenshots/linux/light/07_MAM_Read-MAM.png) | ![MAM > Read MAM](screenshots/windows/light/07_MAM_Read-MAM.png) |

Other themes: [linux system](screenshots/linux/system/07_MAM_Read-MAM.png) · [linux dark](screenshots/linux/dark/07_MAM_Read-MAM.png) · [linux blue_dark](screenshots/linux/blue_dark/07_MAM_Read-MAM.png) · [linux high_contrast](screenshots/linux/high_contrast/07_MAM_Read-MAM.png) · [linux light-natural-size](screenshots/linux/light-natural-size/07_MAM_Read-MAM.png) · [windows system](screenshots/windows/system/07_MAM_Read-MAM.png) · [windows dark](screenshots/windows/dark/07_MAM_Read-MAM.png) · [windows blue_dark](screenshots/windows/blue_dark/07_MAM_Read-MAM.png) · [windows high_contrast](screenshots/windows/high_contrast/07_MAM_Read-MAM.png) · [windows light-natural-size](screenshots/windows/light-natural-size/07_MAM_Read-MAM.png)

### MAM > Write MAM

| Linux (Light) | Windows (Light) |
|---|---|
| ![MAM > Write MAM](screenshots/linux/light/08_MAM_Write-MAM.png) | ![MAM > Write MAM](screenshots/windows/light/08_MAM_Write-MAM.png) |

Other themes: [linux system](screenshots/linux/system/08_MAM_Write-MAM.png) · [linux dark](screenshots/linux/dark/08_MAM_Write-MAM.png) · [linux blue_dark](screenshots/linux/blue_dark/08_MAM_Write-MAM.png) · [linux high_contrast](screenshots/linux/high_contrast/08_MAM_Write-MAM.png) · [linux light-natural-size](screenshots/linux/light-natural-size/08_MAM_Write-MAM.png) · [windows system](screenshots/windows/system/08_MAM_Write-MAM.png) · [windows dark](screenshots/windows/dark/08_MAM_Write-MAM.png) · [windows blue_dark](screenshots/windows/blue_dark/08_MAM_Write-MAM.png) · [windows high_contrast](screenshots/windows/high_contrast/08_MAM_Write-MAM.png) · [windows light-natural-size](screenshots/windows/light-natural-size/08_MAM_Write-MAM.png)

### MAM > MAM Info

| Linux (Light) | Windows (Light) |
|---|---|
| ![MAM > MAM Info](screenshots/linux/light/09_MAM_MAM-Info.png) | ![MAM > MAM Info](screenshots/windows/light/09_MAM_MAM-Info.png) |

Other themes: [linux system](screenshots/linux/system/09_MAM_MAM-Info.png) · [linux dark](screenshots/linux/dark/09_MAM_MAM-Info.png) · [linux blue_dark](screenshots/linux/blue_dark/09_MAM_MAM-Info.png) · [linux high_contrast](screenshots/linux/high_contrast/09_MAM_MAM-Info.png) · [linux light-natural-size](screenshots/linux/light-natural-size/09_MAM_MAM-Info.png) · [windows system](screenshots/windows/system/09_MAM_MAM-Info.png) · [windows dark](screenshots/windows/dark/09_MAM_MAM-Info.png) · [windows blue_dark](screenshots/windows/blue_dark/09_MAM_MAM-Info.png) · [windows high_contrast](screenshots/windows/high_contrast/09_MAM_MAM-Info.png) · [windows light-natural-size](screenshots/windows/light-natural-size/09_MAM_MAM-Info.png)

### Theme > Select Theme

| Linux (Light) | Windows (Light) |
|---|---|
| ![Theme > Select Theme](screenshots/linux/light/10_Theme_Select-Theme.png) | ![Theme > Select Theme](screenshots/windows/light/10_Theme_Select-Theme.png) |

Other themes: [linux system](screenshots/linux/system/10_Theme_Select-Theme.png) · [linux dark](screenshots/linux/dark/10_Theme_Select-Theme.png) · [linux blue_dark](screenshots/linux/blue_dark/10_Theme_Select-Theme.png) · [linux high_contrast](screenshots/linux/high_contrast/10_Theme_Select-Theme.png) · [linux light-natural-size](screenshots/linux/light-natural-size/10_Theme_Select-Theme.png) · [windows system](screenshots/windows/system/10_Theme_Select-Theme.png) · [windows dark](screenshots/windows/dark/10_Theme_Select-Theme.png) · [windows blue_dark](screenshots/windows/blue_dark/10_Theme_Select-Theme.png) · [windows high_contrast](screenshots/windows/high_contrast/10_Theme_Select-Theme.png) · [windows light-natural-size](screenshots/windows/light-natural-size/10_Theme_Select-Theme.png)

### Theme > Preview > Sample Tab

| Linux (Light) | Windows (Light) |
|---|---|
| ![Theme > Preview > Sample Tab](screenshots/linux/light/11_Theme_Preview_Sample-Tab.png) | ![Theme > Preview > Sample Tab](screenshots/windows/light/11_Theme_Preview_Sample-Tab.png) |

Other themes: [linux system](screenshots/linux/system/11_Theme_Preview_Sample-Tab.png) · [linux dark](screenshots/linux/dark/11_Theme_Preview_Sample-Tab.png) · [linux blue_dark](screenshots/linux/blue_dark/11_Theme_Preview_Sample-Tab.png) · [linux high_contrast](screenshots/linux/high_contrast/11_Theme_Preview_Sample-Tab.png) · [linux light-natural-size](screenshots/linux/light-natural-size/11_Theme_Preview_Sample-Tab.png) · [windows system](screenshots/windows/system/11_Theme_Preview_Sample-Tab.png) · [windows dark](screenshots/windows/dark/11_Theme_Preview_Sample-Tab.png) · [windows blue_dark](screenshots/windows/blue_dark/11_Theme_Preview_Sample-Tab.png) · [windows high_contrast](screenshots/windows/high_contrast/11_Theme_Preview_Sample-Tab.png) · [windows light-natural-size](screenshots/windows/light-natural-size/11_Theme_Preview_Sample-Tab.png)

### Theme > Preview > Text Preview

| Linux (Light) | Windows (Light) |
|---|---|
| ![Theme > Preview > Text Preview](screenshots/linux/light/12_Theme_Preview_Text-Preview.png) | ![Theme > Preview > Text Preview](screenshots/windows/light/12_Theme_Preview_Text-Preview.png) |

Other themes: [linux system](screenshots/linux/system/12_Theme_Preview_Text-Preview.png) · [linux dark](screenshots/linux/dark/12_Theme_Preview_Text-Preview.png) · [linux blue_dark](screenshots/linux/blue_dark/12_Theme_Preview_Text-Preview.png) · [linux high_contrast](screenshots/linux/high_contrast/12_Theme_Preview_Text-Preview.png) · [linux light-natural-size](screenshots/linux/light-natural-size/12_Theme_Preview_Text-Preview.png) · [windows system](screenshots/windows/system/12_Theme_Preview_Text-Preview.png) · [windows dark](screenshots/windows/dark/12_Theme_Preview_Text-Preview.png) · [windows blue_dark](screenshots/windows/blue_dark/12_Theme_Preview_Text-Preview.png) · [windows high_contrast](screenshots/windows/high_contrast/12_Theme_Preview_Text-Preview.png) · [windows light-natural-size](screenshots/windows/light-natural-size/12_Theme_Preview_Text-Preview.png)

### Theme > Advanced Settings

| Linux (Light) | Windows (Light) |
|---|---|
| ![Theme > Advanced Settings](screenshots/linux/light/13_Theme_Advanced-Settings.png) | ![Theme > Advanced Settings](screenshots/windows/light/13_Theme_Advanced-Settings.png) |

Other themes: [linux system](screenshots/linux/system/13_Theme_Advanced-Settings.png) · [linux dark](screenshots/linux/dark/13_Theme_Advanced-Settings.png) · [linux blue_dark](screenshots/linux/blue_dark/13_Theme_Advanced-Settings.png) · [linux high_contrast](screenshots/linux/high_contrast/13_Theme_Advanced-Settings.png) · [linux light-natural-size](screenshots/linux/light-natural-size/13_Theme_Advanced-Settings.png) · [windows system](screenshots/windows/system/13_Theme_Advanced-Settings.png) · [windows dark](screenshots/windows/dark/13_Theme_Advanced-Settings.png) · [windows blue_dark](screenshots/windows/blue_dark/13_Theme_Advanced-Settings.png) · [windows high_contrast](screenshots/windows/high_contrast/13_Theme_Advanced-Settings.png) · [windows light-natural-size](screenshots/windows/light-natural-size/13_Theme_Advanced-Settings.png)

### Theme > Custom Colors

| Linux (Light) | Windows (Light) |
|---|---|
| ![Theme > Custom Colors](screenshots/linux/light/14_Theme_Custom-Colors.png) | ![Theme > Custom Colors](screenshots/windows/light/14_Theme_Custom-Colors.png) |

Other themes: [linux system](screenshots/linux/system/14_Theme_Custom-Colors.png) · [linux dark](screenshots/linux/dark/14_Theme_Custom-Colors.png) · [linux blue_dark](screenshots/linux/blue_dark/14_Theme_Custom-Colors.png) · [linux high_contrast](screenshots/linux/high_contrast/14_Theme_Custom-Colors.png) · [linux light-natural-size](screenshots/linux/light-natural-size/14_Theme_Custom-Colors.png) · [windows system](screenshots/windows/system/14_Theme_Custom-Colors.png) · [windows dark](screenshots/windows/dark/14_Theme_Custom-Colors.png) · [windows blue_dark](screenshots/windows/blue_dark/14_Theme_Custom-Colors.png) · [windows high_contrast](screenshots/windows/high_contrast/14_Theme_Custom-Colors.png) · [windows light-natural-size](screenshots/windows/light-natural-size/14_Theme_Custom-Colors.png)

### Log

| Linux (Light) | Windows (Light) |
|---|---|
| ![Log](screenshots/linux/light/15_Log.png) | ![Log](screenshots/windows/light/15_Log.png) |

Other themes: [linux system](screenshots/linux/system/15_Log.png) · [linux dark](screenshots/linux/dark/15_Log.png) · [linux blue_dark](screenshots/linux/blue_dark/15_Log.png) · [linux high_contrast](screenshots/linux/high_contrast/15_Log.png) · [linux light-natural-size](screenshots/linux/light-natural-size/15_Log.png) · [windows system](screenshots/windows/system/15_Log.png) · [windows dark](screenshots/windows/dark/15_Log.png) · [windows blue_dark](screenshots/windows/blue_dark/15_Log.png) · [windows high_contrast](screenshots/windows/high_contrast/15_Log.png) · [windows light-natural-size](screenshots/windows/light-natural-size/15_Log.png)

### Dialog > Tape Device Permission Issues

| Linux (Light) | Windows (Light) |
|---|---|
| ![Dialog > Tape Device Permission Issues](screenshots/linux/light/16_Dialog_Tape-Device-Permission-Issues.png) | ![Dialog > Tape Device Permission Issues](screenshots/windows/light/16_Dialog_Tape-Device-Permission-Issues.png) |

Other themes: [linux system](screenshots/linux/system/16_Dialog_Tape-Device-Permission-Issues.png) · [linux dark](screenshots/linux/dark/16_Dialog_Tape-Device-Permission-Issues.png) · [linux blue_dark](screenshots/linux/blue_dark/16_Dialog_Tape-Device-Permission-Issues.png) · [linux high_contrast](screenshots/linux/high_contrast/16_Dialog_Tape-Device-Permission-Issues.png) · [windows system](screenshots/windows/system/16_Dialog_Tape-Device-Permission-Issues.png) · [windows dark](screenshots/windows/dark/16_Dialog_Tape-Device-Permission-Issues.png) · [windows blue_dark](screenshots/windows/blue_dark/16_Dialog_Tape-Device-Permission-Issues.png) · [windows high_contrast](screenshots/windows/high_contrast/16_Dialog_Tape-Device-Permission-Issues.png)

### Dialog > Color Dropper Tool

| Linux (Light) | Windows (Light) |
|---|---|
| ![Dialog > Color Dropper Tool](screenshots/linux/light/17_Dialog_Color-Dropper-Tool.png) | ![Dialog > Color Dropper Tool](screenshots/windows/light/17_Dialog_Color-Dropper-Tool.png) |

Other themes: [linux system](screenshots/linux/system/17_Dialog_Color-Dropper-Tool.png) · [linux dark](screenshots/linux/dark/17_Dialog_Color-Dropper-Tool.png) · [linux blue_dark](screenshots/linux/blue_dark/17_Dialog_Color-Dropper-Tool.png) · [linux high_contrast](screenshots/linux/high_contrast/17_Dialog_Color-Dropper-Tool.png) · [windows system](screenshots/windows/system/17_Dialog_Color-Dropper-Tool.png) · [windows dark](screenshots/windows/dark/17_Dialog_Color-Dropper-Tool.png) · [windows blue_dark](screenshots/windows/blue_dark/17_Dialog_Color-Dropper-Tool.png) · [windows high_contrast](screenshots/windows/high_contrast/17_Dialog_Color-Dropper-Tool.png)
