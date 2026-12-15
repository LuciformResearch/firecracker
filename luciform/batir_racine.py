import os, shutil, subprocess, sys, sysconfig, importlib
R = sys.argv[1]
BIN = "bash sh ls cat grep sed awk jq sqlite3 magick ffmpeg python3 env sort head tail wc cut tr xargs find mkdir rm cp mv date sleep echo tee uniq".split()
PAQ = "numpy pandas matplotlib mpl_toolkits PIL dateutil pytz pyparsing cycler kiwisolver fontTools packaging contourpy".split()
AUTRES = ["/etc/ImageMagick-7"] + __import__("glob").glob("/usr/lib/ImageMagick-7*")
def copie(src):
    dst = os.path.join(R, src.lstrip("/"))
    if os.path.lexists(dst): return
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    if os.path.islink(src):
        cible = os.readlink(src); os.symlink(cible, dst)
        copie(os.path.normpath(os.path.join(os.path.dirname(src), cible)))
    elif os.path.isdir(src): shutil.copytree(src, dst, symlinks=True, ignore=shutil.ignore_patterns("__pycache__", "tests", "test"))
    else: shutil.copy2(src, dst)
def libs(f):
    out = subprocess.run(["ldd", f], capture_output=True, text=True).stdout
    for l in out.splitlines():
        p = l.split("=>")[-1].strip().split(" (")[0].strip()
        if p.startswith("/"): copie(p)
# Les paquets de base d'un vrai shell, tous leurs exécutables : une liste à la main oubliait `yes`, `seq` ou `dd`.
PAQUETS_DE_BASE = "coreutils findutils diffutils gzip tar xz which procps-ng util-linux".split()
for paquet in PAQUETS_DE_BASE:
    for f in subprocess.run(["pacman", "-Qlq", paquet], capture_output=True, text=True).stdout.split():
        if f.startswith("/usr/bin/") and os.path.isfile(f) and os.access(f, os.X_OK): BIN.append(os.path.basename(f))
for b in sorted(set(BIN)):
    p = shutil.which(b)
    if p: copie(p); libs(os.path.realpath(p))
std = sysconfig.get_paths()["stdlib"]; site = sysconfig.get_paths()["purelib"]
for e in os.listdir(std):
    if e in ("site-packages", "test", "idlelib", "tkinter", "turtledemo", "ensurepip"): continue
    copie(os.path.join(std, e))
copie(os.path.join(site, "six.py"))
for m in PAQ:
    mod = importlib.import_module(m)
    d = list(mod.__path__)[0] if getattr(mod, "__file__", None) is None else os.path.dirname(mod.__file__); copie(d)
for a in AUTRES: copie(a)
for racine, _, fichiers in os.walk(R):
    for f in fichiers:
        if f.endswith(".so") or ".so." in f: libs(os.path.join(racine, f))
for d in ("dev", "proc", "sys", "tmp", "work/in", "work/out", "etc", "sbin"): os.makedirs(os.path.join(R, d), exist_ok=True)
# Les liens de la racine, comme sur l hôte : le chargeur est cherché sous /lib64.
for l, c in (("bin", "usr/bin"), ("lib", "usr/lib"), ("lib64", "usr/lib64")):
    if not os.path.lexists(os.path.join(R, l)): os.symlink(c, os.path.join(R, l))
# Le manifeste : chaque fichier copié, son paquet d origine et sa version, pour épingler l image par release.
import hashlib
paquets = {}
for racine, _, fichiers in os.walk(R):
    for f in fichiers:
        p = os.path.join(racine, f); h = "/" + os.path.relpath(p, R)
        if os.path.islink(p): continue
        o = subprocess.run(["pacman", "-Qoq", h], capture_output=True, text=True).stdout.strip()
        if o: paquets.setdefault(o, 0); paquets[o] += 1
with open(os.path.join(os.path.dirname(R.rstrip("/")), "manifeste.txt"), "w") as m:
    for p in sorted(paquets):
        v = subprocess.run(["pacman", "-Q", p], capture_output=True, text=True).stdout.strip()
        m.write(f"{v}\t{paquets[p]} fichiers\n")
open(os.path.join(R, "etc/passwd"), "w").write("root:x:0:0::/work/out:/bin/bash\n")
