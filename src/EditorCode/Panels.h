#include "Core/EditorCodeApi.h"
#include <cstring>
bool EditorDrawRenderPanel(const char*,void*);
// Only dispatch synchronous UI actions. The engine owns values, undo and physics.
extern "C" __declspec(dllexport) bool EditorDraw(const char* panel,void* context,EditorPanelAction action){
    if(EditorDrawRenderPanel(panel,context))return true;
    if(!action)return false;
    const auto item=[&](const char* key){return action(context,key);};
    if(std::strcmp(panel,"camera")==0){
        item("type");item("position");item("yaw");item("pitch");item("sceneCamera");
        if(item("cameraGroup")){item("fov");item("speed");item("near");item("far");}
    }else if(std::strcmp(panel,"rigidPhysics")==0){
        if(item("physicsGroup")){
            if(item("dynamic")){item("mass");item("velocity");item("angularVelocity");item("linearDamping");item("angularDamping");item("state");}
            item("staticFriction");item("dynamicFriction");item("restitution");
        }
    }else if(std::strcmp(panel,"softPhysics")==0){
        item("mass");item("linearDamping");item("state");item("dynamicFriction");item("stiffness");item("poisson");item("elasticityDamping");
    }else if(std::strcmp(panel,"directionalLight")==0){
        item("type");item("azimuth");item("elevation");
        if(item("lightGroup")){item("color");item("intensity");}
    }else if(std::strcmp(panel,"punctualLight")==0){
        item("type");item("enabled");item("debugGrid");item("position");item("rotation");
        if(item("lightGroup")){item("color");item("intensity");item("range");item("innerCone");item("outerCone");}
    }else if(std::strcmp(panel,"settings")==0){
        item("editor");item("render");item("physics");item("world");
    }else return false;
    return true;
}
