"""tools/picture_check.py on made-up pictures: no game, no GPU.

- read_bmp reads the 32-bit top-down BMP NicoEngine's --shot writes, and a
  24-bit bottom-up one;
- difference counts the pixels past the tolerance, and write_png writes a PNG;
- shoot and compare run end to end with a stand-in for NicoEngine.exe: the
  same pictures with a little noise are "as before", a changed patch is
  CHANGED and gets a picture of the differences.

Usage: python tests/picture_check_test.py
"""
import os
import struct
import subprocess
import sys
import tempfile
import zlib

ENGINE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = os.path.join(ENGINE, "tools", "picture_check.py")
sys.dont_write_bytecode = True   # (no __pycache__ left in tools/)
sys.path.insert(0, os.path.join(ENGINE, "tools"))
import picture_check as pc  # noqa: E402

failures = []


def check(what, ok):
    print(("ok   " if ok else "FAIL ") + what)
    if not ok:
        failures.append(what)


def bmp32(w, h, pixel):
    px = b"".join(bytes(pixel(x, y)) + b"\xff" for y in range(h) for x in range(w))
    return struct.pack("<2sIHHI", b"BM", 54 + len(px), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0) + px


def bmp24_bottom_up(w, h, pixel):
    stride = (w * 3 + 3) & ~3
    rows = b"".join(b"".join(bytes(pixel(x, y)) for x in range(w)).ljust(stride, b"\0") for y in reversed(range(h)))
    return struct.pack("<2sIHHI", b"BM", 54 + len(rows), 0, 0, 54) + struct.pack("<IiiHHIIiiII", 40, w, h, 1, 24, 0, 0, 0, 0, 0, 0) + rows


# A stand-in for NicoEngine.exe: writes --shot's picture, a gradient; the
# snapshot's name says what else ("patch": a dark patch), and each take
# changes a few pixels (the engine's own noise)
STAND_IN = r'''
import random, struct, sys
a = sys.argv[1:]
shot = a[a.index("--shot") + 1]
w, h = map(int, a[a.index("--size") + 1].split("x"))
px = bytearray()
for y in range(h):
    for x in range(w):
        px += bytes(((x * 3) & 255, (y * 2) & 255, (x + y) & 255, 255))
for _ in range(10):
    i = random.randrange(w * h) * 4
    px[i] = (px[i] + 40) & 255
if "patch" in a[0]:
    for y in range(10, 30):
        for x in range(10, 50):
            px[(y * w + x) * 4 + 2] = 0
open(shot, "wb").write(struct.pack("<2sIHHI", b"BM", 54 + len(px), 0, 0, 54) +
                       struct.pack("<IiiHHIIiiII", 40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0) + px)
'''


def main():
    with tempfile.TemporaryDirectory() as tmp:
        p32 = os.path.join(tmp, "a.bmp")
        open(p32, "wb").write(bmp32(5, 3, lambda x, y: (x, y, 7)))
        pic = pc.read_bmp(p32)
        check("read_bmp: a 32-bit top-down BMP", (pic.w, pic.h) == (5, 3) and pic.bgra[4 * (2 * 5 + 4):4 * (2 * 5 + 4) + 3] == bytes((4, 2, 7)))
        p24 = os.path.join(tmp, "b.bmp")
        open(p24, "wb").write(bmp24_bottom_up(5, 3, lambda x, y: (x, y, 7)))
        pic24 = pc.read_bmp(p24)
        check("read_bmp: a 24-bit bottom-up BMP reads the same", pic24.bgra[:] == bytes(b if i % 4 != 3 else 0 for i, b in enumerate(pic.bgra)))

        other = pc.Picture(pic.w, pic.h, bytes(pic.bgra[:4]) + bytes((pic.bgra[4] + 20,)) + pic.bgra[5:])
        d, per = pc.difference(pic, other, 8)
        check("difference: one pixel of 15 past the tolerance", abs(d["changed"] - 100 / 15) < 1e-9 and d["max"] == 20 and per[1] == 20)
        d, _ = pc.difference(pic, pc.Picture(pic.w, pic.h, bytes(pic.bgra[:4]) + bytes((pic.bgra[4] + 5,)) + pic.bgra[5:]), 8)
        check("difference: one within the tolerance is not counted", d["changed"] == 0 and d["max"] == 5)

        png = os.path.join(tmp, "d.png")
        pc.write_png(png, pic.w, pic.h, pc.diff_picture(other, per, 8))
        data = open(png, "rb").read()
        check("write_png: a PNG of the size asked", data[:8] == b"\x89PNG\r\n\x1a\n" and struct.unpack(">II", data[16:24]) == (5, 3))
        raw = zlib.decompress(data[data.index(b"IDAT") + 4:data.index(b"IEND") - 8])
        check("diff_picture: the pixel that differs is red", raw[1 + 3:1 + 6] == bytes((148, 0, 0)))

        # shoot and compare, with the stand-in
        engine = os.path.join(tmp, "stand_in.py")
        open(engine, "w").write(STAND_IN)
        if os.name == "nt":
            exe = os.path.join(tmp, "NicoEngine.bat")
            open(exe, "w").write(f'@"{sys.executable}" "{engine}" %*\n')
        else:
            exe = os.path.join(tmp, "NicoEngine.exe")
            open(exe, "w").write(f'#!/bin/sh\nexec "{sys.executable}" "{engine}" "$@"\n')
            os.chmod(exe, 0o755)
        snaps = os.path.join(tmp, "snaps")
        os.makedirs(snaps)
        for name in ("plain.bin", "patch.bin"):
            open(os.path.join(snaps, name), "wb").close()
        listing = os.path.join(tmp, "list.txt")
        open(listing, "w").write(f'# the same snapshot for both: no patch\nplain  "{os.path.join(snaps, "plain.bin")}"\n'
                                 f'patch  {os.path.join(snaps, "plain.bin")}  --set fx_bloom=0\n')

        def run(*args):
            return subprocess.run([sys.executable, TOOL] + list(args), capture_output=True, text=True)

        before, after = os.path.join(tmp, "before"), os.path.join(tmp, "after")
        r1 = run("shoot", listing, before, "--engine", exe, "--size", "320x240", "--frames", "2")
        check("shoot: a list file, two takes each", r1.returncode == 0 and os.path.exists(os.path.join(before, "patch.2.bmp")))
        r2 = run("shoot", snaps, after, "--engine", exe, "--size", "320x240", "--frames", "2")
        check("shoot: a folder of snapshots", r2.returncode == 0 and os.path.exists(os.path.join(after, "plain.bmp")))
        r3 = run("compare", before, after)
        lines = {line.split()[0]: line for line in r3.stdout.splitlines() if line.split()}
        check("compare: the same picture with noise is as before", "as the engine's own noise" in lines.get("plain", "") or "the same" in lines.get("plain", ""))
        check("compare: the patch is CHANGED, and the run ends with 1", "CHANGED" in lines.get("patch", "") and r3.returncode == 1)
        check("compare: a picture of where it changed", os.path.exists(os.path.join(after, "diff", "patch.png")))
        if failures:
            print(r1.stdout, r1.stderr, r2.stdout, r2.stderr, r3.stdout, r3.stderr)
    print(f"{len(failures)} failed" if failures else "all passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
