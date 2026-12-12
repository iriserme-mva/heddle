import py7zr, os, hashlib
repo = "D:/Hermes/MV/projects/heddle"
msi  = repo + "/dist/heddle-0.1.14-win-x64.msi"
out  = repo + "/dist/heddle-0.1.14-setup-x64.7z"
def h(p): return hashlib.sha256(open(p,'rb').read()).hexdigest()
with py7zr.SevenZipFile(out, 'r') as z:
    print("names:", z.getnames())
    allf = z.readall()
    blob = allf["heddle-0.1.14-setup-x64"].read()
    got = hashlib.sha256(blob).hexdigest()
print("msi entry sha256:", got)
print("source msi sha256:", h(msi))
print("MATCH:", got == h(msi))
print("7z size:", os.path.getsize(out))
# raw-byte leak scan: no '.msi' or 'exe' plaintext name in the raw file
raw = open(out,'rb').read()
print("raw leak .msi:", b'.msi' in raw, "| raw leak 'exe':", b'.exe' in raw)
