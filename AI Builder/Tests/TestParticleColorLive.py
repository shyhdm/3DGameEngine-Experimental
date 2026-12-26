"""Compare particle color with/without the HDR composite on an idle WaterSandTest host.
Uses repeated physical runs, so compare regional means rather than pixel identity.
"""
import argparse
import json
from pathlib import Path
import sys
import time

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "UtilitiesTools"))
import LiveProbe as live


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    camera = dict(position=[1.45, 2.3, 1.55], yaw=-94, pitch=-52, fov=48)
    profiles = {"off": (False, False), "bloom": (True, False),
                "flare": (False, True), "both": (True, True)}
    report = {}
    for mode in ("sand", "water"):
        colors = report[mode] = {}
        for label, (bloom, flare) in profiles.items():
            for _ in range(100):
                status = live.select_endpoint(args.pid)
                if not status["busy"] and status["scene"] == "WaterSandTest":
                    break
                time.sleep(.1)
            else:
                raise RuntimeError("WaterSandTest host not ready")
            name = mode + "_" + label
            settings = dict(ray_tracing=False, bloom=bloom, lens_flare=flare)
            profile = dict(scene="WaterSandTest", settings_base="current", camera=camera,
                           particle_test=mode, pause_simulation=False, require_stable_image=False,
                           warmup_frames=140, warmup_seconds=2.5, sample_frames=32, timeout_seconds=90,
                           variants=[dict(name=name, settings=settings)])
            path = args.output / (name + ".json")
            path.write_text(json.dumps(profile), encoding="utf8")
            dest = args.output / name
            if live.run_profile(path, dest, args.pid):
                raise RuntimeError(name)
            result = json.loads((dest / "result.json").read_text("utf8"))["variants"][0]
            key = "particles.solid" if mode == "sand" else "particles.fluid"
            assert result["particles"][key]["count"] == (11700 if mode == "sand" else 33852)
            with Image.open(dest / "0.png") as image:
                w, h = image.size
                # Look down from within the tank to exclude the front pane.
                patch = image.crop((w//3, h*4//10, w*2//3, h*7//10))
                colors[label] = np.asarray(patch.convert("RGB")).mean((0, 1)).tolist()
            print(name, colors[label], flush=True)
        (args.output / "colors.json").write_text(json.dumps(report, indent=2), encoding="utf8")
        channel = 0 if mode == "sand" else 2
        for label, color in colors.items():
            assert color[channel] - color[2-channel] > 30, (mode, label, color)
            assert np.max(np.abs(np.array(color) - colors["off"])) < 18, (mode, colors)


if __name__ == "__main__":
    main()
