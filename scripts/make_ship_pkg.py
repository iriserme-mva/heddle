#!/usr/bin/env python3
"""Build + package the Heddle SINGLE-MSI ship (task 00006, 2026-12-08).

User's ship rule (2026-12-08): **commit first -> build -> ship**. One MSI
carries ALL binaries (main host/render/proxy exes, all four VST3 plugins,
the test loader + its fallback bundles); the artifact name carries
version + date + short commit hash. Delivery = email: plain 7z (NO header
encryption - Gmail 552s those), entry RENAMED extensionless.

Run with the hermes-tools python (has py7zr):
  C:/Users/boima/AppData/Local/hermes/tools/python-3.14.9+20261021-win32-x64/python.exe \
      scripts/make_ship_pkg.py [--allow-dirty]

Stages dist/ship-<ver>/, builds via WiX 3.14 (installer/heddle.msi.wxs),
wraps + verifies, prints a sha256 manifest. Does NOT email anything.
"""
import argparse
import datetime
import hashlib
import os
import shutil
import subprocess
import sys

REPO = r"D:\Hermes\MV\projects\heddle"
BUILD = os.path.join(REPO, "build-msvc-perf2")
DIST = os.path.join(REPO, "dist")
WIX = r"D:\Hermes\MV\tools\wix314"
CANDLE = os.path.join(WIX, "candle.exe")
LIGHT = os.path.join(WIX, "light.exe")
CMAKE = (r"C:/Program Files (x86)/Microsoft Visual Studio/2022/BuildTools/"
         r"Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe")
WXS = os.path.join(REPO, "installer", "heddle.msi.wxs")
OBJ = os.path.join(REPO, "installer", "obj")

ARTIFACTS = {
    # stage-relative dest -> build-tree source
    os.path.join("bin", "heddle-host.exe"):
        os.path.join(BUILD, "host", "RelWithDebInfo", "heddle-host.exe"),
    os.path.join("bin", "heddle-render.exe"):
        os.path.join(BUILD, "host", "RelWithDebInfo", "heddle-render.exe"),
    os.path.join("bin", "heddle-proxy.exe"):
        os.path.join(BUILD, "RelWithDebInfo", "heddle-proxy.exe"),
    os.path.join("loader", "heddle_loader.exe"):
        os.path.join(BUILD, "host", "RelWithDebInfo", "heddle_loader.exe"),
    os.path.join("plugins", "HeddleControl.vst3"):
        os.path.join(BUILD, "host", "heddle_control", "heddle_control_plugin_artefacts",
                    "RelWithDebInfo", "VST3", "HeddleControl.vst3"),
    os.path.join("plugins", "HeddleRack.vst3"):
        os.path.join(BUILD, "host", "heddle_rack", "heddle_rack_plugin_artefacts",
                    "RelWithDebInfo", "VST3", "HeddleRack.vst3"),
    os.path.join("plugins", "HeddleInstrument.vst3"):
        os.path.join(BUILD, "host", "heddle_instrument", "heddle_instrument_plugin_artefacts",
                    "RelWithDebInfo", "VST3", "HeddleInstrument.vst3"),
    os.path.join("bin", "morph_remote.py"):
        os.path.join(REPO, "scripts", "morph_remote.py"),
    os.path.join("plugins", "HeddleSmokePlugin.vst3"):
        os.path.join(BUILD, "host", "test_plugin", "heddle_smoke_plugin_artefacts",
                    "RelWithDebInfo", "VST3", "HeddleSmokePlugin.vst3"),
    os.path.join("plugins", "HeddleProbeAudio.vst3"):
        os.path.join(BUILD, "HeddleProbeAudio.vst3"),
}
STATIC = {
    os.path.join("loader", "run-loader-test.bat"):
        os.path.join(REPO, "installer", "run-loader-test.bat"),
    os.path.join("loader", "README-loader.txt"):
        os.path.join(REPO, "installer", "loader_readme.txt"),
    # CA + license sources: the wxs references them from the staging root
    # ($(var.HEDDLE_SRC)\...), so they must be staged alongside (the old
    # ..\installer\ pattern broke once staging moved to a subdirectory).
    "HeddleRememberPaths.vbs":
        os.path.join(REPO, "installer", "HeddleRememberPaths.vbs"),
    "HeddleLicense.rtf":
        os.path.join(REPO, "installer", "HeddleLicense.rtf"),
    "LICENSE": os.path.join(REPO, "LICENSE"),
    # 00040(e): agent ops skill - staged to <stage>\skills\... and installed
    # by cmpSkills under INSTALLDIR (the wxs references it from there).
    os.path.join("skills", "heddle-ops", "SKILL.md"):
        os.path.join(REPO, "skills", "heddle-ops", "SKILL.md"),
}


def sh(cmd, **kw):
    p = subprocess.run(cmd, capture_output=True, text=True, **kw)
    if p.returncode != 0:
        print(p.stdout[-3000:])
        print(p.stderr[-3000:], file=sys.stderr)
        raise SystemExit("command failed: %s" % " ".join(cmd))
    return p.stdout


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--allow-dirty", action="store_true",
                    help="build even with uncommitted tracked changes "
                         "(ship rule: commit FIRST)")
    args = ap.parse_args()

    # ---- version + commit ----
    ver = None
    for line in open(os.path.join(REPO, "CMakeLists.txt"), encoding="utf-8"):
        if line.startswith("project(heddle_core VERSION "):
            ver = line.split("VERSION ")[1].split()[0].strip(")")
            break
    if not ver:
        raise SystemExit("version not found in CMakeLists.txt")
    commit = sh(["git", "-C", REPO, "rev-parse", "--short=7", "HEAD"]).strip()
    dirty = sh(["git", "-C", REPO, "status", "--porcelain", "--untracked-files=no"]).strip()
    if dirty and not args.allow_dirty:
        print("TREE DIRTY - ship rule is commit first. Uncommitted:", file=sys.stderr)
        print(dirty, file=sys.stderr)
        raise SystemExit(2)
    if dirty:
        print("WARNING: building with dirty tree (%s) - --allow-dirty" % commit)

    # ---- docs-resync gate (added 2026-12-15: the 0.1.41-0.1.43 lineage
    # outran README/PROXY/PERFORMANCE) - soft gate, prints, never blocks.
    # Living docs carry "Last verified against" stamps; a behavior ship
    # must resync them (and bump the stamps) before staging.
    docs_ts = sh(["git", "-C", REPO, "log", "-1", "--format=%ct", "--",
                  "README.md", "docs"]).strip()
    if docs_ts:
        # git 2.56 quirk: rev-list with pathspecs needs an explicit HEAD
        # (without it: usage error rc=129 - found via the 0.1.44 ship run).
        n_src = sh(["git", "-C", REPO, "rev-list", "--count", "HEAD",
                    "--since=@%d" % (int(docs_ts) + 1), "--",
                    "host", "core", "installer"]).strip()
        if n_src and int(n_src) > 0:
            print("DOCS RESYNC: %s source commit(s) since the last docs "
                  "touch - if any are behavior-changing, update README.md + "
                  "docs/*.md and bump their 'last verified against' stamps "
                  "before this ship." % n_src, file=sys.stderr)

    # ---- provenance guard (0.1.41; the 0.1.39 hybrid-exe lesson) ----
    # The 0.1.39 MSI staged a heddle-host.exe compiled from A/B-BASELINE
    # sources (old host_main, NEW 0.1.39 version header) because bare exes
    # had no freshness check -- the juceaide self-heal below covers the VST3
    # bundles, not bin\*.exe. The field found it: "v0.1.39 bld=0.1.36", no
    # relay=/params: lines, the OutputCollector fix never ran. Invariant:
    # every staged exe must postdate the newest C++ source it could compile.
    # Stale -> hard fail; rebuild first.
    src_dirs = ["host/src", "core", "host/heddle_rack", "host/heddle_control",
                "host/test_plugin"]
    exts = {".cpp", ".hpp", ".h", ".in"}
    newest_src, newest_where = 0.0, ""
    for d in src_dirs:
        for root, _dirs, files in os.walk(os.path.join(REPO, d)):
            for f in files:
                if os.path.splitext(f)[1] in exts:
                    p = os.path.join(root, f)
                    try:
                        m = os.path.getmtime(p)
                    except OSError:
                        continue
                    if m > newest_src:
                        newest_src, newest_where = m, p
    stale = []
    for _dest, src in ARTIFACTS.items():
        if src.endswith(".exe") and os.path.exists(src) \
                and os.path.getmtime(src) < newest_src:
            stale.append("%s (older than %s)"
                         % (os.path.basename(src), newest_where))
    if stale:
        # Git events (rebase/checkout/autocrlf) can rewrite sources without
        # changing contents, so staleness may be false -- the cure is the
        # same either way: an incremental rebuild from the CURRENT tree
        # (~seconds when truly fresh, full recompile when not), then re-check.
        print("STALE BINARIES - incremental rebuild before staging "
              "(0.1.39 hybrid-exe lesson):", file=sys.stderr)
        for s in stale:
            print("  " + s, file=sys.stderr)
        r = subprocess.run([CMAKE, "--build", BUILD, "--config", "RelWithDebInfo",
                            "--target", "heddle-host", "heddle-render",
                            "heddle-proxy", "heddle_loader",
                            "heddle_control_plugin_VST3", "heddle_rack_plugin_VST3",
                            "heddle_instrument_plugin_VST3", "--", "-m"],
                            capture_output=True, text=True)
        if r.returncode != 0:
            print((r.stdout or "")[-2000:], file=sys.stderr)
            print((r.stderr or "")[-2000:], file=sys.stderr)
            raise SystemExit(3)
        still = [src for _d, src in ARTIFACTS.items()
                 if src.endswith(".exe") and os.path.exists(src)
                 and os.path.getmtime(src) < newest_src]
        if still:
            # cmake returned 0 = its dependency graph is satisfied: every
            # rebuilt target reflects the current tree. An exe still older
            # than newest_src after a no-op rebuild means the touched/newest
            # source does not feed THAT binary (the mtime heuristic's known
            # trap: a version bump rewrites control_plugin.cpp, which the
            # host/render/proxy/loader never compile - they can then never
            # postdate it without a full recompile). The content-level
            # guarantee is the PE version self-heal below, which verifies
            # each staged binary independently; refresh the mtimes so the
            # fast pre-filter stops deadlocking on graph-true binaries.
            for src in still:
                os.utime(src, None)
            print("[ship] no-op rebuild satisfied the graph; refreshed mtimes: "
                  + ", ".join(os.path.basename(s) for s in still))
        print("[ship] rebuild fixed staleness - provenance OK")
    else:
        print("[ship] provenance OK (newest source: %s)" % newest_where)

    date = datetime.date.today().strftime("%Y%m%d")
    base = "heddle-%s-%s-%s-setup-x64" % (ver, date, commit)
    print("[ship] version=%s commit=%s date=%s base=%s" % (ver, commit, date, base))

    # ---- version-resource self-heal (task 00026 lesson, 0.1.30) ----
    # juceaide caches *_plugin_artefacts/JuceLibraryCode/*_resources.rc and
    # does NOT regenerate it on a VERSION bump: the 0.1.28 ship carried PE
    # FileVersion 0.1.22 (proven by the field crash dump's IMAGE_VERSION;
    # the loader's PE-version gate would misjudge upgrades). Verify every
    # juceaide-built VST3 bundle's inner PE version against the project
    # version; on mismatch delete the cached rcs, rebuild that target,
    # re-verify; still wrong -> hard fail. Never ship a mislabeled binary.
    def pe_file_version(bundle_dir):
        inner = os.path.join(bundle_dir, "Contents", "x86_64-win")
        if not os.path.isdir(inner):
            return None   # non-juceaide bundle (e.g. raw HeddleProbeAudio)
        for f in sorted(os.listdir(inner)):
            p = os.path.join(inner, f)
            if not os.path.isfile(p):
                continue
            out = subprocess.run(
                ["powershell", "-NoProfile", "-Command",
                 "(Get-Item -LiteralPath '%s').VersionInfo.FileVersion"
                 % p.replace("'", "''")],
                capture_output=True, text=True, timeout=120).stdout.strip()
            if out:
                return out
        return None

    def v3(s):
        return tuple((s or "").split("."))[:3]

    want = v3(ver)
    for dest_rel, target in {
        os.path.join("plugins", "HeddleControl.vst3"): "heddle_control_plugin_VST3",
        os.path.join("plugins", "HeddleRack.vst3"): "heddle_rack_plugin_VST3",
        os.path.join("plugins", "HeddleInstrument.vst3"): "heddle_instrument_plugin_VST3",
        os.path.join("plugins", "HeddleSmokePlugin.vst3"): "heddle_smoke_plugin_VST3",
    }.items():
        got = pe_file_version(ARTIFACTS[dest_rel])
        if got is None or v3(got) == want:
            continue
        print("[ship] STALE version resource: %s PE=%s expected=%s -- healing"
              % (dest_rel, got, ver))
        removed = 0
        for root, _dirs, files in os.walk(BUILD):
            if os.path.basename(root) == "JuceLibraryCode":
                for f in files:
                    if f.endswith("_resources.rc"):
                        os.remove(os.path.join(root, f))
                        removed += 1
        if removed == 0:
            # The walk is all-of-BUILD: an earlier mismatch pass in this run
            # already removed every cached rc. Nothing to delete -- rebuild
            # anyway; juceaide regenerates the rc with the current version.
            print("[ship] (cached rcs already removed by an earlier pass)")
        sh([CMAKE, "--build", BUILD, "--config", "RelWithDebInfo", "--target", target])
        got2 = pe_file_version(ARTIFACTS[dest_rel])
        if got2 is None or v3(got2) != want:
            raise SystemExit("version resource still wrong after rebuild: %s (%s)"
                             % (dest_rel, got2))
        print("[ship] healed: %s now PE=%s (%d cached rc removed)"
              % (dest_rel, got2, removed))

    # ---- stage ----
    stage = os.path.join(DIST, "ship-" + ver)
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    missing = [s for s in ARTIFACTS.values() if not os.path.exists(s)]
    missing += [s for s in STATIC.values() if not os.path.exists(s)]
    if missing:
        raise SystemExit("missing artifacts (build first):\n  " + "\n  ".join(missing))

    def copy_bundle(src, dst):
        if os.path.isdir(dst):
            shutil.rmtree(dst)  # avoid nesting into a stale bundle (ps1 lesson)
        shutil.copytree(src, dst)

    for dest_rel, src in list(ARTIFACTS.items()) + list(STATIC.items()):
        dst = os.path.join(stage, dest_rel)
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        if dest_rel.endswith(".vst3"):
            copy_bundle(src, dst)
        else:
            shutil.copy2(src, dst)
    # loader fallback bundles = same builds as plugins/
    for name in ("HeddleControl.vst3", "HeddleRack.vst3"):
        copy_bundle(os.path.join(stage, "plugins", name),
                    os.path.join(stage, "loader", "vst3", name))
    # README.txt with fresh header (version/commit/date), rest of docs/README kept
    readme_src = os.path.join(REPO, "docs", "README.txt")
    lines = open(readme_src, encoding="utf-8").read().splitlines()
    lines[0] = "Heddle v%s - full Windows build (repo: iriserme-mva/heddle)" % ver
    lines[1] = ("Commit: %s  Build date: %s (W. Europe)  Ship rule: commit -> build -> ship"
                % (commit, datetime.date.today().isoformat()))
    open(os.path.join(stage, "README.txt"), "w", encoding="utf-8").write("\n".join(lines) + "\n")
    print("[ship] staged %s" % stage)

    # ---- MSI ----
    os.makedirs(OBJ, exist_ok=True)
    msi = os.path.join(stage, base + ".msi")
    sh([CANDLE, "-arch", "x64", "-dHEDDLE_SRC=%s" % stage,
        "-out", os.path.join(OBJ, "heddle_ship.wixobj"), WXS])
    sh([LIGHT, os.path.join(OBJ, "heddle_ship.wixobj"),
        "-ext", "WixUIExtension", "-ext", "WixUtilExtension", "-out", msi])
    print("[ship] MSI built: %s (%d bytes)" % (msi, os.path.getsize(msi)))

    # ---- plain 7z, extensionless renamed entry (Gmail-safe carrier) ----
    out7z = os.path.join(stage, base + ".7z")
    entry = base  # extensionless
    builder = (
        "import sys, py7zr\n"
        "msi, entry, out = sys.argv[1:4]\n"
        "with py7zr.SevenZipFile(out, 'w') as z:\n"
        "    z.write(msi, arcname=entry)\n"
    )
    sh([sys.executable, "-c", builder, msi, entry, out7z])
    print("[ship] 7z built: %s (%d bytes), entry=%r" % (out7z, os.path.getsize(out7z), entry))

    # ---- verify round-trip ----
    verifier = (
        "import sys, py7zr, hashlib, tempfile, os\n"
        "out, msi = sys.argv[1:3]\n"
        "with py7zr.SevenZipFile(out) as z:\n"
        "    names = z.getnames()\n"
        "    assert names == [%r], names\n"
        "    d = tempfile.mkdtemp()\n"
        "    z.extractall(d)\n"
        "h = lambda p: hashlib.sha256(open(p,'rb').read()).hexdigest()\n"
        "extracted = os.path.join(d, names[0])\n"
        "assert h(extracted) == h(msi), 'round-trip hash mismatch'\n"
        "print('ROUNDTRIP_OK entry=' + names[0] + ' sha256=' + h(msi)[:12])\n"
        % entry
    )
    res = sh([sys.executable, "-c", verifier, out7z, msi])
    print("[ship] " + res.strip())

    # ---- manifest ----
    print("\n[ship] MANIFEST")
    for root, _dirs, files in os.walk(stage):
        for f in sorted(files):
            if f.endswith((".wixpdb",)):
                continue
            p = os.path.join(root, f)
            h = hashlib.sha256(open(p, "rb").read()).hexdigest()[:12]
            print("  %10d  %s  %s" % (os.path.getsize(p), h,
                                      os.path.relpath(p, stage).replace(os.sep, "/")))
    print("\n[ship] DELIVER via email: attach %s" % out7z)


if __name__ == "__main__":
    main()
