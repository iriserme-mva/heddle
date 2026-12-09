"""A/B upgrade test: install the OLD-logic variant (no AllowSameVersionUpgrades),
then the NEW variant (AllowSameVersionUpgrades=yes) - the new install must
auto-remove the old product (same Version 0.1.16.0, same test UpgradeCode).
Verifies: single registration afterwards, ProductCode replaced, files present.
"""
import os, re, subprocess, sys, time, winreg

# Repo root = two levels up from scripts/dev/ (self-relative; no hardcoding).
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
STAGE = os.path.join(REPO, 'dist', 'ship-0.1.16')
WIX = r'D:\Hermes\MV\tools\wix314'   # machine-local WiX 3.14 portable
OBJ = os.path.join(REPO, 'installer', 'obj')
NAME = 'Heddle (preserve-test)'
UC_OLD = '7A1B6E52-9C3F-4D2A-B4E1-6F0D5C8A3E91'
UC_T = '7A1B6E52-9C3F-4D2A-B4E1-6F0D5C8A3E92'

def run(cmd, tag):
    r = subprocess.run(cmd, capture_output=True, text=True)
    print('[%s] rc=%d %s' % (tag, r.returncode, ' '.join(cmd[:3])))
    if r.returncode != 0:
        print((r.stdout or '')[-500:]); print((r.stderr or '')[-500:])
    return r.returncode

def variant_wxs(src_text, out_path):
    s = src_text
    subs = [('InstallScope="perMachine"', 'InstallScope="perUser"'),
            ('<Directory Id="ProgramFiles64Folder">', '<Directory Id="LocalAppDataFolder">'),
            ('UpgradeCode="%s"' % UC_OLD, 'UpgradeCode="%s"' % UC_T),
            ('<Product Id="*"\n           Name="Heddle"\n', '<Product Id="*"\n           Name="Heddle (preserve-test)"\n')]
    for old, new in subs:
        assert s.count(old) == 1, 'MISS: %r' % old[:60]
        s = s.replace(old, new)
    open(out_path, 'w', encoding='utf-8').write(s)

def build(wxs, wixobj, msi):
    assert run([os.path.join(WIX, 'candle.exe'), '-arch', 'x64',
                '-dHEDDLE_SRC=' + STAGE, '-out', wixobj, wxs], 'candle') == 0
    assert run([os.path.join(WIX, 'light.exe'), wixobj,
                '-ext', 'WixUIExtension', '-ext', 'WixUtilExtension',
                '-sice:ICE38', '-sice:ICE64', '-out', msi], 'light') == 0

def find_regs():
    found = []
    hives = [(winreg.HKEY_LOCAL_MACHINE, winreg.KEY_WOW64_64KEY),
             (winreg.HKEY_LOCAL_MACHINE, winreg.KEY_WOW64_32KEY),
             (winreg.HKEY_CURRENT_USER, 0)]
    sub = r'Software\Microsoft\Windows\CurrentVersion\Uninstall'
    for h in hives:
        try:
            k = winreg.OpenKeyEx(h[0], sub, 0, winreg.KEY_READ | h[1])
        except OSError:
            continue
        try:
            i = 0
            while True:
                try:
                    name = winreg.EnumKey(k, i)
                except OSError:
                    break
                i += 1
                try:
                    pk = winreg.OpenKeyEx(k, name)
                    dn = winreg.QueryValueEx(pk, 'DisplayName')[0]
                    if NAME.lower() in str(dn).lower():
                        loc = ''
                        try: loc = winreg.QueryValueEx(pk, 'InstallLocation')[0]
                        except OSError: pass
                        found.append((name, str(dn), str(loc)))
                except OSError:
                    pass
        finally:
            winreg.CloseKey(k)
    return found

def msi_install(msi, tag):
    log = os.path.join(OBJ, 'ab_%s.log' % tag)
    r = subprocess.run(['msiexec', '/i', msi, '/qn', '/norestart',
                        '/l*vx', log], capture_output=True, text=True)
    print('[install %s] rc=%d' % (tag, r.returncode))
    if r.returncode != 0:
        print(open(log, errors='replace').read()[-800:])
    return r.returncode

def msi_uninstall(code, tag):
    r = subprocess.run(['msiexec', '/x', code, '/qn', '/norestart'],
                       capture_output=True, text=True)
    print('[uninstall %s %s] rc=%d' % (tag, code[:8], r.returncode))
    return r.returncode

# ---- purge any leftover test registrations ----
for c, n, l in find_regs():
    print('purging leftover', c, n)
    msi_uninstall(c, 'purge')
    time.sleep(1)

# ---- old variant (wxs WITHOUT AllowSameVersionUpgrades, from HEAD~1) ----
old_wxs_txt = subprocess.run(['git', '-C', REPO, 'show', 'HEAD~1:installer/heddle.msi.wxs'],
                             capture_output=True, text=True).stdout
assert 'AllowSameVersionUpgrades' not in old_wxs_txt, 'HEAD~1 unexpectedly has the fix'
old_wxs = os.path.join(OBJ, 'ab_old_peruser.wxs')
old_msi = os.path.join(OBJ, 'ab_old_peruser.msi')
variant_wxs(old_wxs_txt, old_wxs)
build(old_wxs, os.path.join(OBJ, 'ab_old_peruser.wixobj'), old_msi)

# ---- new variant (current wxs WITH the fix) ----
new_wxs = os.path.join(OBJ, 'heddle_test_peruser.wxs')
new_msi = os.path.join(OBJ, 'heddle_test_peruser.msi')
if not os.path.exists(new_msi) or os.path.getmtime(new_msi) < os.path.getmtime(
        os.path.join(REPO, 'installer', 'heddle.msi.wxs')):
    cur_txt = open(os.path.join(REPO, 'installer', 'heddle.msi.wxs'), encoding='utf-8').read()
    assert 'AllowSameVersionUpgrades="yes"' in cur_txt
    variant_wxs(cur_txt, new_wxs)
    build(new_wxs, os.path.join(OBJ, 'heddle_test_peruser.wixobj'), new_msi)

# ---- A: install old ----
assert msi_install(old_msi, 'old') == 0
time.sleep(2)
regs = find_regs()
print('after OLD install: %d reg(s)' % len(regs))
assert len(regs) == 1, regs
old_code = regs[0][0]

# ---- B: install new over it ----
assert msi_install(new_msi, 'new') == 0
time.sleep(2)
regs = find_regs()
print('after NEW install: %d reg(s): %s' % (len(regs), [(c[:8], l) for c, n, l in regs]))
assert len(regs) == 1, 'expected EXACTLY ONE registration (old auto-removed), got %d' % len(regs)
new_code, _, new_loc = regs[0]
assert new_code != old_code, 'ProductCode unchanged - old was NOT replaced'
assert new_loc and os.path.isdir(new_loc), 'InstallLocation missing: %r' % new_loc
# files present?
loader = os.path.join(new_loc, 'loader', 'heddle_loader.exe')
print('loader exe present:', os.path.exists(loader), loader)
assert os.path.exists(loader), 'loader exe missing after upgrade'

# ---- cleanup ----
msi_uninstall(new_code, 'final')
time.sleep(1)
left = find_regs()
print('leftover regs: %d' % len(left))
assert not left, left
print('==== A/B UPGRADE TEST PASS ====')
