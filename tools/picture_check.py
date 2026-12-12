"""Checks that a change of the renderer leaves the picture as it was.

NicoEngine.exe draws saved snapshots of the games (F9 in a game) with --shot,
before and after a change, and this compares the pictures pixel by pixel:
a number for each one and a picture of where they differ.

    python tools/picture_check.py shoot SNAPSHOTS OUT [--engine EXE] [--size WxH] [--frames N] [--once]
    python tools/picture_check.py compare BEFORE AFTER [--tolerance N]

SNAPSHOTS: a folder of snapshots (every .bin in it, each named by its file),
or a text file with one picture a line:

    night_rain   D:\\Emus\\LostWorldNative\\out\\checks\\snap_51234.bin
    boss_hud     D:\\Emus\\LostWorldNative\\out\\checks\\snap_80211.bin  --aspect 4:3
    no_bloom     D:\\Emus\\LostWorldNative\\out\\checks\\snap_80211.bin  --set fx_bloom=0

the picture's name, the snapshot, and anything else for NicoEngine.exe ("#"
starts a comment). A snapshot can be kept anywhere inside its game's folder
(say out\\checks, where F9 does not write), never in this repository: it
holds what was read from the ROM.

shoot: each picture is taken twice, to see how much the same engine differs
from itself (the temporal effects, the rain); OUT gets <name>.bmp, <name>.2.bmp
and picture_check.json. --once takes one. --engine: NicoEngine.exe (default:
the one build_engine.bat leaves at this repository's root). --size: the
window's inside (1280x720; it must fit the screen). --frames: pictures drawn
before the one kept (60). The settings are the game's own (its
save\\nico_engine), the same for both runs as long as they are not changed in
between.

compare: for each picture in both folders, how many pixels differ by more
than --tolerance (in 0-255 steps, 8), and by how much. A picture counts as
changed when more of it differs than the same engine differed from itself
(plus a little). AFTER\\diff\\<name>.png shows where: the after picture
dimmed to grey, what differs in red. Ends with 1 when a picture changed or is
missing, 0 otherwise.

A usual round:

    python tools\\picture_check.py shoot D:\\checks\\lw.txt D:\\checks\\before
    (switch to the branch, build_engine.bat)
    python tools\\picture_check.py shoot D:\\checks\\lw.txt D:\\checks\\after
    python tools\\picture_check.py compare D:\\checks\\before D:\\checks\\after

Only Python's standard library is used.
"""
import argparse
import json
import os
import shlex
import struct
import subprocess
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
INFO = "picture_check.json"
# A picture counts as changed when the share of its pixels that differ is
# more than this many times the engine's own noise, plus SLACK percent
NOISE_TIMES = 2.0
SLACK = 0.05


# --- Pictures -----------------------------------------------------------------

class Picture:
    """A picture as rows of BGRA bytes, top row first"""

    def __init__(self, w, h, bgra):
        self.w, self.h, self.bgra = w, h, bgra


def read_bmp(path):
    """A 24- or 32-bit uncompressed BMP, as NicoEngine's --shot writes it (32-bit, top-down)"""
    data = Path(path).read_bytes()
    if data[:2] != b"BM" or len(data) < 54:
        raise ValueError(f"{path} is no BMP")
    offset = struct.unpack_from("<I", data, 10)[0]
    w, h, planes, bits, compression = struct.unpack_from("<iiHHI", data, 18)
    if bits not in (24, 32) or compression not in (0, 3):
        raise ValueError(f"{path}: a {bits}-bit BMP (compression {compression}) is not read here")
    top_down = h < 0
    h = abs(h)
    step = bits // 8
    stride = (w * step + 3) & ~3
    out = bytearray(w * h * 4)
    for y in range(h):
        src = offset + (y if top_down else h - 1 - y) * stride
        row = data[src:src + w * step]
        if step == 4:
            out[y * w * 4:(y + 1) * w * 4] = row
        else:
            dst = y * w * 4
            for x in range(w):
                out[dst + 4 * x:dst + 4 * x + 3] = row[3 * x:3 * x + 3]
    return Picture(w, h, bytes(out))


def write_png(path, w, h, rgb):
    """An 8-bit RGB PNG of `rgb` (w * h * 3 bytes, top row first)"""
    raw = b"".join(b"\x00" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b"")
    Path(path).write_bytes(png)


def difference(a, b, tolerance):
    """How two pictures of one size differ: the share of pixels (percent) that
    differ by more than `tolerance` in a channel, the mean difference of those
    pixels and the largest one (0-255), and per pixel the largest channel
    difference (bytes)"""
    n = a.w * a.h
    if a.bgra == b.bgra:
        return {"changed": 0.0, "mean": 0.0, "max": 0}, bytes(n)
    pa, pb = a.bgra, b.bgra
    per = bytearray(n)
    changed = total = largest = 0
    for i in range(n):
        o = 4 * i
        d = max(abs(pa[o] - pb[o]), abs(pa[o + 1] - pb[o + 1]), abs(pa[o + 2] - pb[o + 2]))
        if d:
            per[i] = d
            if d > tolerance:
                changed += 1
                total += d
            if d > largest:
                largest = d
    return {"changed": 100.0 * changed / n, "mean": total / changed if changed else 0.0, "max": largest}, bytes(per)


def diff_picture(after, per, tolerance):
    """The after picture dimmed to grey, what differs by more than `tolerance` in red
    (brighter the more it differs), what differs less in dark orange"""
    out = bytearray(after.w * after.h * 3)
    p = after.bgra
    for i in range(after.w * after.h):
        d = per[i]
        o = 3 * i
        if d > tolerance:
            out[o] = min(255, 128 + d)
        elif d:
            out[o], out[o + 1] = 110, 50
        else:
            grey = (p[4 * i] + 2 * p[4 * i + 1] + p[4 * i + 2]) >> 3   # (a quarter of the light: what differs stands out)
            out[o] = out[o + 1] = out[o + 2] = grey
    return bytes(out)


# --- shoot --------------------------------------------------------------------

def read_cases(source):
    """[(name, snapshot, [engine arguments])] from a folder of snapshots or a list file"""
    source = Path(source)
    if source.is_dir():
        return [(p.stem, str(p), []) for p in sorted(source.glob("*.bin"))]
    cases = []
    for number, line in enumerate(source.read_text(encoding="utf-8").splitlines(), 1):
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        # (posix=False keeps a path's backslashes; quotes around a path with spaces are taken off)
        words = [w[1:-1] if len(w) > 1 and w[0] == w[-1] == '"' else w for w in shlex.split(line, posix=False)]
        if len(words) < 2:
            sys.exit(f"{source}:{number}: a name and a snapshot are needed")
        cases.append((words[0], words[1], words[2:]))
    names = [c[0] for c in cases]
    for name in names:
        if names.count(name) > 1:
            sys.exit(f"{source}: the name {name} is given twice")
    return cases


def engine_commit(engine):
    """The commit of the checkout the engine was built in, when it is one"""
    try:
        out = subprocess.run(["git", "-C", str(Path(engine).parent), "rev-parse", "HEAD"], capture_output=True, text=True, timeout=20)
        dirty = subprocess.run(["git", "-C", str(Path(engine).parent), "status", "--porcelain", "--untracked-files=no"],
                               capture_output=True, text=True, timeout=20)
        if out.returncode == 0:
            return out.stdout.strip() + (" (with changes)" if dirty.stdout.strip() else "")
    except (OSError, subprocess.SubprocessError):
        pass
    return ""


def take(engine, snapshot, extra, path, size, frames):
    """One picture of NicoEngine.exe's --shot; the error, or ''"""
    if os.path.exists(path):
        os.remove(path)
    command = [str(engine), snapshot, "--shot", str(path), "--frames", str(frames), "--size", size] + extra
    try:
        # (the first run after the shaders change compiles the pipelines: minutes)
        run = subprocess.run(command, capture_output=True, text=True, timeout=900)
    except subprocess.TimeoutExpired:
        return "NicoEngine.exe did not end in 15 minutes"
    except OSError as e:
        return f"NicoEngine.exe could not be started: {e}"
    if run.returncode != 0 or not os.path.exists(path):
        said = (run.stdout + run.stderr).strip().splitlines()
        return f"no picture (exit {run.returncode})" + (": " + said[-1] if said else "")
    for line in (run.stdout + run.stderr).splitlines():
        if "does not fit this screen" in line:
            print("   ", line.strip())
    return ""


def shoot(args):
    engine = (Path(args.engine) if args.engine else ROOT / "NicoEngine.exe").resolve()
    if not engine.exists():
        sys.exit(f"No {engine}: build the engine (build_engine.bat) or give --engine")
    cases = read_cases(args.snapshots)
    if not cases:
        sys.exit(f"No snapshot in {args.snapshots}")
    out = Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    info = {"engine": str(engine), "commit": engine_commit(engine), "size": args.size, "frames": args.frames,
            "when": time.strftime("%Y-%m-%d %H:%M:%S"), "pictures": {}}
    failed = 0
    for name, snapshot, extra in cases:
        print(f"{name}: {snapshot} {' '.join(extra)}".rstrip())
        first = out / f"{name}.bmp"
        error = take(engine, snapshot, extra, first, args.size, args.frames)
        entry = {"snapshot": snapshot, "arguments": extra}
        if error:
            print("    " + error)
            entry["error"] = error
            failed += 1
        elif not args.once:
            second = out / f"{name}.2.bmp"
            error = take(engine, snapshot, extra, second, args.size, args.frames)
            if error:
                print("    second take: " + error)
                entry["error"] = "second take: " + error
                failed += 1
            else:
                a, b = read_bmp(first), read_bmp(second)
                if (a.w, a.h) != (b.w, b.h):
                    entry["noise"] = None
                    print("    the two takes are not of the same size")
                else:
                    noise, _ = difference(a, b, args.tolerance)
                    entry["noise"] = noise
                    print(f"    taken twice: {noise['changed']:.3f} % of the pixels differ between the two")
        info["pictures"][name] = entry
    (out / INFO).write_text(json.dumps(info, indent=2), encoding="utf-8")
    print(f"{len(cases) - failed} of {len(cases)} pictures in {out}" + (f" (engine {info['commit'][:12]})" if info["commit"] else ""))
    return 1 if failed else 0


# --- compare ------------------------------------------------------------------

def read_info(folder):
    path = Path(folder) / INFO
    return json.loads(path.read_text(encoding="utf-8")) if path.exists() else {"pictures": {}}


def compare(args):
    before, after = Path(args.before), Path(args.after)
    info_b, info_a = read_info(before), read_info(after)
    names = sorted({p.stem for p in before.glob("*.bmp") if not p.stem.endswith(".2")} |
                   {p.stem for p in after.glob("*.bmp") if not p.stem.endswith(".2")})
    if not names:
        sys.exit(f"No pictures in {before} or {after}: take them with shoot first")
    report = Path(args.report) if args.report else after / "diff"
    report.mkdir(parents=True, exist_ok=True)
    for label, info in (("before", info_b), ("after", info_a)):
        if info.get("commit"):
            print(f"{label}: engine {info['commit']}, {info.get('size', '?')}, {info.get('frames', '?')} pictures drawn")
    if info_b.get("size") and info_a.get("size") and info_b["size"] != info_a["size"]:
        print(f"The two were taken at different sizes ({info_b['size']}, {info_a['size']}): every picture will differ")
    print(f"{'picture':24} {'differ':>9} {'noise':>8} {'mean':>6} {'max':>5}  verdict")
    worse = 0
    for name in names:
        fb, fa = before / f"{name}.bmp", after / f"{name}.bmp"
        if not fb.exists() or not fa.exists():
            print(f"{name:24} {'':>9} {'':>8} {'':>6} {'':>5}  missing {'before' if not fb.exists() else 'after'}")
            worse += 1
            continue
        a, b = read_bmp(fb), read_bmp(fa)
        if (a.w, a.h) != (b.w, b.h):
            print(f"{name:24} {'':>9} {'':>8} {'':>6} {'':>5}  sizes differ ({a.w}x{a.h}, {b.w}x{b.h})")
            worse += 1
            continue
        d, per = difference(a, b, args.tolerance)
        # (the engine's own noise on this picture: how much its two takes differ, the larger of the two runs')
        noise = 0.0
        for folder, first in ((before, a), (after, b)):
            second = folder / f"{name}.2.bmp"
            if second.exists():
                again = read_bmp(second)
                if (again.w, again.h) == (first.w, first.h):
                    noise = max(noise, difference(first, again, args.tolerance)[0]["changed"])
        allowed = noise * NOISE_TIMES + SLACK
        if d["changed"] == 0:
            verdict = "the same"
        elif d["changed"] <= allowed:
            verdict = "as the engine's own noise"
        else:
            verdict = "CHANGED"
            worse += 1
        if d["changed"] > 0:
            write_png(report / f"{name}.png", b.w, b.h, diff_picture(b, per, args.tolerance))
        print(f"{name:24} {d['changed']:8.3f}% {noise:7.3f}% {d['mean']:6.1f} {d['max']:5d}  {verdict}")
    print(f"{len(names) - worse} of {len(names)} pictures as before" + (f"; where they differ: {report}" if any(report.glob('*.png')) else ""))
    return 1 if worse else 0


def main():
    parser = argparse.ArgumentParser(description="Compares the engine's pictures of saved snapshots before and after a change.")
    sub = parser.add_subparsers(dest="what", required=True)
    s = sub.add_parser("shoot", help="take the pictures of the snapshots with one NicoEngine.exe")
    s.add_argument("snapshots", help="a folder of snapshots, or a list file (name, snapshot, arguments)")
    s.add_argument("out", help="the folder the pictures go to")
    s.add_argument("--engine", help="NicoEngine.exe (default: the one at this repository's root)")
    s.add_argument("--size", default="1280x720", help="the window's inside, WxH (1280x720)")
    s.add_argument("--frames", type=int, default=60, help="pictures drawn before the one kept (60)")
    s.add_argument("--once", action="store_true", help="one take of each, without measuring the engine's own noise")
    s.add_argument("--tolerance", type=int, default=8, help=argparse.SUPPRESS)
    c = sub.add_parser("compare", help="compare two folders of pictures")
    c.add_argument("before")
    c.add_argument("after")
    c.add_argument("--tolerance", type=int, default=8, help="a difference in a channel up to this (0-255) is not counted (8)")
    c.add_argument("--report", help="where the pictures of the differences go (default: AFTER\\diff)")
    args = parser.parse_args()
    return shoot(args) if args.what == "shoot" else compare(args)


if __name__ == "__main__":
    sys.exit(main())
