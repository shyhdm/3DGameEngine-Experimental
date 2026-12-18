"""Capture the current Examples window with simulation running. No scene save."""
import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "UtilitiesTools"))
import LiveProbe


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    status = LiveProbe.select_endpoint(args.pid)
    if status["scene"] != "Examples":
        raise RuntimeError("Open Examples before running the benchmark")
    sky = dict(position=[6.092898, 17.712, 24.10075], yaw=-41.70443, pitch=63.935356, fov=55)
    normal = dict(position=[5.976117, 12.798643, 20.20187], pitch=-30, yaw=-105, fov=55)
    variants = [dict(name=n, camera=sky if n.startswith("sky") else normal)
                for n in ("sky", "normal", "sky2", "normal2")]
    profile = dict(scene="Examples", camera=sky, sample_frames=240, warmup_frames=80,
                   warmup_seconds=.25, timeout_seconds=60, pause_simulation=False,
                   require_stable_image=False, variants=variants)
    args.output.mkdir(parents=True, exist_ok=False)
    path = args.output / "profile.json"
    path.write_text(json.dumps(profile), encoding="utf8")
    dest = args.output / "capture"
    LiveProbe.run_profile(path, dest, args.pid)
    rows = json.loads((dest / "result.json").read_text(encoding="utf8"))["variants"]
    assert len(rows) == 4
    for row in rows:
        calls = row["pass_draws"].get("Shadow", {}).get("draws", 0)
        print(row["name"], row["scene_triangles"], row["shadow_triangles"], row["draw_calls"],
              calls, round(1000 / row["timings"]["frame"]["mean_ms"], 2))
        assert (row["scene_triangles"] == 0) == row["name"].startswith("sky")
        assert (calls == 0) == (row["shadow_triangles"] == 0)


if __name__ == "__main__":
    main()
