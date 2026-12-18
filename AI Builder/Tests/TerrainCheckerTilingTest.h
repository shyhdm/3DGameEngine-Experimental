#include "Rendering/TerrainTextureMapping.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace engine;
static int checks=0;
static void require(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
int main()try {
    // Preview floor uses normalized mesh UVs: changing the model/floor bounds
    // must preserve the same two-metre repeat as a Ground prefab's metre UVs.
    for(auto size:{glm::vec2(3,6),glm::vec2(200,1280),glm::vec2(33280,17)}) {
        auto repeats=terrainPlaneTiling(size);
        auto density=repeats/size;
        require(glm::length(density-glm::vec2(.5f))<.00001f,"preview floor checker density differs");
        require(glm::length((terrainTextureCoordinate({2,0,-2})-terrainTextureCoordinate({0,0,0}))*glm::vec2(100)-density*2.f)<.00001f,"preview and scene ground disagree");
    }
    for(float metres:{2.f,4.f})for(float x:{-500.f,-10.f,0.f,20.f,330.f}){
        glm::vec3 point{x,0,-x};
        const auto uv=groundTextureCoordinate(point,metres);
        const glm::vec2 multiplier{.25f,1.5f};
        const auto old=terrainTextureCoordinate(point)*(200.f/metres)*multiplier;
        require(glm::length(uv*multiplier-old)<.0001f,"legacy phase mismatch");
        require(glm::length(groundTextureCoordinate(point+glm::vec3(metres,0,-metres),metres)-uv-glm::vec2(1))<.0001f,"metric UV mismatch");
    }
    // A two-metre displacement is one texture repeat regardless of terrain
    // extent, tile origin, or local mesh scale. Translation is excluded by UVs.
    for(float extent:{1.f,200.f,1280.f,33280.f})for(float origin:{-16640.f,-1280.f,0.f,1280.f}) {
        glm::mat4 matrix(1);matrix[0][0]=extent;matrix[2][2]=extent;matrix[3]=glm::vec4(91,7,-43,1);
        auto scale=terrainTextureScale(matrix);
        auto uv=[&](float metres){return terrainTextureCoordinate(glm::vec3(scale*glm::vec4(metres/extent,0,metres/extent,1)))*glm::vec2(100);};
        auto delta=uv(origin+2)-uv(origin);
        require(std::abs(delta.x-1)<.002f&&std::abs(delta.y+1)<.002f,"checker density changes across terrain extents or tiles");
    }
    std::cout<<"PASS "<<checks<<" terrain checker mapping checks; no engine window\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
