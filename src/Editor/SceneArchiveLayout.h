#pragma once
#include <nlohmann/json.hpp>
#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>

namespace engine {
// Version 2 keeps managed tiles in their owner's attachment. RFC 6902 patches
// retain every field while storing the shared tile layout just once.
class SceneArchiveLayout final {
public:
    using Json=nlohmann::json;
    static void compact(Json& document) {
        auto& objects=document.at("objects");std::map<std::uint64_t,std::size_t> owners;
        for(std::size_t i=0;i<objects.size();++i){const auto& o=objects[i];
            if(o.contains("mesh")&&o["mesh"].is_object()&&!o["mesh"].value("terrainDefinition",Json()).is_null())owners.emplace(o.at("id").get<std::uint64_t>(),i);
        }
        std::map<std::uint64_t,Json> groups;Json retained=Json::array();
        for(auto& o:objects){const auto& mesh=o.value("mesh",Json());const auto owner=mesh.is_object()?mesh.value("terrainOwner",std::uint64_t(0)):0;
            if(owner&&owner!=o.at("id").get<std::uint64_t>()&&owners.contains(owner)){
                auto& group=groups[owner];if(group.is_null())group={{"version",1},{"template",o},{"patches",Json::array()}};
                group["patches"].push_back(Json::diff(group["template"],o));
            }else retained.push_back(std::move(o));
        }
        if(groups.empty()){objects=std::move(retained);return;}
        for(auto& o:retained)if(auto it=groups.find(o.at("id").get<std::uint64_t>());it!=groups.end())o["terrainTiles"]=std::move(it->second);
        objects=std::move(retained);document["version"]=2;
    }
    static Json expand(const Json& document) {
        Json result=document,objects=Json::array();
        for(auto o:document.at("objects")){
            if(o.contains("terrainTiles")){
                auto group=std::move(o["terrainTiles"]);o.erase("terrainTiles");
                if(group.at("version")!=1||!group.at("patches").is_array()||group.at("patches").size()>4096)throw std::runtime_error("Invalid terrain tile archive.");
                const auto owner=o.at("id");
                for(const auto& patch:group.at("patches")){
                    auto tile=group.at("template").patch(patch);
                    if(tile.at("id")==owner||tile.at("mesh").at("terrainOwner")!=owner||tile.contains("terrainTiles")||tile.contains("terrainFile"))throw std::runtime_error("Invalid terrain tile owner.");
                    objects.push_back(std::move(tile));
                }
            }
            objects.push_back(std::move(o));
        }
        // Shared resources and material references are defined in capture order.
        std::stable_sort(objects.begin(),objects.end(),[](const auto& a,const auto& b){return a.at("index").template get<std::size_t>()<b.at("index").template get<std::size_t>();});
        result["objects"]=std::move(objects);return result;
    }
};
}
