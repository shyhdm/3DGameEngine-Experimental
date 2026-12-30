#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <string>
namespace engine::probe {
using Json=nlohmann::json;
inline void require(bool ok,const char* message){if(!ok)throw std::invalid_argument(message);}
inline bool validId(const std::string& id){return id.size()==32&&std::all_of(id.begin(),id.end(),[](char c){return(c>='0'&&c<='9')||(c>='a'&&c<='f');});}
inline void number(const Json& v,double low,double high){require(v.is_number(),"Expected number");const double n=v.get<double>();require(std::isfinite(n)&&n>=low&&n<=high,"Number outside allowed range");}
inline void vector3(const Json& v){require(v.is_array()&&v.size()==3,"Expected three coordinates");for(const auto& x:v)number(x,-1e6,1e6);}
inline void camera(const Json& c){require(c.is_object(),"Camera must be object");vector3(c.at("position"));number(c.at("yaw"),-360,360);number(c.at("pitch"),-89,89);number(c.at("fov"),1,120);}
inline void settings(const Json& s){
 require(s.is_object(),"Settings must be object");
 const std::set<std::string> booleans={"ao","ssr","ssgi","bloom","fog","fog_reference","fog_adaptive","lens_flare","skybox","ray_tracing","depth_test","depth_write","cull_back_faces","terrain_pom_shadows","ray_diagnostics"};
 for(auto i=s.begin();i!=s.end();++i){const auto& key=i.key();if(booleans.contains(key)){require(i.value().is_boolean(),"Setting must be boolean");continue;}
  if(key=="sky_environment"){require(i.value().is_string(),"Sky environment must be string");require(i.value()=="sky"||i.value()=="spongebob"||i.value()=="museum","Invalid sky environment");}
  else if(key=="aa"){require(i.value().is_string(),"AA must be string");const auto a=i.value().get<std::string>();require(a=="off"||a=="fxaa"||a=="smaa"||a=="taa","Unsupported AA");}
  else if(key=="gi_mode"){require(i.value().is_string(),"GI mode must be string");const auto mode=i.value().get<std::string>();require(mode=="per_pixel"||mode=="radiance_cascades","Unsupported GI mode");}
  else if(key=="anisotropic_filtering"){require(i.value().is_number_integer(),"Filtering must be integer");number(i.value(),1,16);const int level=i.value().get<int>();require(level==1||level==2||level==4||level==8||level==16,"Invalid filtering level");}
  else if(key=="ao_quality"||key=="ssr_quality"||key=="ssgi_quality"){require(i.value().is_number_integer(),"Quality must be integer");number(i.value(),0,2);}
  else if(key=="ray_resolution")number(i.value(),.25,1);
  else if(key=="ray_samples"||key=="ray_bounces"||key=="ray_gi_samples"){
   require(i.value().is_number_integer(),"Ray count must be integer");number(i.value(),1,key=="ray_bounces"?4:32);
  }
  else if(key=="exposure")number(i.value(),-10,10);
  else if(key=="fog_density")number(i.value(),0,.2);
  else if(key=="fog_sun"||key=="fog_local")number(i.value(),0,128);
  else if(key=="fog_ambient")number(i.value(),0,4);
  else if(key=="fog_sky")number(i.value(),0,1);
  else if(key=="shadow_distance")number(i.value(),1,70000);
  else if(key=="ssr_distance")number(i.value(),.1,10000);
  else if(key=="ao_radius"||key=="ssgi_radius")number(i.value(),.01,1000);
  else if(key=="ao_strength"||key=="ssgi_strength"||key=="ssr_strength"||key=="ambient")number(i.value(),0,10);
  else require(false,"Unsupported render setting");
 }
}
inline void materials(const Json& objects){
 require(objects.is_array()&&objects.size()<=128,"Expected object edits array (max 128)");std::set<std::string> names;
 for(const auto& o:objects){for(auto i=o.begin();i!=o.end();++i)require(i.key()=="name"||i.key()=="material"||i.key()=="terrain"||i.key()=="static_position","Unsupported object edit");if(o.contains("static_position"))vector3(o.at("static_position"));const auto name=o.at("name").get<std::string>();require(!name.empty()&&name.size()<256&&names.insert(name).second,"Invalid or duplicate object selector");if(o.contains("terrain")){const auto& t=o.at("terrain");require(t.is_object(),"Terrain edit must be object");for(auto i=t.begin();i!=t.end();++i)require(i.key()=="layer"||i.key()=="position"||i.key()=="radius"||i.key()=="pom"||i.key()=="height_meters"||i.key()=="tile_meters"||i.key()=="roughness_scale"||i.key()=="roughness_offset"||i.key()=="normal_strength","Unsupported terrain edit");require(t.at("layer").is_number_integer(),"Terrain layer must be integer");number(t.at("layer"),0,15);vector3(t.at("position"));number(t.at("radius"),.1,64);if(t.contains("height_meters"))number(t.at("height_meters"),0,2);if(t.contains("tile_meters"))number(t.at("tile_meters"),0.1,1000);if(t.contains("roughness_scale"))number(t.at("roughness_scale"),0,2);if(t.contains("roughness_offset"))number(t.at("roughness_offset"),-1,1);if(t.contains("normal_strength"))number(t.at("normal_strength"),0,4);for(const auto* key:{"pom"})if(t.contains(key))require(t.at(key).is_boolean(),"Terrain flag must be boolean");}
 const auto m=o.value("material",Json::object());require(m.is_object(),"Expected material edits");for(auto i=m.begin();i!=m.end();++i){if(i.key()=="color"){vector3(i.value());for(const auto& v:i.value())number(v,0,100);}else{require(i.key()=="roughness"||i.key()=="metallic"||i.key()=="opacity"||i.key()=="transmission"||i.key()=="volume_scatter"||i.key()=="clearcoat","Unsupported material field");number(i.value(),0,1);}}}
}
inline Json pathCamera(const Json& points,double time){
 const double t=std::clamp(time,0.,1.);std::size_t right=1;while(right+1<points.size()&&points[right].at("t").get<double>()<t)++right;
 const auto& a=points[right-1];const auto& b=points[right];const double k=(t-a.at("t").get<double>())/(b.at("t").get<double>()-a.at("t").get<double>());
 Json result={{"position",Json::array()}};for(int i=0;i<3;++i)result["position"].push_back(a.at("position")[i].get<double>()*(1-k)+b.at("position")[i].get<double>()*k);
 for(const auto* field:{"pitch","fov"})result[field]=a.at(field).get<double>()*(1-k)+b.at(field).get<double>()*k;
 const double yaw=a.at("yaw").get<double>();result["yaw"]=std::remainder(yaw+std::remainder(b.at("yaw").get<double>()-yaw,360.)*k,360.);return result;
}
inline void validate(const Json& r){
 require(r.is_object(),"Request must be object");require(validId(r.at("id").get<std::string>()),"Invalid request id");require(r.at("session").is_string(),"Missing session");
 const auto command=r.at("command").get<std::string>();require(command=="run"||command=="cancel"||command=="inspect","Unsupported command");if(command!="run")return;
 const auto& p=r.at("profile");const std::set<std::string> fields={"scene","camera","settings","settings_base","objects","sample_frames","warmup_frames","warmup_seconds","timeout_seconds","variants","comparison","fixed_time","pause_simulation","require_stable_image","sample_luma","preview_prefab","temporary_prefabs","temporary_generator","surface_test","cloth_drag","cloth_throw","cloth_fold","cloth_stack","cloth_tuning","cloth_drop","placement_test","physics_mode","cuda_diagnostics","particle_test","jet","blast_test"};for(auto i=p.begin();i!=p.end();++i)require(fields.contains(i.key()),"Unsupported profile field");const auto scene=p.at("scene").get<std::string>();require(!scene.empty()&&scene.size()<128,"Invalid scene");camera(p.at("camera"));
 require(p.at("sample_frames").is_number_integer(),"sample_frames must be integer");number(p.at("sample_frames"),16,3000);require(p.at("warmup_frames").is_number_integer(),"warmup_frames must be integer");number(p.at("warmup_frames"),8,3000);number(p.at("warmup_seconds"),.1,10);number(p.at("timeout_seconds"),2,180);
 if(p.contains("settings"))settings(p.at("settings"));if(p.contains("objects"))materials(p.at("objects"));
 if(p.contains("particle_test")){
    const auto& test=p.at("particle_test");
    if(test=="gasjet"){
        const auto& j=p.at("jet");
        require(j.is_object()&&j.size()==3&&j.at("solid").is_boolean()&&j.at("verify").is_boolean(),"Invalid jet");
        number(j.at("radius"),.01,.25);
    }
    require(p.at("variants").size()==1&&p.value("pause_simulation",true)==(test=="waternear"||test=="waterfar")&&
        ((scene=="GasTest"&&(test=="waternear"||test=="waterfar"||test=="gasjet"||test=="gasboth"||test=="gasswap"||test=="gasfar"||test=="gasverify"))||(scene=="WaterSandTest"&&(test=="water"||test=="sand"||test=="mixed"||test=="points"||test=="spray"||test=="beach"||test=="placement"||test=="shot"||test=="thresholds"||test=="densewater"||test=="sparsemix"||test=="sparseoutside"))),"Invalid particle test");
 }
 if(p.contains("physics_mode")){
    const auto mode=p.at("physics_mode").get<std::string>();
    const bool gpu=mode=="GPU_PGS"||mode=="GPU_TGS";
    require((gpu||mode=="CPU_PGS"||mode=="CPU_TGS")&&
        (scene=="Default"||(gpu&&(scene=="SoftPenetrationTest"||scene=="ClothMaterials")))&&
        !p.value("pause_simulation",true)&&p.at("variants").size()==1&&
        !p.contains("temporary_prefabs")&&!p.contains("temporary_generator")&&!p.contains("preview_prefab")&&
        !p.contains("surface_test")&&!p.contains("objects"),"Invalid physics benchmark");
 }
 if(p.contains("placement_test")){
    const auto& mode=p.at("placement_test");
    require(scene=="Default"&&(mode=="cloth"||mode=="volume"||mode=="bubble")&&
            p.at("variants").size()==1&&!p.contains("surface_test")&&!p.contains("temporary_prefabs")&&
            !p.contains("preview_prefab")&&!p.contains("temporary_generator")&&!p.contains("physics_mode"),"Invalid placement test");
 }
 if(p.contains("cloth_drop")){
    const auto& mode=p.at("cloth_drop");
    require(scene=="ClothMaterials"&&(mode=="reference"||mode=="controls"||mode=="flight"||mode=="reference_time"||mode=="flight_time")&&
        !p.value("pause_simulation",true)&&p.at("variants").size()==1&&!p.contains("cloth_drag")&&!p.contains("cloth_stack")&&
        !p.contains("surface_test")&&!p.contains("preview_prefab")&&!p.contains("temporary_prefabs")&&
        !p.contains("temporary_generator")&&!p.contains("physics_mode"),"Invalid cloth drop");
 }
 if(p.contains("cloth_tuning")){
    const auto& key=p.at("cloth_tuning");
    require(p.contains("cloth_stack")&&(key=="12x2"||key=="8x2"||key=="8x1"||key=="6x1"||key=="8x1-native"),"Invalid cloth tuning");
 }
 if(p.contains("cloth_stack")){
    require(scene=="ClothMaterials"&&(p.at("cloth_stack")=="geometry"||p.at("cloth_stack")=="timing")&&
        !p.value("pause_simulation",true)&&p.at("variants").size()==1&&!p.contains("cloth_drag")&&!p.contains("surface_test")&&
        !p.contains("temporary_prefabs")&&!p.contains("temporary_generator")&&!p.contains("preview_prefab"),"Invalid cloth stack");
 }
 if(p.contains("cloth_fold"))require(p.contains("cloth_drag")&&p.at("cloth_fold").is_boolean()&&!p.value("cloth_throw",false),"Invalid cloth fold");
 if(p.contains("cloth_throw"))require(p.contains("cloth_drag")&&p.at("cloth_throw").is_boolean(),"Invalid cloth throw");
 if(p.contains("cloth_drag")){
    const auto& id=p.at("cloth_drag");
    require(scene=="ClothMaterials"&&(id=="Silk"||id=="Cotton"||id=="Denim"||id=="Leather")&&
        !p.value("pause_simulation",true)&&p.at("variants").size()==1&&!p.contains("surface_test")&&
        !p.contains("temporary_prefabs")&&!p.contains("temporary_generator")&&!p.contains("preview_prefab"),"Invalid cloth drag");
 }
 if(p.contains("surface_test")){
    const auto& t=p.at("surface_test");
    require(t.is_object()&&t.size()==5+t.count("gasDensity")+t.count("tension")+t.count("interaction")+t.count("linearDamping")+t.count("collisionLoss")+t.count("filmStiffness")+t.count("damping")+t.count("launch")&&!p.value("pause_simulation",true)&&!p.contains("temporary_prefabs")&&!p.contains("preview_prefab")&&!p.contains("temporary_generator"),"Invalid surface test");
    require(t.at("count").is_number_integer()&&t.at("squeeze").is_boolean()&&t.at("sheet").is_boolean()&&!t.at("sheet").get<bool>(),"Invalid surface parameters");
    if(t.contains("interaction"))require(t.at("count")==1&&(t.at("interaction")=="drag"||t.at("interaction")=="edit"||t.at("interaction")=="drift"||t.at("interaction")=="freeze"||t.at("interaction")=="release"),"Invalid surface interaction");
    if(t.contains("gasDensity"))number(t.at("gasDensity"),.01,5);
    if(t.contains("linearDamping"))number(t.at("linearDamping"),0,8);
    if(t.contains("collisionLoss"))number(t.at("collisionLoss"),0,1);
    if(t.contains("filmStiffness"))number(t.at("filmStiffness"),.05,500);
    if(t.contains("damping"))number(t.at("damping"),0,8);
    if(t.contains("launch"))number(t.at("launch"),0,5);
    if(t.contains("tension"))number(t.at("tension"),.005,.09);
    number(t.at("count"),0,16);number(t.at("pressure"),0,6);number(t.at("volume"),0,1);
 }
 if(p.contains("blast_test")){
    const auto& t=p.at("blast_test");
    if(t.contains("surface"))require(t.at("target")=="Cube"&&(t.at("surface")=="diamond"||
        t.at("surface")=="glass"||t.at("surface")=="multi"),"Invalid fracture surface");
    if(t.contains("freeze_step"))require(t.contains("surface")&&t.at("freeze_step").is_number_unsigned()&&
        t.at("freeze_step")>0&&t.at("freeze_step")<=600,"Invalid freeze step");
    if(t.contains("inspector"))require(t.at("inspector")==true&&
        (t.at("target")=="Pineapple_House"||t.at("target")=="CarConcept")&&t.at("enabled")==true&&
        !t.contains("node")&&!t.contains("grab"),"Invalid assembly inspector test");
    if(t.contains("history"))require(t.at("history").is_boolean(),"Invalid Blast history test");
    require(p.at("variants").size()==1&&!p.contains("particle_test")&&!p.contains("surface_test")&&!p.contains("physics_mode")&&
        !p.contains("temporary_generator")&&!p.contains("placement_test")&&!p.contains("cloth_stack")&&!p.contains("cloth_drop")&&
        scene=="Default"&&t.is_object()&&!p.value("pause_simulation",true)&&!p.contains("temporary_prefabs")&&!p.contains("preview_prefab")&&
        (t.at("target")=="Cube"||t.at("target")=="Sphere"||t.at("target")=="CarConcept"||t.at("target")=="Pineapple_House"||t.at("target")=="Rock_House")&&t.at("enabled").is_boolean(),"Invalid rigid impact test");
    vector3(t.at("position"));vector3(t.at("offset"));vector3(t.at("velocity"));
    for(auto& x:t.at("velocity"))number(x,-50,50);
    if(t.contains("mass"))number(t.at("mass"),.01,100);
    if(t.contains("launch_model"))require(t.at("launch_model").is_number_unsigned()&&t.at("launch_model")<8&&
        t.at("enabled")==true&&!t.contains("grab")&&!t.contains("surface")&&!t.contains("inspector")&&
        !t.contains("node")&&t.at("target")=="Cube","Invalid middle launch test");
    if(t.contains("material_id"))require(t.at("target")=="Cube"&&(t.at("material_id")=="material.glass.clear"||
        t.at("material_id")=="material.standard"||t.at("material_id")=="material.metal.aluminum"),"Invalid test material");
    if(t.contains("grab")){
        require(t.at("grab")==true&&t.at("target")=="Cube"&&t.at("enabled")==true&&
            t.at("velocity")==Json::array({0,0,0})&&!t.contains("node"),"Invalid mouse fracture test");
        if(t.contains("lift"))number(t.at("lift"),1,3.5);
    }
    if(t.contains("cycle"))require(t.at("cycle").is_boolean(),"Invalid fracture restore test");
    if(t.contains("branch"))require(t.at("branch").is_boolean(),"Invalid branch test");
    if(t.contains("shots"))require(t.at("shots").is_number_unsigned()&&t.at("shots")>=1&&t.at("shots")<=12,"Invalid shot count");
    if(t.contains("node"))require(t.at("node").is_number_unsigned(),"Invalid fracture node");
 }
 if(p.contains("temporary_generator")){
    const auto& g=p.at("temporary_generator");
    require(!p.contains("temporary_prefabs")&&!p.contains("preview_prefab")&&p.value("pause_simulation",true)&&g.is_object()&&g.size()==6,"Invalid temporary generator");
    const auto type=g.at("type").get<std::string>();
    require(!type.empty()&&type.size()<128&&g.at("options").is_object()&&g.at("count").is_number_integer()&&g.at("seed").is_number_integer(),"Invalid generator fields");
    number(g.at("count"),1,1024);number(g.at("seed"),0,2147483647);
    vector3(g.at("position"));vector3(g.at("size"));
    for(const auto& x:g.at("size"))number(x,.00001,1000);
 }
 const bool cudaTest=p.contains("cuda_diagnostics");
 if(cudaTest){
    const auto& mode=p.at("cuda_diagnostics");
    require((mode=="sync"||mode=="sync_no_pairs"||mode=="async"||mode=="async_no_pairs")&&
        !p.value("pause_simulation",true)&&p.at("variants").size()==1&&scene=="Default"&&
        !p.contains("physics_mode")&&!p.contains("temporary_generator")&&!p.contains("preview_prefab"),
        "Invalid CUDA diagnostics");
 }
 if(p.contains("temporary_prefabs")){
    const auto& items=p.at("temporary_prefabs");
    require(!p.contains("preview_prefab")&&(cudaTest||p.value("pause_simulation",true))&&items.is_array()&&!items.empty()&&items.size()<=1024,"Invalid temporary prefab batch");
    for(const auto& item:items){
        const auto name=item.at("name").get<std::string>();
        if(cudaTest)require(items.size()<=32&&item.size()==2,"Expected simple CUDA test prefabs");
        require(item.is_object()&&item.size()==2+item.count("pbr")+item.count("collision_roundtrip")&&!name.empty()&&name.size()<128,"Invalid temporary prefab");
        vector3(item.at("position"));
        if(item.contains("collision_roundtrip")){
            const auto& mode=item.at("collision_roundtrip");
            require(items.size()<=12&&(mode=="original"||mode=="rotated"||mode=="box"||mode=="convex"||mode=="compound"||mode=="none"||mode=="static"),"Invalid collision check");
        }
        if(item.contains("pbr")){
            const auto& pbr=item.at("pbr");
            require(pbr.is_array()&&pbr.size()==5,"Expected RGB, roughness and metallic");
            for(const auto& x:pbr)number(x,0,1);
        }
    }
 }
 if(p.contains("preview_prefab")){
    const auto& preview=p.at("preview_prefab");
    require(p.value("pause_simulation",true)&&preview.is_object()&&preview.size()==2+preview.count("scale")+preview.count("rotation")+preview.count("ground_size")+preview.count("panel")+preview.count("material")+preview.count("panel_only")+preview.count("prefetch")&&(!preview.contains("panel")||preview.at("panel").is_boolean())&&preview.contains("name")&&preview.contains("position"),"Preview requires paused simulation, name and position");
    if(preview.contains("prefetch"))require(preview.at("prefetch").is_boolean()&&preview.value("panel",false),"prefetch requires panel");
    if(preview.contains("panel_only"))require(preview.at("panel_only").is_boolean()&&preview.value("panel",false),"panel_only requires panel");
    if(preview.contains("scale")||preview.contains("rotation")){
        require(preview.at("name")=="Cube"&&!preview.value("panel",false),"Transform requires a scene Cube preview");
        if(preview.contains("scale")){vector3(preview.at("scale"));for(const auto& v:preview.at("scale"))number(v,.001,1000);}
        if(preview.contains("rotation"))vector3(preview.at("rotation"));
    }
    if(preview.contains("ground_size")){require(preview.at("name")=="Ground","ground_size requires Ground");number(preview.at("ground_size"),.1,2000);}
    if(preview.contains("material"))require(preview.at("material").is_string()&&preview.at("material").get<std::string>().size()<128,"Invalid preview material");
    const auto name=preview.at("name").get<std::string>();
    require(!name.empty()&&name.size()<128,"Invalid preview prefab");vector3(preview.at("position"));
 }
 if(p.contains("settings_base"))require(p.at("settings_base")=="current"||p.at("settings_base")=="defaults","Invalid settings_base");
 if(p.contains("sample_luma"))require(p.at("sample_luma").is_boolean(),"sample_luma must be boolean");
 if(p.contains("pause_simulation"))require(p.at("pause_simulation").is_boolean(),"pause_simulation must be boolean");if(p.contains("require_stable_image"))require(p.at("require_stable_image").is_boolean(),"require_stable_image must be boolean");if(p.contains("fixed_time")&&!p.at("fixed_time").is_null())number(p.at("fixed_time"),0,1e6);
 const auto& variants=p.at("variants");require(variants.is_array()&&!variants.empty()&&variants.size()<=8,"Expected 1 to 8 variants");std::set<std::string> names;
 for(const auto& v:variants){for(auto i=v.begin();i!=v.end();++i)require(i.key()=="name"||i.key()=="settings"||i.key()=="camera"||i.key()=="camera_path"||i.key()=="objects"||i.key()=="expected_passes","Unsupported variant field");const auto name=v.at("name").get<std::string>();require(!name.empty()&&name.size()<40&&name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==std::string::npos&&names.insert(name).second,"Invalid variant name");
  if(v.contains("settings"))settings(v.at("settings"));if(v.contains("camera"))camera(v.at("camera"));if(v.contains("objects"))materials(v.at("objects"));
  if(v.contains("expected_passes")){require(v.at("expected_passes").is_object(),"expected_passes must be object");for(auto i=v.at("expected_passes").begin();i!=v.at("expected_passes").end();++i)require(i.key().size()<128&&i.value().is_boolean(),"Invalid pass assertion");}
  if(v.contains("camera_path")){const auto& path=v.at("camera_path");require(path.is_array()&&path.size()>=2&&path.size()<=64,"Expected 2 to 64 camera points");double previous=-1;for(const auto& point:path){camera(point);number(point.at("t"),0,1);const double t=point.at("t").get<double>();require(t>previous,"Path times must increase");previous=t;}require(path.front().at("t")==0&&path.back().at("t")==1,"Path must span 0 to 1");}
 }
}
}
