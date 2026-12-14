"""Exercise scene profiling with the kit's synthetic builds and the public CSV reader."""
import csv
import os
from pathlib import Path
import subprocess
import sys
import tempfile

REPORT = Path(__file__).resolve().parents[1] / "tools/model3/profile_report.py"


def report(path):
    return subprocess.run([sys.executable, REPORT, path], capture_output=True, text=True)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        prefix = Path(tmp) / "build"
        env = dict(os.environ, NICO_R3D_PROFILE=str(prefix), NICO_R3D_PROFILE_VERTICES="0")
        subprocess.run([sys.argv[1]], env=env, check=True)
        path = prefix.with_suffix(".scene.csv")
        result = report(path)
        assert result.returncode == 0 and "After walk" in result.stdout, result.stderr
        with path.open(newline="", encoding="ascii") as f:
            rows = list(csv.DictReader(f))
        assert len(rows) > 1
        assert all(int(r[k]) == 0 for r in rows for k in ("texture_pack_ns", "letterbox_ns", "hud_ns"))
        assert any(int(r["link_vertices_ns"]) for r in rows)

        # A bad interval must fail even when the other rows are valid.
        rows[1]["pair_copies_ns"] = str(int(rows[1]["pair_copies_ns"]) + 1)
        fields = list(rows[0])
        for names in (fields, fields[:fields.index("world_track_ns")]):
            with path.open("w", newline="", encoding="ascii") as f:
                out = csv.DictWriter(f, names, extrasaction="ignore")
                out.writeheader()
                out.writerows(rows)
            result = report(path)
            if names == fields:
                assert result.returncode and "disagree" in result.stderr, result.stderr
            else:
                assert result.returncode == 0 and "After walk" not in result.stdout, result.stderr


if __name__ == "__main__":
    main()
