#!/usr/bin/env python3
"""Send a /heddle/vst-down bye -- test helper for the 0.1.16f host lifecycle.

Mimics exactly what Link/Rack send on shutdown: bare OSC (no length prefix),
address + ",ssi" + two strings (who, chainPrefix) + one int (auto-close flag).

Usage:
  python vstdown_send.py --port 9001 --prefix heddle.bridge --auto 0
"""
import argparse
import socket
import struct


def osc_str(s: str) -> bytes:
    b = s.encode("utf-8") + b"\0"
    return b + b"\0" * ((4 - len(b) % 4) % 4)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=9001)
    ap.add_argument("--who", default="TestVst")
    ap.add_argument("--prefix", default="heddle.bridge")
    ap.add_argument("--auto", type=int, default=0,
                    help="1 = host closes without asking")
    a = ap.parse_args()

    msg = b"/heddle/vst-down\0"
    msg += b"\0" * ((4 - len(msg) % 4) % 4)          # pad address to 4
    msg += b",ssi\0"
    msg += b"\0" * ((4 - len(msg) % 4) % 4)          # pad type tags to 4
    msg += osc_str(a.who) + osc_str(a.prefix) + struct.pack(">i", a.auto)

    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.sendto(msg, (a.host, a.port))
    s.close()
    print(f"sent /heddle/vst-down who={a.who} prefix={a.prefix} "
          f"auto={a.auto} -> {a.host}:{a.port}")


if __name__ == "__main__":
    main()