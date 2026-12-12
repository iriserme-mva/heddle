import py7zr, os, hashlib
repo = "D:/Hermes/MV/projects/heddle"
msi  = repo + "/dist/heddle-0.1.14-win-x64.msi"
readme = repo + "/dist/pkg_stage_0114c/README-install.txt"
out  = repo + "/dist/heddle-0.1.14-setup-x64.7z"
if os.path.exists(out): os.remove(out)
def h(p): return hashlib.sha256(open(p,'rb').read()).hexdigest()
with py7zr.SevenZipFile(out, 'w') as z:
    z.write(msi, "heddle-0.1.14-setup-x64")
    z.write(readme, "README-install.txt")
with py7zr.SevenZipFile(out, 'r') as z:
    print("names:", z.getnames())
    z.reset()
    blob = z.read("heddle-0.1.14-setup-x64")
    got = hashlib.sha256(blob[0]).hexdigest()
print("msi entry sha256:", got)
print("source msi sha256:", h(msi))
print("MATCH:", got == h(msi))
print("7z size:", os.path.getsize(out))
