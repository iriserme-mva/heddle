#!/usr/bin/env python3
r"""OSC loader probe (task 00009): standing verification that the loader-hosted
VST3 actually binds its UDP port and processes incoming OSC.

Usage:
  python scripts/osc_loader_probe.py --loader-dir <dir with heddle_loader.exe + vst3\\>
                                     [--port 9100] [--wait 14]

Assertions (all must hold for exit 0):
  1. loader stdout shows "using VST3: ...HeddleProxy.vst3"
  2. loader stdout shows "extra VST3: ...HeddleBridge.vst3" AND
     "instantiate ok (extra)"          <- the 0.1.15 off-by-one regression test
  3. netstat shows the process LISTENING on UDP <port>
  4. probe OSC packets sent without error; field log (debug.log) grows

Run against a staged loader dir (the MSI installs it under <installdir>\loader;
locally: copy the exe + vst3 bundles, or use the dist staging).
"""
import argparse
import os
import socket
import struct
import subprocess
import sys
import time


def osc_packet(addr, args=()):
    def pad4(s):
        b = s.encode("ascii") + b"\x00"
        return b + b"\x00" * ((4 - len(b) % 4) % 4)
    out = pad4(addr)
    if args:
        tags, payload = ",", b""
        for a in args:
            if isinstance(a, int):
                tags += "i"; payload += struct.pack(">i", a)
            elif isinstance(a, float):
                tags += "f"; payload += struct.pack(">f", a)
            else:
                tags += "s"; payload += pad4(str(a))[:-1]
        out += pad4(tags) + payload
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--loader-dir", required=True)
    ap.add_argument("--port", type=int, default=9100)
    ap.add_argument("--wait", type=float, default=14.0, help="seconds to wait for init")
    ap.add_argument("--probe-settle", type=float, default=3.0)
    a = ap.parse_args()

    exe = os.path.join(a.loader_dir, "heddle_loader.exe")
    if not os.path.isfile(exe):
        print("FAIL: no heddle_loader.exe in", a.loader_dir)
        return 2
    results = []

    def check(name, ok, detail=""):
        results.append(ok)
        print(("PASS " if ok else "FAIL ") + name + (("  | " + str(detail)) if detail else ""), flush=True)

    logdir = os.path.expandvars(r"%USERPROFILE%\HeddleProxy")
    logp = os.path.join(logdir, "debug.log")
    log_before = os.path.getsize(logp) if os.path.isfile(logp) else 0

    outp = os.path.join(a.loader_dir, "probe_stdout.txt")
    with open(outp, "w") as fout:
        p = subprocess.Popen([exe, str(a.port)], stdout=fout, stderr=subprocess.STDOUT,
                             cwd=a.loader_dir)
        try:
            time.sleep(a.wait)
            check("loader alive after init", p.poll() is None)
            ns = subprocess.run(["netstat", "-ano", "-p", "UDP"], capture_output=True, text=True)
            listening = [l for l in ns.stdout.splitlines()
                         if (":%d " % a.port) in l or (":%d" % a.port) in l]
            check("UDP :%d listening" % a.port, any(l.split()[-1] == str(p.pid) for l in listening),
                  listening[:2])
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try:
                for pkt in [osc_packet("/heddle/probe"), osc_packet("/test/1", (42,)),
                            osc_packet("/fx/gain", (0.75,)), osc_packet("/heddle/learn")]:
                    s.sendto(pkt, ("127.0.0.1", a.port))
                    time.sleep(0.25)
                check("OSC probes sent", True)
            finally:
                s.close()
            time.sleep(a.probe_settle)
        finally:
            if p.poll() is None:
                p.terminate()
                try:
                    p.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    p.kill()
            out = open(outp, encoding="utf-8", errors="replace").read()

    check("proxy primary loaded", "using VST3:" in out and "instantiate ok (HeddleProxy)" in out)
    check("bridge auto-loaded (0.1.15 fix)", "extra VST3:" in out and "instantiate ok (extra)" in out)
    log_after = os.path.getsize(logp) if os.path.isfile(logp) else 0
    check("field log grew during run", log_after > log_before, "%d -> %d" % (log_before, log_after))
    npass = sum(results)
    print("\n==== %d/%d PASS ====" % (npass, len(results)))
    return 0 if npass == len(results) else 1


if __name__ == "__main__":
    sys.exit(main())
