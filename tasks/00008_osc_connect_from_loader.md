# OSC: device/TouchOSC unreachable when plugin runs inside the loader

**Status:** Diagnosed (2026-12-08), awaiting user's field check. The loader-hosted
plugin binds UDP **0.0.0.0** (all interfaces — netstat-confirmed under heddle_loader),
so the bind is not the problem; Windows Firewall rules are **per-executable** and
Ableton's allow-rule does not cover heddle_loader.exe. Guidance added to
README-loader.txt (first-run prompt / Firewall > Allow an app > heddle_loader;
symptom of a block: loopback works, LAN devices never connect). If the user's
device still can't connect after allowing, collect: device IP/subnet, whether the
firewall prompt appeared, and `netstat -ano | findstr :9100` under the loader.
**Target version:** 0.1.15
**Description:** User could connect his actual device / TouchOSC from the local
computer, but NOT when the VST runs under "your program" (the loader); also reported
no connection from Ableton with the last VSTs. Suspects: socket bind interface/port
differences in the loader host context, Windows Firewall rules keyed per executable
(Ableton allowed, heddle-loader.exe not), or discovery broadcast behavior. Needs
repro + fix; verification via the local OSC client harness (tasks/00009).
**References:** user audio 2026-12-08; tasks/00005 (proxy tool OSC targets).
**Next steps:** reproduce locally (loader + OSC sender); inspect bind/firewall; fix;
document in loader README.
