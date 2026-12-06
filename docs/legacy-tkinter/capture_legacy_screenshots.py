#!/usr/bin/env python3
"""Capture every tab, sub-tab and pop-up window of the legacy tkinter LTFS GUI.

This is the parity reference for the Qt6 port. It loads ltfs_gui.py (pass the
path; on the Qt6 branch get it with `git show 2f54455:ltfs_gui.py`), builds the
window exactly as main() does, then walks every ttk.Notebook in-process (no
keystrokes or clicks are sent) and saves one PNG per view and theme.

Usage:
    python3 capture_legacy_screenshots.py <ltfs_gui.py> <out_dir> [--natural-size THEME ...]

Capture back ends:
    Linux/X11  Pillow ImageGrab (XCB), else ImageMagick `import -window root`.
               Run under Xvfb without a window manager: client area only.
    Windows    PrintWindow(PW_RENDERFULLCONTENT) on the frame window, so the
               title bar is included and covering windows do not matter.

The app's config writes (~/.config/ltfs-gui) go to a temporary HOME, so the
user's real theme preference is never touched.
"""

import argparse
import importlib.util
import os
import platform
import re
import shutil
import subprocess
import sys
import tempfile
import time

# "system" runs straight after "light" (the usual start-up theme), so if it only
# half-applies, the leftovers are the ones a user switching from Light would see.
THEMES = ["light", "system", "dark", "blue_dark", "high_contrast"]
DEFAULT_GEOMETRY = (800, 600)  # LTFSGui.__init__ sets 800x600


def isolate_home():
    tmp_home = tempfile.mkdtemp(prefix="ltfs-gui-legacy-home-")
    os.environ["HOME"] = tmp_home
    os.environ["USERPROFILE"] = tmp_home
    os.environ.setdefault("USER", "user")
    return tmp_home


def load_module(path):
    spec = importlib.util.spec_from_file_location("ltfs_gui_legacy", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def slug(text):
    text = re.sub(r"[^\w\s-]", "", text, flags=re.UNICODE)
    return re.sub(r"[\s/]+", "-", text.strip()) or "view"


class Capturer:
    def __init__(self, root):
        self.root = root
        self.system = platform.system()

    def grab(self, widget, path):
        widget.update_idletasks()
        widget.update()
        time.sleep(0.25)
        widget.update()
        if self.system == "Windows":
            self._grab_windows(widget, path)
        else:
            self._grab_x11(widget, path)

    def _grab_windows(self, widget, path):
        import ctypes
        from ctypes import wintypes
        from PIL import Image

        user32 = ctypes.windll.user32
        gdi32 = ctypes.windll.gdi32
        hwnd = int(widget.wm_frame(), 16)
        rect = wintypes.RECT()
        user32.GetWindowRect(hwnd, ctypes.byref(rect))
        width, height = rect.right - rect.left, rect.bottom - rect.top
        hdc_window = user32.GetWindowDC(hwnd)
        hdc_mem = gdi32.CreateCompatibleDC(hdc_window)
        bitmap = gdi32.CreateCompatibleBitmap(hdc_window, width, height)
        gdi32.SelectObject(hdc_mem, bitmap)
        PW_RENDERFULLCONTENT = 2
        if not user32.PrintWindow(hwnd, hdc_mem, PW_RENDERFULLCONTENT):
            raise RuntimeError("PrintWindow failed")

        class BITMAPINFOHEADER(ctypes.Structure):
            _fields_ = [
                ("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG),
                ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
                ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD),
                ("biSizeImage", wintypes.DWORD), ("biXPelsPerMeter", wintypes.LONG),
                ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                ("biClrImportant", wintypes.DWORD),
            ]

        header = BITMAPINFOHEADER()
        header.biSize = ctypes.sizeof(BITMAPINFOHEADER)
        header.biWidth = width
        header.biHeight = -height  # top-down rows
        header.biPlanes = 1
        header.biBitCount = 32
        buffer = ctypes.create_string_buffer(width * height * 4)
        gdi32.GetDIBits(hdc_mem, bitmap, 0, height, buffer, ctypes.byref(header), 0)
        gdi32.DeleteObject(bitmap)
        gdi32.DeleteDC(hdc_mem)
        user32.ReleaseDC(hwnd, hdc_window)
        Image.frombuffer("RGB", (width, height), buffer, "raw", "BGRX", 0, 1).save(path)

    def _grab_x11(self, widget, path):
        x, y = widget.winfo_rootx(), widget.winfo_rooty()
        w, h = widget.winfo_width(), widget.winfo_height()
        try:
            from PIL import ImageGrab
            ImageGrab.grab(bbox=(x, y, x + w, y + h), xdisplay=os.environ.get("DISPLAY")).save(path)
            return
        except Exception as exc:  # fall back to ImageMagick
            if not shutil.which("import"):
                raise RuntimeError(f"No X11 capture back end: {exc}")
        subprocess.run(
            ["import", "-window", "root", "-crop", f"{w}x{h}+{x}+{y}", "+repage", path],
            check=True,
        )


def find_notebooks(widget, stop_at_first=True):
    """Return the ttk.Notebooks under widget, not descending into notebooks found."""
    found = []
    for child in widget.winfo_children():
        if child.winfo_class() == "TNotebook":
            found.append(child)
            if stop_at_first:
                continue
        found.extend(find_notebooks(child, stop_at_first))
    return found


def apply_theme(app, key):
    """apply_selected_theme_from_tab() without its blocking messagebox."""
    if hasattr(app, "theme_selection_var"):
        app.theme_selection_var.set(key)
    app.current_theme_name.set(key)
    app.dark_mode.set(key in ["dark", "blue_dark", "high_contrast"])
    app.apply_selected_theme()
    if hasattr(app, "update_current_theme_display"):
        app.update_current_theme_display()
    if hasattr(app, "theme_combo"):
        app.theme_combo.set(app.themes[key]["name"])
    if hasattr(app, "update_preview_theme"):
        try:
            app.update_preview_theme(key)
        except Exception:
            pass


class Walker:
    def __init__(self, root, capturer, out_dir, index):
        self.root = root
        self.capturer = capturer
        self.out_dir = out_dir
        self.index = index
        self.counter = 0

    theme_note = ""

    def shoot(self, widget, labels, note=""):
        self.counter += 1
        name = f"{self.counter:02d}_" + "_".join(slug(label) for label in labels) + ".png"
        path = os.path.join(self.out_dir, name)
        self.capturer.grab(widget, path)
        notes = "; ".join(n for n in (self.theme_note, note) if n)
        self.index.append((path, " > ".join(labels), notes))
        print("  saved", path)

    def walk(self, notebook, labels):
        tabs = notebook.tabs()
        for tab_id in tabs:
            notebook.select(tab_id)
            self.root.update()
            text = notebook.tab(tab_id, "text")
            frame = self.root.nametowidget(tab_id)
            nested = find_notebooks(frame)
            if nested:
                for child in nested:
                    self.walk(child, labels + [text])
            else:
                self.shoot(self.root, labels + [text])
        notebook.select(tabs[0])
        self.root.update()


def capture_dialogs(app, walker):
    # Permission dialog only opens when devices are not accessible: feed example paths.
    app.ltfs_manager.permission_issues = ["/dev/st0", "/dev/nst0"]
    before = set(app.root.winfo_children())
    app.show_permission_warning()
    dialogs = [w for w in app.root.winfo_children() if w not in before and w.winfo_class() == "Toplevel"]
    for dialog in dialogs:
        walker.shoot(dialog, ["Dialog", "Tape Device Permission Issues"],
                     "simulated: example devices /dev/st0 and /dev/nst0")
        dialog.grab_release()
        dialog.destroy()
    app.ltfs_manager.permission_issues = []

    before = set(app.root.winfo_children())
    app.activate_color_dropper()
    dialogs = [w for w in app.root.winfo_children() if w not in before and w.winfo_class() == "Toplevel"]
    for dialog in dialogs:
        walker.shoot(dialog, ["Dialog", "Color Dropper Tool"])
        try:
            app.on_dropper_close()
        except Exception:
            pass
        if dialog.winfo_exists():
            dialog.destroy()
    app.root.update()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("gui_file")
    parser.add_argument("out_dir")
    parser.add_argument("--natural-size", nargs="*", default=[],
                        help="themes to also capture at the window's natural (requested) size")
    parser.add_argument("--themes", nargs="*", default=THEMES)
    args = parser.parse_args()

    isolate_home()
    legacy = load_module(os.path.abspath(args.gui_file))

    import tkinter as tk
    root = tk.Tk()
    app = legacy.LTFSGui(root)
    # Same start-up sequence as legacy main()
    app.refresh_mounted_list()
    app.refresh_status()
    app.log_message("LTFS GUI Manager started")
    root.update()

    capturer = Capturer(root)
    plat = "windows" if platform.system() == "Windows" else "linux"
    index = []
    runs = [(theme, "default") for theme in args.themes] + [(t, "natural") for t in args.natural_size]
    for theme, size in runs:
        out_dir = os.path.join(args.out_dir, plat, f"{theme}" if size == "default" else f"{theme}-natural-size")
        os.makedirs(out_dir, exist_ok=True)
        print(f"[{plat}] theme={theme} size={size}")
        theme_note = ""
        try:
            apply_theme(app, theme)
        except Exception as exc:  # record legacy bugs, capture what the user would see
            theme_note = f"legacy bug: applying theme '{theme}' raised {type(exc).__name__}: {exc}"
            print("  " + theme_note)
        if size == "default":
            root.geometry("%dx%d" % DEFAULT_GEOMETRY)
        else:
            root.geometry("")  # let Tk use the requested size
        root.update()
        walker = Walker(root, capturer, out_dir, index)
        walker.theme_note = theme_note
        main_notebook = find_notebooks(root)[0]
        walker.walk(main_notebook, [])
        if size == "default":
            capture_dialogs(app, walker)

    with open(os.path.join(args.out_dir, f"index-{plat}.tsv"), "w", encoding="utf-8") as handle:
        handle.write("file\tview\tnote\n")
        for path, view, note in index:
            rel = os.path.relpath(path, args.out_dir).replace(os.sep, "/")
            handle.write(f"{rel}\t{view}\t{note}\n")
    print(f"done: {len(index)} screenshots")
    root.destroy()


if __name__ == "__main__":
    sys.exit(main())
