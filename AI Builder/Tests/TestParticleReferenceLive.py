"""Compare native reset and editor generation in the existing host. Requires an idle saved scene."""
import argparse
import json
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "UtilitiesTools"))
import LiveProbe as live


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--pid", type=int, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--modes", nargs="+", default=["Water", "Sand", "Enclosed", "Beach"])
    parser.add_argument("--source", type=Path, help="Original OpenGL_Physx project containing Assets")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    if args.source:
        assets = Path(__file__).resolve().parents[2] / "Assets"
        def solver(project):
            text = (project / "src/Physics/Particle/SharedParticleSimulation.h").read_text("utf-8-sig")
            return [line.strip() for line in text.splitlines() if line.strip() and line.strip() not in
                    ("namespace engine::particles {", "} // namespace engine::particles")]
        assert solver(args.source) == solver(assets.parent), "PBD shared solver differs"
        shaders = list((assets / "Shaders/Particle").glob("*.glsl"))+list((assets / "Shaders/Particle").glob("*.comp"))
        assert len(shaders)==10
        for path in shaders:
            source = args.source / "Assets/Shaders" / path.name
            assert source.read_text("utf-8-sig") == path.read_text("utf-8-sig"), path
        assert (assets / "Textures/Particle/checker.png").read_bytes() == (args.source / "Assets/Textures/checker.png").read_bytes()
    origin = live.select_endpoint(args.pid)["scene"]
    if origin.startswith("Particle") and origin[8:] in args.modes:
        raise ValueError("Start outside the comparison scenes to isolate each reset")
    for mode in args.modes:
        for case in (["native"] if mode == "Beach" else ["baseline", "repeat", "native", "motion"]):
            for _ in range(200):
                status = live.select_endpoint(args.pid)
                if not status["busy"] and status["scene"] == origin:
                    break
                time.sleep(.1)
            else:
                raise RuntimeError("Scene restoration timeout")
            paused = case != "motion" and mode != "Beach"
            profile = dict(scene="Particle"+mode, settings_base="current",
                           camera=dict(position=[0,8,16], yaw=-90, pitch=-15, fov=55),
                           pause_simulation=paused, require_stable_image=False,
                           warmup_frames=30, warmup_seconds=.5 if paused else 5, sample_frames=40 if paused else 1500,
                           timeout_seconds=90, particle_test="baseline" if case in ("baseline","repeat") else "native",
                           variants=[dict(name=case,settings=dict(ray_tracing=False))])
            path = args.output / (mode+case+".json")
            path.write_text(json.dumps(profile),encoding="utf8")
            dest = args.output / (mode+case)
            if live.run_profile(path,dest,args.pid):
                raise RuntimeError(mode)
            result = json.loads((dest/"result.json").read_text("utf8"))["variants"][0]
            bodies = result["particles"]
            print(mode,case,bodies,flush=True)
            for b in bodies.values():
                assert b["count"] > 0 and b["speed"] < 60 and b["render_ms"] > 0, b
                z = 7 if mode=="Beach" else 5
                assert all(a-.05 <= low <= high <= c+.05 for a,c,low,high in
                           zip([-5,0,-z],[5,8,z],b["low"],b["high"])), b
            if mode=="Beach":
                assert set(bodies)=={"particles.fluid","particles.solid"}
                continue
            key = "particles.solid" if mode=="Sand" else "particles.fluid"
            body = bodies[key]
            assert body["count"]==(125000 if mode=="Sand" else 41492)
            if mode=="Sand":
                assert abs(body["sand_scale"]-1.82)<1e-5
            if case=="baseline":
                expected={k:v for k,v in body.items() if k!="render_ms"}
                pixels=(dest/"0.ppm").read_bytes()
            elif paused:
                assert {k:v for k,v in body.items() if k!="render_ms"} == expected
                current=(dest/"0.ppm").read_bytes()
                assert len(current)==len(pixels)
                delta=[abs(x-y) for x,y in zip(pixels,current) if x!=y]
                metrics=dict(changed=len(delta),mean=sum(delta)/len(pixels),peak=max(delta,default=0))
                (dest/"difference.json").write_text(json.dumps(metrics),encoding="utf8")
                print(case,metrics,flush=True)
                # Atomic insertion into the reconstruction grid can reorder float sums.
                # Keep the repeated reset control and enforce a separate absolute ceiling.
                if case=="repeat":
                    repeat=metrics
                if mode=="Sand":
                    assert not delta
                else:
                    assert metrics["mean"]<.02 and metrics["changed"]<.01*len(pixels), metrics
                    assert metrics["mean"]<=repeat["mean"]*2+.002, metrics
            else:
                assert body["count"]==expected["count"] and body["mean_y"] < expected["mean_y"]


if __name__ == "__main__":
    main()
