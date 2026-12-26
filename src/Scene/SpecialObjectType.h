#pragma once
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
struct ImDrawList;
namespace engine {
class Scene;class Object;
struct ObjectRuntime {virtual ~ObjectRuntime()=default;};
using SpecialObjectRuntime=ObjectRuntime;
// Shared callback contract. Scene extensions and engine generators have separate registries.
// Only the object's type ID and JSON state are persisted, never code pointers.
struct ObjectTypeDefinition {
    using Action=std::function<nlohmann::json(Scene&,Object&,const nlohmann::json&)>;
    std::string id,name,scaleLabel="缩放";
    std::function<std::unique_ptr<Object>(Scene&,glm::vec3)> create;
    using Draw=std::function<void(Scene&,Object&)>;
    Draw drawParameters,restore;
    // Callbacks draw contents only. The inspector owns headers and per-object fold state.
    struct ParameterSection {std::string title;Draw draw;};
    std::vector<ParameterSection> parameterSections;
    std::function<void(Scene&,Object&,float)> update;
    std::function<void(ImDrawList&,glm::vec2,float,bool)> drawIcon;
    std::map<std::string,Action> actions;
    glm::vec3 defaultScale{1};
    std::function<float(const Object&)> debugSphereRadius;
    std::function<glm::vec3(const Object&)> debugEmissionDirection;
};
struct SpecialObjectType : ObjectTypeDefinition {};
struct ParticleGeneratorType : ObjectTypeDefinition {
    // A global view change also updates the editable material selection.
    std::function<void(Object&,bool)> setDisplayMode;
    // Only for actual scene deletion, not property edits or preview teardown.
    std::function<void(Scene&,const Object&)> onDestroy;
};
}
