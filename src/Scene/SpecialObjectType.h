#pragma once
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <functional>
#include <map>
#include <memory>
#include <string>
struct ImDrawList;
namespace engine {
class Scene;class Object;
struct SpecialObjectRuntime {virtual ~SpecialObjectRuntime()=default;};
// Scene-owned extensions provide their own factory, inspector and behavior.
// Only the object's type ID and JSON state are persisted, never code pointers.
struct SpecialObjectType {
    using Action=std::function<nlohmann::json(Scene&,Object&,const nlohmann::json&)>;
    std::string id,name,scaleLabel="缩放";
    std::function<std::unique_ptr<Object>(Scene&,glm::vec3)> create;
    std::function<void(Scene&,Object&)> drawParameters,restore;
    std::function<void(Scene&,Object&,float)> update;
    std::function<void(ImDrawList&,glm::vec2,float,bool)> drawIcon;
    std::map<std::string,Action> actions;
};
}
