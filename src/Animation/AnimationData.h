#pragma once
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <cstdint>
#include <vector>
namespace engine {
struct AnimationNode {int parent=-1;glm::vec3 translation{0},scale{1};glm::quat rotation{1,0,0,0};glm::mat4 rest{1};bool matrix=false;};
struct AnimationSkin {std::vector<std::size_t> joints;std::vector<glm::mat4> inverseBind;};
struct AnimationTrack {enum class Path {Translation,Rotation,Scale};Path path;std::size_t node=0;std::string interpolation="LINEAR";std::vector<float> times;std::vector<glm::vec4> values;};
struct AnimationClip {std::string name;float duration=0;std::vector<AnimationTrack> tracks;};
struct AnimationData {std::vector<AnimationNode> nodes;std::vector<AnimationSkin> skins;std::vector<AnimationClip> clips;};
struct AnimatorSettings {int clip=0;bool playing=true,loop=true;float speed=1,seek=0;std::uint64_t seekSerial=0;};
}
