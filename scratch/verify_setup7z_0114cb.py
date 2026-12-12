import py7zr, os, hashlib, shutil
repo = "D:/Hermes/MV/projects/heddle"
msi  = repo + "/dist/heddle-0.1.14-win-x64.msi"
readme = repo + "/dist/pkg_stage_0114c/README-install.txt"
out  = repo + "/dist/heddle-0.1.14-setup-x64.7z"
def h(p): return hashlib.sha256(open(p,'rb').read()).hexdigest()
tmp = repo + "/dist/.setupcheck"
shutil.rmtree(tmp, ignore_errors=True)
with py7zr.SevenZipFile(out, 'r') as z:
    print("names:", z.getnames())
    z.extractall(tmp)
g_msi = tmp + "/heddle-0.1.14-setup-x64"
g_rd  = tmp + "/README-install.txt"
m1 = hashlib.sha256(open(g_msi,'rb').read()).hexdigest()
m2 = h(msi)
r1 = hashlib.sha256(open(g_rd,'rb').read()).hexdigest()
r2 = h(readme)
print("msi entry  sha256:", m1)
print("source msi sha256:", m2, "MATCH:", m1==m2)
print("readme entry sha256:", r1)
print("source readme sha256:", r2, "MATCH:", r1==r2)
print("extracted msi size:", os.path.getsize(g_msi))
raw = open(out,'rb').read()
print("raw leak '.msi':", b'.msi' in raw, "| raw 'setup-x64' present:", b'heddle-0.1.14-setup-x64' in raw)
print("7z size:", os.path.getsize(out))
shutil.rmtree(tmp, ignore_errors=True)
print("DONE")
