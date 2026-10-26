#include "Diagnostics/RasterDiagnostics.h"
#include "Diagnostics/DebugOverlaySummary.h"
#include <iostream>
#include <stdexcept>
using engine::RasterDiagnostics;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
int main()try{
    RasterDiagnostics first,second;check(!first.latest().valid,"Unsampled diagnostics must be invalid");
    {RasterDiagnostics::Scope outside(RasterDiagnostics::Setup);}
    {RasterDiagnostics::Frame frame(first);first.mark(RasterDiagnostics::Prepare,3);first.add(RasterDiagnostics::PlanBuilds,4);
        {RasterDiagnostics::Frame nested(second);second.mark(RasterDiagnostics::Prepare,7);RasterDiagnostics::Scope timer(RasterDiagnostics::Setup);}
        {RasterDiagnostics::Scope timer(RasterDiagnostics::Opaque);}
    }
    check(first.latest().valid&&first.latest().ms[RasterDiagnostics::Prepare]==3,"Nested frame polluted outer timing");check(second.latest().ms[RasterDiagnostics::Prepare]==7,"Nested frame timing missing");check(first.latest().counters[RasterDiagnostics::PlanBuilds]==4,"Counter missing");check(second.latest().counters[RasterDiagnostics::PlanBuilds]==0,"Counters leaked between renderers");
    {RasterDiagnostics::Frame frame(first);first.mark(RasterDiagnostics::Prepare,1);}
    check(first.latest().counters[RasterDiagnostics::PlanBuilds]==0,"Counters did not reset per frame");
    for(int i=0;i<125;++i){RasterDiagnostics::Frame frame(first);first.mark(RasterDiagnostics::Prepare,2);}
    const auto text=first.text();check(text.find("120 frames")!=std::string::npos,"History is not bounded");check(text.find("Prepare 2.000 / 2.000 / 2.000")!=std::string::npos,"Mean/P95/max or old-sample eviction incorrect");check(text.find("includes driver waits")!=std::string::npos,"CPU wall meaning not labeled");check(first.text()==text,"Cached display changed without new samples");
    using engine::DebugOverlaySummary;
    const std::string physics="Scene 1 | GPU | 1440x900\nRigid 33 | Soft 0 (0 tets) | Water 2 / Sand 0 / Particle 0\nFrame 19.97 / 25.25 / 28.92 ms | >16.67 ms 84\nCPU before Present 19.80 / 25.07 / 28.74 ms\nSteps/s 44.6 / target 60 | Sim/wall 0.74x\n";
    // Convert fixture escapes into actual report newlines.
    auto report=physics;for(std::size_t at=0;(at=report.find("\\n",at))!=std::string::npos;)report.replace(at,2,"\n");
    auto physical=DebugOverlaySummary::physics(report,true);
    check(physical.size()==3&&physical[0].find("Rigid 33")!=std::string::npos&&physical[0].find("Water 2")!=std::string::npos,"Essential object counts missing");
    check(physical[1].find("P95 25.25 ms")!=std::string::npos&&physical[1].find("Sim/wall 0.74x")!=std::string::npos,"Frame stutter or slow simulation summary missing");
    const auto flatten=[](const auto& rows){std::string out;for(const auto& row:rows)out+=row+'\n';return out;};
    std::string ray="RayTracing ON | Hardware | Scale 1.00x\nSamples 10 | Bounces 2 | Denoise ON\nReflection 6.83 / 7.25 / 7.72 ms\nGI gather/trace 17.82 / 18.22 / 18.56 ms\nGI resolve/fallback N/A\nDenoise 1.64 / 1.85 / 1.99 ms\nTerrain ray bindings: 88 [1909:32768,L1,O483722]\nNRD history: continue\n";
    for(std::size_t at=0;(at=ray.find("\\n",at))!=std::string::npos;)ray.replace(at,2,"\n");
    auto perPixel=DebugOverlaySummary::lighting(ray,"RT Hardware | GI Per-pixel");
    check(perPixel.size()==3&&flatten(perPixel).find("GI trace 17.82 ms")!=std::string::npos&&flatten(perPixel).find("Denoise 1.64 ms")!=std::string::npos,"Per-pixel GPU summary incorrect");
    check(flatten(perPixel).find("GI resolve")==std::string::npos,"Missing timings became fabricated values");
    for(int i=0;i<300;++i)ray+="RC sparse L0: 8443 / 524288 tiles, pool and queue metadata\n";
    const auto unchanged=ray;auto rc=DebugOverlaySummary::lighting(ray,"RT Hardware | GI RC");
    check(rc.size()==3&&ray==unchanged,"RC summary grew with metadata or modified the full report");
    const auto visible=flatten(rc);check(visible.find("Terrain ray bindings")==std::string::npos&&visible.find("RC sparse")==std::string::npos&&visible.find("NRD history")==std::string::npos,"Internal metadata leaked onto screen");
    const auto rich=ray+"\nTrace 1440x900 | Instances 106 | BVH triangles 236649\nPrepare CPU 9.73 / 10.00 / 241.23 ms | Geometry CPU 5.98 / 6.00 / 153.07 ms | Hardware setup CPU 3.34 / 4.00 / 83.56 ms\nInputs 1.68 / 2.35 / 2.61 ms | HardwareTrace 9.74 / 10.42 / 12.70 ms\nRC GI fallback: 0.63% (8222 / 1296000 visible pixels), recent average 0.68%\nRC resolve evaluations: 1111816 / 1296000 pixels (85.79%), fallback evaluations 7005\nRC physical radiance pool: 204 MiB / 256 MiB budget\n";
    auto richReport=rich;for(std::size_t at=0;(at=richReport.find("\\n",at))!=std::string::npos;)richReport.replace(at,2,"\n");
    const auto important=DebugOverlaySummary::lighting(richReport,"RT Hardware | GI RC");const auto shown=flatten(important);
    check(important.size()<=7&&shown.find("Trace 1440x900")!=std::string::npos&&shown.find("BVH triangles 236649")!=std::string::npos,"RT workload summary omitted");
    check(shown.find("Prepare 9.73 ms")!=std::string::npos&&shown.find("Trace+interop 9.74 ms")!=std::string::npos,"CPU preparation or interop timing omitted");
    check(shown.find("RC fallback 0.63%")!=std::string::npos&&shown.find("Sharing 14.21%")!=std::string::npos&&shown.find("204 MiB / 256 MiB")!=std::string::npos,"Important RC health/memory indicators missing");
    auto warnings=DebugOverlaySummary::lighting(ray+"\nNRD unavailable: device failure","RT Hardware | GI RC","trace failed");
    check(warnings.size()<=8&&flatten(warnings).find("trace failed")!=std::string::npos&&flatten(warnings).find("NRD unavailable")!=std::string::npos,"Human-actionable errors hidden");
    check(DebugOverlaySummary::lighting("","Ray tracing OFF").size()==1,"Disabled RT produced diagnostic noise");
    check(DebugOverlaySummary::lighting("Reflection nan\nDenoise N/A","RT preparing").size()==1,"Unavailable timing was presented as valid");
    std::cout<<"PASS raster diagnostic scopes, per-frame counters, nested renderer isolation, bounded history, statistics and compact per-pixel/RC/error overlays\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
