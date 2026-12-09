#!/usr/bin/env python3
"""Find + optionally WM_CLOSE a process's top-level windows (test helper).

Used to close a plugin editor window gracefully (JUCE editor dtor fires on
WM_CLOSE) without desktop automation -- e.g. testing the 0.1.16f Rack
editor-close vst-down bye.

Usage:
  python winclose.py --pid 1234                 # list windows of pid
  python winclose.py --pid 1234 --title-sub rack --close
"""
import argparse
import ctypes
from ctypes import wintypes

user32 = ctypes.windll.user32
EnumWindowsProc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)

WM_CLOSE = 0x0010
GA_ROOTOWNER = 3  # windows owned by (has owner) -- we want top-level


def windows_of(pid: int):
    user32.EnumWindows.argtypes = [EnumWindowsProc, wintypes.LPARAM]
    user32.GetWindowThreadProcessId.argtypes = [wintypes.HWND,
                                                ctypes.POINTER(wintypes.DWORD)]
    user32.IsWindowVisible.argtypes = [wintypes.HWND]
    user32.GetWindowTextLengthW.argtypes = [wintypes.HWND]
    user32.GetWindowTextW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    out = []

    def cb(hwnd, lp):
        p = wintypes.DWORD()
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(p))
        if p.value == pid and user32.IsWindowVisible(hwnd):
            n = user32.GetWindowTextLengthW(hwnd)
            buf = ctypes.create_unicode_buffer(n + 1)
            user32.GetWindowTextW(hwnd, buf, n + 1)
            out.append((hwnd, buf.value))
        return True

    user32.EnumWindows(EnumWindowsProc(cb), 0)
    return out


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pid", type=int, required=True)
    ap.add_argument("--title-sub", default="", help="case-insensitive substring")
    ap.add_argument("--close", action="store_true")
    a = ap.parse_args()

    wins = windows_of(a.pid)
    for hwnd, title in wins:
        print(f"hwnd={hwnd} title={title!r}")
        if a.close and a.title_sub.lower() in title.lower():
            user32.PostMessageW(hwnd, WM_CLOSE, 0, 0)
            print(f"  -> PostMessage WM_CLOSE")


if __name__ == "__main__":
    main()