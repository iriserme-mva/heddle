"""Silent install/uninstall/reinstall cycle test for Heddle remember-paths.

Uses the per-user test variant (identical CA/AppSearch logic, writable root).
Verifies:
  T1 write side : seeded remember key -> install lands at remembered paths, CA rewrites key
  T2 survival   : uninstall -> key SURVIVES, files removed
  T3 read side  : reinstall -> lands at remembered paths again
  T4 first run  : empty registry -> install lands at defaults, CA writes key with them
"""
import os, subprocess, sys, winreg, shutil, time

MSI = sys.argv[1] if len(sys.argv) > 1 else r'D:\Hermes\MV\projects\heddle\installer\obj\heddle_test7.msi'  # backslashes: msiexec drops drive letter on forward-slash paths (error 1314)
SCRATCH = r'C:/Users/boima/AppData/Local/hermes/profiles/mv/cache/scratch'
MEMKEY = r'Software\Heddle\Remembered'
UNINST_ROOT = r'Software\Microsoft\Windows\CurrentVersion\Uninstall'
TESTROOT = r'C:\Users\boima\heddle-preserve-test'  # backslashes: engine CostFinalize rejects forward-slash dir targets (1606)
MSIEXEC = r'C:/Windows/System32/msiexec.exe'
RESULTS = []

def check(name, cond, detail=''):
    RESULTS.append((name, bool(cond), detail))
    print(('PASS ' if cond else 'FAIL ') + name + ('  | ' + str(detail) if detail else ''), flush=True)

def sanity():
    data = open(MSI, 'rb').read()
    check('T0 MSI is valid OLE', data[:8] == b'\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1')
    check('T0 per-user variant (LocalAppData root)', 'LocalAppDataFolder'.encode('ascii') in data)
    check('T0 test product name staged', 'Heddle (preserve-test)'.encode('ascii') in data)
    check('T0 NOT per-machine root', 'ProgramFiles64Folder'.encode('ascii') not in data)

def reg_set(name, value):
    k = winreg.CreateKeyEx(winreg.HKEY_CURRENT_USER, MEMKEY, 0, winreg.KEY_SET_VALUE)
    winreg.SetValueEx(k, name, 0, winreg.REG_SZ, value)
    winreg.CloseKey(k)

def reg_get(name):
    try:
        k = winreg.OpenKeyEx(winreg.HKEY_CURRENT_USER, MEMKEY)
        v, _ = winreg.QueryValueEx(k, name)
        winreg.CloseKey(k)
        # trailing separator is engine noise (MSI target paths carry it); normalize for comparisons
        return v.rstrip('\\') if isinstance(v, str) else v
    except OSError:
        return None

def reg_del(name):
    try:
        k = winreg.OpenKeyEx(winreg.HKEY_CURRENT_USER, MEMKEY, 0, winreg.KEY_SET_VALUE)
        winreg.DeleteValue(k, name)
        winreg.CloseKey(k)
    except OSError:
        pass

def msi(args, tag):
    log = os.path.join(SCRATCH, 'preserve_%s.log' % tag)
    cmd = [MSIEXEC] + args + ['/qn', '/L*v', log, '/L*i']
    # note: /qn must come once; build cleanly:
    cmd = [MSIEXEC] + args + ['/L*v', log] + ['/qn']
    t0 = time.time()
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=240)
        rc = p.returncode
    except subprocess.TimeoutExpired:
        rc = -99
    dt = time.time() - t0
    print('  msiexec %s -> rc=%d (%.1fs) log=%s' % (' '.join(a if len(a) < 40 else a[:37] + '...' for a in args), rc, dt, log), flush=True)
    return rc, log

def find_product_code():
    # search ALL hives/views: this host registered the per-user-scope test build under HKLM
    targets = []
    for hive in (winreg.HKEY_CURRENT_USER, winreg.HKEY_LOCAL_MACHINE):
        for sub in (r'Software\Microsoft\Windows\CurrentVersion\Uninstall',
                    r'Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall'):
            targets.append((hive, sub))
    for hive, sub in targets:
        try:
            root = winreg.OpenKeyEx(hive, sub)
        except OSError:
            continue
        i = 0
        while True:
            try:
                s = winreg.EnumKey(root, i)
            except OSError:
                break
            i += 1
            try:
                k = winreg.OpenKeyEx(root, s)
                dn, _ = winreg.QueryValueEx(k, 'DisplayName')
                winreg.CloseKey(k)
                if dn == 'Heddle (preserve-test)':
                    return s
            except OSError:
                continue
    return None

def files_at(install_dir, vst3_dir):
    host = os.path.join(install_dir, 'bin', 'heddle-host.exe')
    proxy = os.path.join(vst3_dir, 'HeddleControl.vst3', 'Contents', 'x86_64-win', 'HeddleControl.vst3')
    return os.path.isfile(host), os.path.isfile(proxy)

def remember_log_tail():
    p = os.path.expandvars(r'%USERPROFILE%\Heddle\remember.log')
    if not os.path.isfile(p):
        return ''
    with open(p, encoding='utf-8', errors='replace') as f:
        return f.read().strip().splitlines()[-1] if f else ''

def main():
    sanity()
    if not all(r[1] for r in RESULTS):
        print('SANITY FAILED - aborting'); sys.exit(1)

    # clean slate: purge ghost registrations from earlier runs, then dirs + keys
    for _ in range(5):
        ghost = find_product_code()
        if not ghost:
            break
        print('purging ghost product %s' % ghost, flush=True)
        msi(['/x', ghost], 'purge')
        time.sleep(1)
    if os.path.isdir(TESTROOT):
        shutil.rmtree(TESTROOT, ignore_errors=True)
    reg_del('InstallDir'); reg_del('Vst3Dir')

    # ---- T1: write side (seeded key -> install lands there) ----
    idir = os.path.join(TESTROOT, 'install1')
    vdir = os.path.join(TESTROOT, 'vst3-1')
    reg_set('InstallDir', idir)
    reg_set('Vst3Dir', vdir)
    rc, log = msi(['/i', MSI], 't1')
    check('T1 install rc=0', rc == 0, rc)
    host_ok, proxy_ok = files_at(idir, vdir)
    check('T1 files landed at remembered InstallDir', host_ok, idir)
    check('T1 VST3 landed at remembered Vst3Dir', proxy_ok, vdir)
    check('T1 key InstallDir survived install', reg_get('InstallDir') == idir, reg_get('InstallDir'))
    check('T1 key Vst3Dir survived install', reg_get('Vst3Dir') == vdir, reg_get('Vst3Dir'))
    tail = remember_log_tail()
    check('T1 remember.log appended', 'remember' in tail, tail[:120])
    check('T1 loader exe installed (single-MSI 0.1.15)',
          os.path.isfile(os.path.join(idir, 'loader', 'heddle_loader.exe')))
    check('T1 loader bat installed',
          os.path.isfile(os.path.join(idir, 'loader', 'run-loader-test.bat')))
    check('T1 loader fallback vst3 bundles',
          os.path.isdir(os.path.join(idir, 'loader', 'vst3', 'HeddleControl.vst3'))
          and os.path.isdir(os.path.join(idir, 'loader', 'vst3', 'HeddleRack.vst3')))
    pc = find_product_code()
    check('T1 product code found for uninstall', bool(pc), pc)
    if not pc:
        # debug: dump every Uninstall key mentioning Heddle (both hives, both views)
        for hive, hname in [(winreg.HKEY_CURRENT_USER, 'HKCU'), (winreg.HKEY_LOCAL_MACHINE, 'HKLM')]:
            for sub in [r'Software\Microsoft\Windows\CurrentVersion\Uninstall',
                        r'Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall']:
                try:
                    root = winreg.OpenKeyEx(hive, sub)
                except OSError:
                    continue
                i = 0
                while True:
                    try:
                        s = winreg.EnumKey(root, i)
                    except OSError:
                        break
                    i += 1
                    try:
                        k = winreg.OpenKeyEx(root, s + '\\')
                        dn, _ = winreg.QueryValueEx(k, 'DisplayName')
                    except OSError:
                        continue
                    if 'hedle' in str(dn).lower() or 'hedle' in s.lower():
                        print('   UNINST KEY: %s %s -> %s | %s' % (hname, sub.split('CurrentVersion')[0], s, dn), flush=True)
        print('cannot continue without ProductCode'); sys.exit(1)

    # ---- T2: survival across uninstall ----
    rc, _ = msi(['/x', pc], 't2')
    check('T2 uninstall rc=0', rc == 0, rc)
    time.sleep(2)
    gone = not os.path.exists(os.path.join(idir, 'bin', 'heddle-host.exe'))
    check('T2 files removed by uninstall', gone)
    check('T2 loader files removed by uninstall',
          not os.path.exists(os.path.join(idir, 'loader', 'heddle_loader.exe')))
    check('T2 KEY SURVIVES UNINSTALL (InstallDir)', reg_get('InstallDir') == idir, reg_get('InstallDir'))
    check('T2 KEY SURVIVES UNINSTALL (Vst3Dir)', reg_get('Vst3Dir') == vdir, reg_get('Vst3Dir'))

    # ---- T3: read side (fresh install picks remembered paths) ----
    rc, _ = msi(['/i', MSI], 't3')
    check('T3 reinstall rc=0', rc == 0, rc)
    host_ok, proxy_ok = files_at(idir, vdir)
    check('T3 reinstall landed at remembered paths', host_ok and proxy_ok)
    check('T3 keys unchanged', reg_get('InstallDir') == idir and reg_get('Vst3Dir') == vdir)

    # ---- T4: first install with EMPTY registry -> defaults + CA writes key ----
    rc, _ = msi(['/x', pc], 't4x')
    check('T4 uninstall-before rc=0', rc == 0, rc)
    time.sleep(1)
    check('T4 product unregistered before first-install test', find_product_code() is None, find_product_code())
    reg_del('InstallDir'); reg_del('Vst3Dir')
    la = os.path.expandvars(r'%LOCALAPPDATA%')
    rc, _ = msi(['/i', MSI], 't4')
    check('T4 first install rc=0', rc == 0, rc)
    d_host = os.path.join(la, 'Heddle', 'bin', 'heddle-host.exe')
    d_proxy = os.path.join(la, 'Common Files', 'VST3', 'HeddleControl.vst3', 'Contents', 'x86_64-win', 'HeddleControl.vst3')
    check('T4 defaulted to LocalAppData install dir', os.path.isfile(d_host), d_host)
    check('T4 defaulted VST3 dir populated', os.path.isfile(d_proxy), d_proxy)
    check('T4 CA wrote InstallDir default', reg_get('InstallDir') == os.path.join(la, 'Heddle'), reg_get('InstallDir'))
    check('T4 CA wrote Vst3Dir default', reg_get('Vst3Dir') == os.path.join(la, 'Common Files', 'VST3'), reg_get('Vst3Dir'))

    # ---- cleanup: uninstall test product, remove test dirs + keys ----
    msi(['/x', pc], 'cleanup')
    time.sleep(2)
    shutil.rmtree(TESTROOT, ignore_errors=True)
    shutil.rmtree(os.path.join(la, 'Heddle'), ignore_errors=True)
    shutil.rmtree(os.path.join(la, 'Common Files'), ignore_errors=True)
    reg_del('InstallDir'); reg_del('Vst3Dir')
    check('cleanup: test dirs gone', not os.path.exists(TESTROOT) and not os.path.exists(os.path.join(la, 'Heddle')))

    npass = sum(1 for _, ok, _ in RESULTS if ok)
    print('\n==== SUMMARY: %d/%d PASS ====' % (npass, len(RESULTS)))
    for name, ok, detail in RESULTS:
        if not ok:
            print('  FAILED: %s | %s' % (name, detail))
    sys.exit(0 if npass == len(RESULTS) else 2)

if __name__ == '__main__':
    main()
