"""Build a per-user TEST variant of installer/heddle.msi.wxs (no admin needed).

Identical CA / RegistrySearch / UI / component logic to the real per-machine
wxs; differs ONLY in:
  - InstallScope perMachine -> perUser
  - root folder ProgramFiles64Folder -> LocalAppDataFolder (%LOCALAPPDATA%)
  - UpgradeCode last digit 1 -> 2 (test-only, never collides with real product)

Usage: python make_test_peruser_wxs.py  -> installer/obj/heddle_test_peruser.wxs
"""
import os, re, sys
# Repo root = two levels up from scripts/dev/ (self-relative; no hardcoding).
REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(REPO, 'installer', 'heddle.msi.wxs')
OUT = os.path.join(REPO, 'installer', 'obj', 'heddle_test_peruser.wxs')

src = open(SRC, encoding='utf-8').read()

n = 0
def sub1(old, new):
    global src, n
    assert src.count(old) == 1, 'MISS(%d): %r' % (src.count(old), old[:70])
    src = src.replace(old, new)
    n += 1

sub1('InstallScope="perMachine"', 'InstallScope="perUser"')
sub1('<Directory Id="ProgramFiles64Folder">', '<Directory Id="LocalAppDataFolder">')
sub1('UpgradeCode="7A1B6E52-9C3F-4D2A-B4E1-6F0D5C8A3E91"',
     'UpgradeCode="7A1B6E52-9C3F-4D2A-B4E1-6F0D5C8A3E92"')
sub1('<Product Id="*"\n           Name="Heddle"\n',
     '<Product Id="*"\n           Name="Heddle (preserve-test)"\n')

os.makedirs(os.path.dirname(OUT), exist_ok=True)
open(OUT, 'w', encoding='utf-8').write(src)
print('wrote %s (%d substitutions)' % (OUT, n))

# sanity: the four remember-paths fixes must be present
for token in ('BinaryKey="HeddleRememberPathsVbsBin"',
              'After="InstallFiles"',
              'NOT REMOVE',
              'HeddlePrevInstallDir', 'HeddlePrevVst3Dir',
              'Name="HeddleControl.vst3"', 'Name="HeddleRack.vst3"'):
    assert token in src, 'MISSING FIX: ' + token
print('all remember-paths + rename tokens present')
