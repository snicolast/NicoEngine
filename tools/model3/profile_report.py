"""Summarize NICO_R3D_PROFILE captures, keeping scene builds and images separate."""
import argparse
import csv
import math
from pathlib import Path
from statistics import fmean


POST_WALK = ("world_track_ns", "viewport_sort_ns", "letterbox_ns", "hud_ns", "texture_pack_ns",
             "pair_copies_ns", "rigid_ns", "link_vertices_ns", "post_other_ns")


def stages(path, rows):
    # Older captures only recorded the walk. Keep them usable as baselines.
    if not any(k in rows[0] for k in POST_WALK):
        return
    if not all(k in rows[0] for k in POST_WALK):
        raise ValueError(f"{path} has incomplete scene stage columns")
    for r in rows:
        if r["walk_ns"] + sum(r[k] for k in POST_WALK) != r["build_ns"]:
            raise ValueError(f"{path} scene stages disagree with build_ns at frame {r['frame']}")
    total = sum(r["build_ns"] for r in rows)
    if not total:
        return
    costs = [(sum(r[k] for r in rows), k) for k in POST_WALK]
    print(f"After walk   {sum(ns for ns, _ in costs) / total:.1%} of build time")
    print("  ".join(f"{k[:-3]} {ns / total:.1%}" for ns, k in sorted(costs, reverse=True) if ns))


def show(path, first, last, warmup):
    with path.open(encoding="ascii", newline="") as f:
        reader = csv.DictReader(f)
        names = reader.fieldnames or []
        render = "draws" in names
        if "frame" not in names or ("record_ns" if render else "build_ns") not in names:
            raise ValueError(f"{path} has no Real3D profile header")
        rows = []
        skipped = 0
        for row in reader:
            if None in row or None in row.values():
                raise ValueError(f"{path} has a partial row at line {reader.line_num}")
            if not first <= int(row["frame"]) <= last:
                continue
            if skipped < warmup:
                skipped += 1
                continue
            rows.append({k: int(v) for k, v in row.items()})
    if not rows:
        raise ValueError(f"{path} has no samples in range after warmup")
    print(f"\n{path}   {len(rows)} {'images' if render else 'builds'}   skipped {skipped}")
    if render:
        passes = names[names.index("draws") + 1:names.index("repeat_draws")]
        if any(sum(r[k] for k in passes) != r["draws"] for r in rows):
            raise ValueError(f"{path} draw totals disagree with pass counters")
        print(f"GPU timestamps available for {sum(r['gpu_valid'] for r in rows)} images")
        if "reused_bytes" in names:
            written = sum(r["vertex_bytes"] + r["back_bytes"] for r in rows)
            reused = sum(r["reused_bytes"] for r in rows)
            hits = sum(r["reused_bytes"] > 0 for r in rows)
            fraction = reused / (written + reused) if written + reused else 0
            print(f"Scene vertices and backs   {hits} images reused   {written:,} bytes written   "
                  f"{reused:,} bytes skipped ({fraction:.1%})")
    else:
        if any(r['mismatches'] for r in rows):
            print("WARNING  cache mismatches detected")
        if any(r['mode'] == 0 for r in rows):
            print("Direct mode present. Cache and grouping counts only cover check/replay.")
        if any(r["vertex_blocks"] for r in rows):
            print("Detailed vertex timing active. Clock overhead affects CPU times.")
        stages(path, rows)
    print(f"{'metric':24} {'mean':>12} {'p50':>12} {'p95':>12} {'p99':>12}")
    for k in names:
        if k in ("frame", "serial", "mode", "gpu_valid", "cache_hits", "cache_meshes"):
            continue
        values = sorted(r[k] for r in rows if not k.startswith("gpu_") or r["gpu_valid"])
        if not values or (k in ("vertex_blocks", "vertex_ns") and not values[-1]):
            continue
        scale = 1e6 if k.endswith("_ns") else 1
        label = k[:-3] + "_ms" if scale > 1 else k
        stats = [fmean(values)] + [values[math.ceil(len(values) * q) - 1] for q in (.5, .95, .99)]
        print(f"{label:24}", " ".join(f"{v / scale:12.3f}" for v in stats))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("captures", nargs="+", type=Path)
    parser.add_argument("--first", type=int, default=0)
    parser.add_argument("--last", type=int, default=2**64 - 1)
    parser.add_argument("--warmup", type=int, default=0, help="skip this many rows per file after filtering")
    args = parser.parse_args()
    if args.warmup < 0 or args.last < args.first:
        parser.error("Invalid range or warmup")
    for path in args.captures:
        try:
            show(path, args.first, args.last, args.warmup)
        except (OSError, ValueError, KeyError) as exc:
            parser.error(str(exc))


if __name__ == "__main__":
    main()
