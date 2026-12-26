"""WaterSandTest live regression. Use an idle saved scene and the existing host PID."""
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
    parser.add_argument("--modes", nargs="+", default=["water", "sand", "mixed", "points", "placement", "shot"])
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    origin = live.select_endpoint(args.pid)["scene"]
    for mode in args.modes:
        for _ in range(120):
            status = live.select_endpoint(args.pid)
            if not status["busy"] and status["scene"] == origin:
                break
            time.sleep(.1)
        else:
            raise RuntimeError("Previous scene was not restored")
        density = mode in ("densewater","sparseoutside","sparsemix")
        profile = dict(scene="WaterSandTest", settings_base="current",
                       camera=dict(position=[5.2,5.5,8.1], yaw=-122.7, pitch=-23.4, fov=48),
                       pause_simulation=False, require_stable_image=False,
                       warmup_frames=20 if density else 60, warmup_seconds=.15 if density else 1,
                       sample_frames=230 if density else 100, timeout_seconds=120 if density else 90,
                       particle_test=mode, variants=[dict(name=mode,settings=dict(ray_tracing=False))])
        path = args.output / (mode+".json")
        path.write_text(json.dumps(profile),encoding="utf8")
        dest = args.output / mode
        if live.run_profile(path,dest,args.pid):
            raise RuntimeError(mode)
        result = json.loads((dest/"result.json").read_text("utf8"))["variants"][0]
        bodies = result["particles"]
        print(mode,bodies,flush=True)
        if density:
            trace=result["fluid_trace"]
            assert trace[-1]["tick"]>=100 and trace[0]["support"]==1
            assert 1<max(r["support"] for r in trace)<=3
            assert max(r.get("peak",0) for r in trace)<80
            assert sum(a["support"]!=b["support"] for a,b in zip(trace,trace[1:]))<=2
            assert bodies["particles.fluid"]["count"]==299112
            if mode=="densewater":assert len(bodies)==1
            else:assert bodies["particles.solid"]["count"]==1500
            for key,b in bodies.items():
                assert b["speed"]<50,b
                if mode=="sparseoutside" and key=="particles.solid":continue
                assert all(v>=lo for v,lo in zip(b["low"],[-3.05,.15,-2.05])),b
                assert all(v<=hi for v,hi in zip(b["high"],[3.05,3.69,2.05])),b
            continue
        expected = {"thresholds":{"particles.fluid"},"water":{"particles.fluid"},"sand":{"particles.solid"}}.get(mode,{"particles.fluid","particles.solid"})
        assert set(bodies)==expected
        for key,b in bodies.items():
            assert b["count"]>0 and b["speed"]<50,b
            if key=="particles.fluid" and mode in ("water","thresholds"):
                assert b["color_range"]==b["material_range"],b
                thin,deep=b["color_range"]
                assert deep>=thin+.001-1.e-6,b
                if mode=="thresholds":
                    assert abs(thin-.348)<1.e-6 and abs(deep-.349)<1.e-6,b
            if mode=="shot":
                assert b["count"]==83,b
            else:
                if mode=="placement":
                    assert b["count"]==({"particles.fluid":25*10*17,"particles.solid":25*10*17}[key]),b
                else:assert b["count"]==({"particles.fluid":62*14*39,"particles.solid":30*13*30}[key]), b
                assert all(v>=lo for v,lo in zip(b["low"],[-3.05,.15,-2.05])),b
                assert all(v<=hi for v,hi in zip(b["high"],[3.05,3.69,2.05])),b
                if key=="particles.solid":
                    assert b["mean_y"]<2.4,b

if __name__=="__main__":
    main()
