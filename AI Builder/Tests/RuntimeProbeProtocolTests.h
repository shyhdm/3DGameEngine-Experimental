#include "Core/RuntimeProbeProtocol.h"
#include <iostream>
#include <limits>
using engine::probe::Json;
int main(){
 Json request={{"id",std::string(32,'a')},{"session","runtime"},{"command","run"},{"profile",{{"scene","GITestRoom"},{"camera",{{"position",{0,2,15}},{"yaw",-90},{"pitch",-16},{"fov",72}}},{"sample_frames",120},{"warmup_frames",24},{"warmup_seconds",.25},{"timeout_seconds",60},{"variants",Json::array({{{"name","off"},{"settings",{{"ssr",false}}}},{{"name","on"},{"settings",{{"ssr",true}}}}})}}}};
 engine::probe::validate(request);int checked=1;
 auto reject=[&](Json bad){bool rejected=false;try{engine::probe::validate(bad);}catch(...){rejected=true;}if(!rejected)throw std::runtime_error("Malformed request was accepted");++checked;};
 for(auto key:{"ray_denoise","ray_reuse"}){
  auto retired=request;retired["profile"]["variants"][0]["settings"][key]=false;reject(retired);
 }
 auto fog=request;
 fog["profile"]["sample_luma"]=true;
 auto& controls=fog["profile"]["variants"][1]["settings"];
 controls={{"fog_reference",false},{"fog_adaptive",false},{"fog",true},{"fog_density",.003},{"fog_sun",24},{"fog_local",4},{"fog_ambient",.5},{"fog_sky",1}};
 engine::probe::validate(fog);++checked;
 fog["profile"]["sample_luma"]=1;reject(fog);fog["profile"]["sample_luma"]=true;
 controls["fog_reference"]=1;reject(fog);controls["fog_reference"]=true;
 controls["fog_adaptive"]=2;reject(fog);controls["fog_adaptive"]=true;
 controls["fog_density"]=-.001;reject(fog);
 controls["fog_density"]=0;controls["fog_sun"]=129;reject(fog);
 auto bad=request;bad["id"]="../write";reject(bad);
 bad=request;bad["command"]="execute";reject(bad);
 bad=request;bad["profile"]["preview_prefab"]={{"name","CarConcept"},{"position",{0,0,0}}};
 engine::probe::validate(bad);++checked;
 bad["profile"]["preview_prefab"]["panel"]=true;engine::probe::validate(bad);++checked;
 bad["profile"]["preview_prefab"]["panel"]=42;reject(bad);
 bad["profile"]["preview_prefab"]["panel"]=true;
 bad["profile"]["pause_simulation"]=false;reject(bad);
 bad["profile"]["pause_simulation"]=true;bad["profile"]["preview_prefab"]["position"]={0};reject(bad);
 bad=request;bad["profile"]["sample_frames"]=16.5;reject(bad);
 bad=request;bad["profile"]["timeout_seconds"]=10000;reject(bad);
 bad=request;bad["profile"]["camera"]["position"]={0,1};reject(bad);
 bad=request;bad["profile"]["camera"]["fov"]=std::numeric_limits<double>::infinity();reject(bad);
 bad=request;bad["profile"]["variants"][0]["settings"]["ssr"]=1;reject(bad);
 bad=request;bad["profile"]["variants"][0]["name"]="../outside";reject(bad);
 bad=request;bad["profile"]["settings"]={{"shell",true}};reject(bad);
 bad=request;bad["profile"]["objects"]=Json::array({{{"name","floor"},{"material",{{"roughness",-1}}}}});reject(bad);
 engine::probe::validate({{"id",std::string(32,'b')},{"session","runtime"},{"command","cancel"}});++checked;
 Json points=Json::array({{{"t",0},{"position",{0,0,0}},{"yaw",170},{"pitch",0},{"fov",60}},{{"t",1},{"position",{10,2,4}},{"yaw",-170},{"pitch",10},{"fov",80}}});
 const auto midpoint=engine::probe::pathCamera(points,.5);if(std::abs(midpoint["position"][0].get<double>()-5)>1e-6||std::abs(std::abs(midpoint["yaw"].get<double>())-180)>1e-6)throw std::runtime_error("Camera route interpolation failed");++checked;
 bad=request;bad["profile"]["variants"][0]["camera_path"]=points;engine::probe::validate(bad);++checked;
 bad["profile"]["variants"][0]["camera_path"][1]["t"]=0;reject(bad);
 bad=request;bad["profile"]["variants"][1]["name"]="off";reject(bad);
 engine::probe::validate({{"id",std::string(32,'c')},{"session","runtime"},{"command","inspect"}});++checked;
 for(bool enabled:{false,true}){bad=request;bad["profile"]["settings"]={{"terrain_pom_shadows",enabled}};engine::probe::validate(bad);++checked;}
 bad=request;bad["profile"]["settings"]={{"terrain_pom_shadows",1}};reject(bad);
 for(const auto* mode:{"per_pixel","radiance_cascades"}){bad=request;bad["profile"]["settings"]={{"gi_mode",mode}};engine::probe::validate(bad);++checked;}
 for(const auto& mode:Json::array({"unknown",0,true,nullptr,Json::array()})){bad=request;bad["profile"]["settings"]={{"gi_mode",mode}};reject(bad);}
 std::cout<<"PASS "<<checked<<" runtime protocol checks\n";
}
