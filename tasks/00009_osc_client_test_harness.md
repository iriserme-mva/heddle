# Local OSC client verification harness

**Status:** Done (2026-12-08) — harness lives in the repo as
`scripts/osc_loader_probe.py`: stages/points at a loader dir, launches
`heddle_loader.exe`, asserts proxy load + bridge auto-load ("extra VST3" +
"instantiate ok (extra)" — doubles as the 00007 regression test), asserts UDP
listen via netstat, sends 4 raw OSC probes, asserts the field log grows; exit
0 = all pass. First run on this host: loader hosted the real 0.1.14c proxy,
learn-rebuild fired on probe arrival → the loader-hosted VST recognizes an OSC
client. Remaining nuance for 00008: the probe rides loopback; LAN-device
reachability depends on Windows Firewall per-executable rules.
**Target version:** 0.1.15
**Description:** Per user instruction: verify on OUR side that the VST running from the
loader actually recognizes an OSC client — "you also need the OSC client, so you can
verify that your VST when you run it from your loader is actually recognizing that
client." Minimal UDP/OSC sender+listener (python-osc or raw sockets) targeting the
plugin's port(s): assert discovery, command receipt, and state feedback while the
plugin runs under the loader host.
**References:** tasks/00008; user audio 2026-12-08.
**Next steps:** write scripts/osc_probe.py (or similar); run against loader-hosted
plugin; record results in STATUS.md; keep as standing test for future ships.
