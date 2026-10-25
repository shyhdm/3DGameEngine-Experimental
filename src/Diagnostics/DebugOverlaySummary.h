#pragma once
#include <charconv>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
namespace engine {
// Screen-only selection. The clipboard report retains the original diagnostics.
class DebugOverlaySummary final {
    static std::string_view trim(std::string_view v){while(!v.empty()&&v.front()==' ')v.remove_prefix(1);while(!v.empty()&&(v.back()==' '||v.back()=='\r'))v.remove_suffix(1);return v;}
    static void append(std::string& line,std::string_view value){if(value.empty())return;if(!line.empty())line+=" | ";line+=value;}
    static bool parse(std::string_view s,double& value){s=trim(s);const auto r=std::from_chars(s.data(),s.data()+s.size(),value);return r.ec==std::errc{}&&std::isfinite(value)&&value>=0;}
    static double number(std::string_view text,std::string_view prefix){
        std::size_t at=0;while((at=text.find(prefix,at))!=text.npos){double value=0;if(parse(text.substr(at+prefix.size()),value))return value;at+=prefix.size();}return -1;
    }
    static std::string_view field(std::string_view text,std::string_view prefix){
        std::size_t at=0;while(at<text.size()){auto end=text.find_first_of("|\n",at);if(end==text.npos)end=text.size();auto value=trim(text.substr(at,end-at));if(value.starts_with(prefix))return value;at=end+1;}return {};
    }
    static void metric(std::string& row,std::string_view text,std::string_view prefix,const char* label){const auto value=number(text,prefix);if(value<0)return;char s[80];std::snprintf(s,sizeof(s),"%s %.2f ms",label,value);append(row,s);}
public:
    static std::vector<std::string> physics(std::string_view text,bool gpu){
        std::vector<std::string> rows;std::string counts=gpu?"Physics GPU":"Physics CPU";
        for(const auto name:{"Rigid ","Soft ","Water ","Sand ","Particle "}){
            const auto value=number(text,name);if(value<0||(value==0&&std::string_view(name)!="Rigid "&&std::string_view(name)!="Soft "))continue;
            char s[64];std::snprintf(s,sizeof(s),"%s%.0f",name,value);append(counts,s);
        }
        rows.push_back(counts);std::string timing;metric(timing,text,"Frame ","Frame avg");
        const auto frame=field(text,"Frame ");const auto slash=frame.find('/');double p95=0;
        if(slash!=frame.npos&&parse(frame.substr(slash+1),p95)){char s[64];std::snprintf(s,sizeof(s),"P95 %.2f ms",p95);append(timing,s);}
        const auto sim=number(text,"Sim/wall ");if(sim>0&&sim<.98){char s[48];std::snprintf(s,sizeof(s),"Sim/wall %.2fx",sim);append(timing,s);}
        if(slash!=frame.npos){const auto second=frame.find('/',slash+1);double maximum=0;if(second!=frame.npos&&parse(frame.substr(second+1),maximum)){char value[48];std::snprintf(value,sizeof(value),"Max %.2f ms",maximum);append(timing,value);}}
        if(!timing.empty())rows.push_back(timing);
        std::string cpu;metric(cpu,text,"Scene update ","Update");metric(cpu,field(text,"Present "),"Present ","Present");
        const auto steps=number(text,"Steps/s ");if(steps>=0){char value[48];std::snprintf(value,sizeof(value),"Steps/s %.1f",steps);append(cpu,value);}
        if(!cpu.empty())rows.push_back("CPU avg | "+cpu);return rows;
    }
    static std::vector<std::string> lighting(std::string_view text,std::string configuration,std::string_view status={}){
        std::vector<std::string> rows{std::move(configuration)};
        std::string load;for(const auto prefix:{"Trace ","Instances ","BVH triangles "})append(load,field(text,prefix));if(!load.empty())rows.push_back(load);
        std::string cpu;metric(cpu,text,"Prepare CPU ","Prepare");metric(cpu,text,"Geometry CPU ","Geometry");metric(cpu,text,"Hardware setup CPU ","HW setup");if(!cpu.empty())rows.push_back("RT CPU avg (nested) | "+cpu);
        std::string pipeline;metric(pipeline,text,"Inputs ","Inputs");metric(pipeline,text,"HardwareTrace ","Trace+interop");metric(pipeline,text,"Denoise ","Denoise");if(!pipeline.empty())rows.push_back("RT GPU avg | "+pipeline);
        std::string timing;metric(timing,text,"Reflection ","Reflection");metric(timing,text,"GI gather/trace ","GI trace");
        metric(timing,text,"GI resolve/fallback ","GI resolve");metric(timing,text,"Transmission ","Glass");metric(timing,text,"SoftShadow ","Shadow");
        if(!timing.empty())rows.push_back("GPU phases avg | "+timing);
        std::string rc;const auto fallback=number(text,"RC GI fallback: ");if(fallback>=0){char value[64];std::snprintf(value,sizeof(value),"RC fallback %.2f%%",fallback);append(rc,value);}
        const auto evaluations=field(text,"RC resolve evaluations:");const auto slash=evaluations.find('/');double evaluated=0,visible=0;
        if(evaluations.size()>23&&slash!=evaluations.npos&&parse(evaluations.substr(23),evaluated)&&parse(evaluations.substr(slash+1),visible)&&visible>0&&evaluated<=visible){char value[64];std::snprintf(value,sizeof(value),"Sharing %.2f%%",100*(visible-evaluated)/visible);append(rc,value);}
        const auto pool=field(text,"RC physical radiance pool:");if(!pool.empty())append(rc,"Pool "+std::string(pool.substr(26)));
        if(!rc.empty())rows.push_back(rc);
        unsigned warnings=0;
        const auto warning=[&](std::string_view value){value=trim(value);if(value.empty())return;if(value.starts_with("Status: "))value.remove_prefix(8);
            auto line="Status: "+std::string(value.substr(0,180));if(value.size()>180)line+="...";
            for(const auto& old:rows)if(old==line)return;if(warnings<3){rows.push_back(std::move(line));++warnings;}};
        warning(status);
        std::size_t at=0;while(at<text.size()){auto end=text.find('\n',at);if(end==text.npos)end=text.size();auto value=trim(text.substr(at,end-at));
            if(value.starts_with("Status:")||value.starts_with("NRD unavailable:")||value.starts_with("Error:"))warning(value);at=end+1;}
        return rows;
    }
};
}
