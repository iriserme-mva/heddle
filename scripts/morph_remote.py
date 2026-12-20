#!/usr/bin/env python3
"""morph_remote.py - minimal OSC remote for the Heddle morph engine (00045).

tkinter UI, stdlib only. Controls map 1:1 to the seeded morph command
routes (HeddleControl MORPH PRESETS) / the host's direct OSC surface:
  CAPTURE A/B/C  -> /morph/capture "A"|"B"|"C"
  slider         -> /morph/set <0..1 float>   (on release)
  STOP           -> /morph/stop
  STATUS         -> /morph/status   (replies shown in the log pane)

Usage:
  python morph_remote.py [--host 127.0.0.1] [--port 9100]
  python morph_remote.py --selftest --port <host-osc-port>

--host/--port: the PROXY listen port (9100) when the seeded routes are in
use, or the heddle-host OSC port directly (then send to the host and the
host handles /morph/* natively - no routes needed).
"""
import argparse
import socket
import struct
import sys
import threading


def pad(b):
    return b + b"\0" * ((4 - len(b) % 4) % 4)


def osc_msg(addr, args=()):
    tags = ""
    payload = b""
    for a in args:
        if isinstance(a, str):
            tags += "s"
            payload += pad(a.encode("utf-8") + b"\0")
        elif isinstance(a, int):
            tags += "i"
            payload += struct.pack(">i", a)
        else:
            tags += "f"
            payload += struct.pack(">f", float(a))
    d = pad(addr.encode("utf-8") + b"\0") + pad((("," + tags) if tags else ",").encode())
    return d + payload


def parse_osc(d):
    """Best-effort decode: address + printable args (strings/floats/ints).
    The host frames some replies with a 4-byte big-endian length prefix -
    strip it when it matches (morph/status replies carry it; sends do NOT
    need framing - the host accepts bare OSC)."""
    try:
        if len(d) >= 8:
            n = struct.unpack(">I", d[:4])[0]
            if n == len(d) - 4:
                d = d[4:]
        z = d.index(b"\0")
        addr = d[:z].decode("utf-8", "replace")
        tagoff = (z + 1 + 3) // 4 * 4   # address is null-terminated + 4-aligned
        rest = d[tagoff:]
        tz = rest.index(b"\0")
        tags = rest[:tz].decode("utf-8", "replace").lstrip(",")
        off = (tz + 1 + 3) // 4 * 4   # tags field is 4-byte aligned
        vals = []
        for t in tags:
            if t == "f" and off + 4 <= len(rest):
                vals.append(round(struct.unpack(">f", rest[off:off + 4])[0], 4)); off += 4
            elif t == "i" and off + 4 <= len(rest):
                vals.append(struct.unpack(">i", rest[off:off + 4])[0]); off += 4
            elif t == "s":
                e = rest.index(b"\0", off)
                vals.append(rest[off:e].decode("utf-8", "replace")); off = e + 1
                off += (4 - off % 4) % 4
        return addr + (" " + " ".join(map(str, vals)) if vals else "")
    except Exception:
        return repr(d[:60])


class Remote:
    def __init__(self, host, port):
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("0.0.0.0", 0))
        self.addr = (host, port)
        self.stop_ev = threading.Event()
        self.on_msg = None

    def send(self, addr, *args):
        self.sock.sendto(osc_msg(addr, args), self.addr)

    def start_recv(self):
        def loop():
            self.sock.settimeout(0.5)
            while not self.stop_ev.is_set():
                try:
                    d, _ = self.sock.recvfrom(4096)
                except socket.timeout:
                    continue
                except OSError:
                    return
                if self.on_msg:
                    self.on_msg(parse_osc(d))
        threading.Thread(target=loop, daemon=True).start()


def selftest(host, port):
    r = Remote(host, port)
    r.sock.settimeout(3.0)
    r.send("/morph/status")
    try:
        d, _ = r.sock.recvfrom(4096)
        print("REPLY:", parse_osc(d))
        return 0
    except socket.timeout:
        print("NO_REPLY (host up? correct port?)")
        return 1


def run_ui(host, port):
    import tkinter as tk
    r = Remote(host, port)
    root = tk.Tk()
    root.title("Heddle Morph Remote")
    root.configure(bg="#1b2129")
    fg = "#e9edf3"

    def cap(letter):
        r.send("/morph/capture", letter)
        log(f"-> /morph/capture {letter}")

    def on_slider(v):
        p = float(v) / 100.0
        r.send("/morph/set", p)
        log(f"-> /morph/set {p:.3f}")

    def log(s):
        box.configure(state="normal")
        box.insert("end", s + "\n")
        box.see("end")
        box.configure(state="disabled")

    r.on_msg = lambda s: log("<- " + s)

    tk.Label(root, text="HEDDLE MORPH", bg="#1b2129", fg="#34c3a4",
             font=("Consolas", 13, "bold")).grid(row=0, column=0, columnspan=3, pady=8)
    for i, L in enumerate("ABC"):
        tk.Button(root, text="CAPTURE " + L, width=12,
                  command=lambda L=L: cap(L)).grid(row=1, column=i, padx=6, pady=4)
    tk.Label(root, text="morph position (send on release)", bg="#1b2129",
             fg=fg).grid(row=2, column=0, columnspan=3)
    sc = tk.Scale(root, from_=0, to=100, orient="horizontal", length=360,
                  command=on_slider, bg="#1b2129", fg=fg,
                  troughcolor="#2c3644", highlightthickness=0)
    sc.grid(row=3, column=0, columnspan=3)
    tk.Button(root, text="STATUS", width=12,
              command=lambda: (r.send("/morph/status"), log("-> /morph/status"))
              ).grid(row=4, column=0, padx=6, pady=6)
    tk.Button(root, text="STOP", width=12,
              command=lambda: (r.send("/morph/stop"), log("-> /morph/stop"))
              ).grid(row=4, column=1, padx=6, pady=6)
    box = tk.Text(root, width=52, height=10, bg="#12161c", fg=fg,
                  insertbackground=fg, font=("Consolas", 9))
    box.grid(row=5, column=0, columnspan=3, padx=8, pady=6)
    box.configure(state="disabled")
    tk.Label(root, text=f"{host}:{port}", bg="#1b2129", fg="#8a94a3").grid(
        row=6, column=0, columnspan=3)
    r.start_recv()
    root.mainloop()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=9100)
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.selftest:
        sys.exit(selftest(a.host, a.port))
    run_ui(a.host, a.port)


if __name__ == "__main__":
    main()