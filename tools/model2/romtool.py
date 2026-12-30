"""Extracts the memory regions of a Model 2 game from the player's own zip of
its ROM, without modifying it. Writes flat binaries to data/<region>.bin.

The same for every Model 2 game: its chips, their CRCs and how they
interleave, and the parts of a region the board mirrors, are the game's
file's REGIONS and MIRRORS (tools/model2/game.py). Chips are looked up by CRC,
so the names inside the zip do not matter.

Usage: python romtool.py <the game's model2_game.py> <path to the game's zip> [output folder]
(a game runs it through its own tools/romtool.py, which names its file)
"""
import io
import os
import sys
import zipfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import game as game_file  # noqa: E402


def load_by_crc(zf):
    return {info.CRC: info for info in zf.infolist()}


def byteswap16(data):
    b = bytearray(data)
    b[0::2], b[1::2] = data[1::2], data[0::2]
    return bytes(b)


def build_region(zf, by_crc, spec):
    parts = []
    for name, crc, off in spec["files"]:
        info = by_crc.get(crc)
        if info is None:
            raise SystemExit(f"{name} (crc {crc:08x}) missing from the zip")
        data = zf.read(info)
        if zlib.crc32(data) != crc:
            raise SystemExit(f"Bad CRC in {info.filename}")
        if spec["swap"]:
            data = byteswap16(data)
        parts.append((off, data))
    stride, chunk = spec["stride"], spec["chunk"]
    size = max(off - off % stride + len(d) * stride // chunk for off, d in parts)
    out = bytearray(size)
    for off, data in parts:
        base, lane = off - off % stride, off % stride
        if stride == chunk:
            out[base:base + len(data)] = data
            continue
        for i in range(0, len(data), chunk):
            p = base + (i // chunk) * stride + lane
            out[p:p + chunk] = data[i:i + chunk]
    return out


def mirror(data, source, length, destinations):
    """The part of a region the board shows again at other offsets."""
    data.extend(bytes(max(0, max(destinations) + length - len(data))))
    for at in destinations:
        data[at:at + length] = data[source:source + length]


def missing_chips(game, by_crc):
    return [name for spec in game.REGIONS.values() for name, crc, _ in spec["files"] if crc not in by_crc]


def check_set(game, zf, by_crc):
    """Every chip of every region, before anything is written: a set with a
    chip missing must not leave a half data folder that build.bat then takes
    as extracted."""
    missing = missing_chips(game, by_crc)
    if not missing:
        return
    lines = [f"{zf.filename} is not a complete {game.NAME} ROM ({game.SET}).",
             "Missing (looked up by CRC, so the file names in the zip do not matter):"]
    total = sum(len(spec["files"]) for spec in game.REGIONS.values())
    has_own_program = any(crc in by_crc for _, crc, _ in game.REGIONS["program"]["files"])
    other = None if has_own_program else next(
        (label for label, crcs in game.OTHER_SETS.items() if crcs & by_crc.keys()), None)
    if other:
        lines[1] = f"It is {other}: a different program that this port cannot use."
        missing = []
    elif len(missing) > 8:
        lines[1] = f"{len(missing)} of its {total} chips are missing: this is another game or another version."
        missing = []
        names = [info.filename for info in zf.infolist() if not info.is_dir()]
        if names:
            shown = ", ".join(names[:6]) + (f" and {len(names) - 6} more" if len(names) > 6 else "")
            lines.insert(2, f"The zip has {len(names)} file(s): {shown}")
        else:
            lines.insert(2, "The zip is empty.")
    for name in missing:
        note = game.NOTES.get(name)
        lines.append(f"  {name}" + (f"  ({note})" if note else ""))
    lines.append(f"Get a current, complete {game.SET_LABEL} and run build.bat again.")
    raise SystemExit("\n".join(lines))


def open_set(game, path):
    """The zip, or the zip inside it: some downloads wrap the game's zip in
    another zip. Returns (zip, chips by CRC), the one with the fewest chips
    missing."""
    try:
        zf = zipfile.ZipFile(path)
    except zipfile.BadZipFile:
        raise SystemExit(f"{path} is not a zip file (a .7z or .rar renamed?). "
                         f"Extract it and use the {game.SET_LABEL} that comes inside.")
    best = (zf, load_by_crc(zf))
    if not missing_chips(game, best[1]):
        return best
    for info in zf.infolist():
        if not info.filename.lower().endswith(".zip"):
            continue
        try:
            inner = zipfile.ZipFile(io.BytesIO(zf.read(info)))
        except zipfile.BadZipFile:
            continue
        inner.filename = f"{path} > {info.filename}"
        by_crc = load_by_crc(inner)
        if len(missing_chips(game, by_crc)) < len(missing_chips(game, best[1])):
            best = (inner, by_crc)
    return best


def main(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if len(argv) < 2:
        raise SystemExit(__doc__)
    game = game_file.load(argv[0])
    outdir = argv[2] if len(argv) > 2 else "data"
    zf, by_crc = open_set(game, argv[1])
    with zf:
        check_set(game, zf, by_crc)
        os.makedirs(outdir, exist_ok=True)
        # program.bin last: a game's build takes data\program.bin as "already extracted"
        for region in sorted(game.REGIONS, key=lambda r: r == "program"):
            spec = game.REGIONS[region]
            data = build_region(zf, by_crc, spec)
            if region in game.MIRRORS:
                mirror(data, *game.MIRRORS[region])
            with open(os.path.join(outdir, region + ".bin"), "wb") as f:
                f.write(data)
            print(f"{region:14} {len(data):>10} bytes")


if __name__ == "__main__":
    main()
