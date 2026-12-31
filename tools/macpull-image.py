#!/usr/bin/env python3
"""macpull-image.py -- put what macpull.sh fetched into an HFS disk image.

  macpull-image.py PULLDIR DIRS.txt ROOT IMAGE VOLNAME

PULLDIR   macpull.sh's OUTDIR (N.bin + manifest.txt)
DIRS.txt  the folders, as `find ROOT -type d` prints them (empty ones too)
ROOT      the Mac path that becomes the top of the volume
IMAGE     the disk image to write (raw HFS, for any Mac emulator)
VOLNAME   its volume name

Needs hfsutils (hformat, hmkdir, hcopy). Folder names come from MacShell
as UTF-8 with a ':' standing for a '/' in the name; both are turned back.
File names come from the MacBinary headers, byte for byte.
"""
import os, subprocess, sys, struct

def die(m):
    sys.exit("macpull-image: " + m)

def mac(comp):
    """One path component, MacShell's form -> HFS bytes."""
    b = comp.replace(":", "/").encode("mac_roman")
    if len(b) > 31:
        die("name longer than 31 bytes: %r" % comp)
    return b

def hpath(root, p):
    rel = p[len(root):].strip("/")
    out = b":"
    if rel:
        out += b":".join(mac(c) for c in rel.split("/"))
    return out

def run(*a):
    r = subprocess.run(a, capture_output=True)
    return r.returncode, (r.stdout + r.stderr).decode("latin-1").strip()

def main():
    if len(sys.argv) != 6:
        die(__doc__.strip().splitlines()[2].strip())
    pull, dirsf, root, image, vol = sys.argv[1:]
    root = root.rstrip("/")
    man = []
    for line in open(os.path.join(pull, "manifest.txt"), encoding="utf-8"):
        i, p = line.rstrip("\n").split("\t", 1)
        man.append((int(i), p))
    dirs = [l.rstrip("\n") for l in open(dirsf, encoding="utf-8") if l.strip()]

    # size: the forks rounded up to a block each, plus room for the catalog
    blk = 4096
    total = 0
    for i, _ in man:
        f = os.path.join(pull, "%d.bin" % i)
        if os.path.exists(f):
            with open(f, "rb") as fh:
                dl, rl = struct.unpack(">II", fh.read(128)[83:91])
            total += (dl + blk - 1) // blk * blk + (rl + blk - 1) // blk * blk
    size = int(total * 1.10) + (len(man) + len(dirs)) * 2048 + 8 * 2**20
    size = (size + 2**20 - 1) // 2**20 * 2**20
    if size > 2 * 2**30 - 2**20:
        die("more than an HFS volume holds (2 GB)")

    with open(image, "wb") as fh:
        fh.truncate(size)
    rc, msg = run("hformat", "-l", vol, image)
    if rc:
        die("hformat: " + msg)
    rc, msg = run("hmount", image)
    if rc:
        die("hmount: " + msg)
    bad = 0
    try:
        for d in sorted(dirs, key=lambda s: s.count("/")):
            if d.rstrip("/") == root:
                continue
            rc, msg = run("hmkdir", hpath(root, d))
            if rc:
                print("folder:", d, msg); bad += 1
        for i, p in man:
            f = os.path.join(pull, "%d.bin" % i)
            if not os.path.exists(f):
                print("not fetched:", p); bad += 1
                continue
            # The file's own name comes from its MacBinary header: the
            # text lists lose control characters such as the CR in "Icon\r".
            with open(f, "rb") as fh:
                h = fh.read(128)
            dst = hpath(root, p.rsplit("/", 1)[0]).rstrip(b":") + b":" + \
                h[2:2 + h[1]]
            rc, msg = run("hcopy", "-m", f, dst)
            if rc:
                print("copy:", p, msg); bad += 1
    finally:
        run("humount")
    print("%s: %d MB, %d files, %d folders, %d problems"
          % (image, size >> 20, len(man), len(dirs), bad))
    return 1 if bad else 0

sys.exit(main())
