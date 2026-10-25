#include "Diagnostics/RasterDiagnostics.h"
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
    std::cout<<"PASS raster diagnostic scopes, per-frame counters, nested renderer isolation, bounded history and statistics\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
