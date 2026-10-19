#pragma once
#include "Physics/PhysicsWorld/PhysicsWorld.h"
#include "Rendering/Shader.h"
#include "Rendering/Graphics/GpuBuffer.h"
#include "Physics/DebugTools/HeightfieldDebugMesh.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cmath>
#include <cstddef>
#include <limits>

namespace engine {
// Read actual collision geometry, including each part of compound shapes.
// This also works while paused and with PhysX Release libraries.
class PhysicsDebugRenderer final {
public:
    PhysicsDebugRenderer()=default;
    PhysicsDebugRenderer(const PhysicsDebugRenderer&)=delete;
    PhysicsDebugRenderer& operator=(const PhysicsDebugRenderer&)=delete;
    ~PhysicsDebugRenderer() { if(vao_) gl::DeleteVertexArrays(1,&vao_); }
    void Draw(const PhysicsWorld& world,const glm::mat4& viewProjection) {
        vertices_.clear();heightfields_.beginFrame();
        struct Field {physx::PxHeightFieldGeometry geometry;physx::PxTransform pose;bool isStatic;};
        std::vector<Field> fields;
        world.ForEachCollisionShape([this,&fields](const physx::PxGeometry& geometry,const physx::PxTransform& pose,bool isStatic) {
            if(geometry.getType()==physx::PxGeometryType::eHEIGHTFIELD){fields.push_back({static_cast<const physx::PxHeightFieldGeometry&>(geometry),pose,isStatic});return;}
            lineColor_=isStatic?glm::vec3(1.0f,1.0f,0.0f):glm::vec3(0.2f,1.0f,0.35f);
            append(geometry,pose);
        });
        if(vertices_.empty()&&fields.empty()){heightfields_.endFrame();return;}
        if(vertices_.size()>static_cast<size_t>(std::numeric_limits<GLsizei>::max()))
            throw std::length_error("Physics debug mesh is too large.");
        struct State {
            GLint program=0,vao=0,buffer=0,depthFunc=GL_LESS;
            GLboolean depth=glIsEnabled(GL_DEPTH_TEST),write=GL_TRUE;
            State() {
                glGetIntegerv(gl::CurrentProgram,&program);
                glGetIntegerv(gl::VertexArrayBinding,&vao);
                glGetIntegerv(gl::ArrayBufferBinding,&buffer);
                glGetBooleanv(GL_DEPTH_WRITEMASK,&write);
                glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
            }
            ~State() {
                if(depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
                glDepthMask(write); glDepthFunc(static_cast<GLenum>(depthFunc));
                gl::BindVertexArray(vao); gl::BindBuffer(gl::ArrayBuffer,buffer);
                gl::UseProgram(program);
            }
        } restore;
        if(!vao_) {
            shader_.loadSource(R"(#version 330 core
#ifdef VERTEX_SHADER
layout(location=0) in vec3 position;
layout(location=1) in vec3 vertexColor;
out vec3 lineColor;
uniform mat4 viewProjection;
void main() { gl_Position=viewProjection*vec4(position,1.0); lineColor=vertexColor; }
#endif
#ifdef FRAGMENT_SHADER
in vec3 lineColor;
out vec4 color;
void main() {
    // Small bounded bias keeps coincident collision edges visible without disabling occlusion.
    float bias=clamp(fwidth(gl_FragCoord.z),0.000001,0.00002);
    gl_FragDepth=max(0.0,gl_FragCoord.z-bias);
    color=vec4(lineColor,1.0);
}
#endif
)");
            gl::GenVertexArrays(1,&vao_);
            if(!vao_) throw std::runtime_error("Cannot allocate physics debug VAO.");
        }
        if(!buffer_)buffer_.Allocate(0);
        if(!vertices_.empty())buffer_.Upload(vertices_.data(),vertices_.size()*sizeof(Vertex));
        gl::BindVertexArray(vao_);
        gl::BindBuffer(gl::ArrayBuffer,buffer_.id());
        gl::EnableVertexAttribArray(0);
        gl::VertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,position)));
        gl::EnableVertexAttribArray(1);
        gl::VertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),reinterpret_cast<const void*>(offsetof(Vertex,color)));
        shader_.use(); shader_.setMatrix4("viewProjection",viewProjection);
        glEnable(GL_DEPTH_TEST); glDepthFunc(GL_LEQUAL); glDepthMask(GL_FALSE);
        DrawCalls::Scope collisionScope(std::nullopt,"Collision",{},"CollisionLines",0,vao_);
        if(!vertices_.empty())glDrawArrays(GL_LINES,0,static_cast<GLsizei>(vertices_.size()));
        drawHeightfields(fields,viewProjection);heightfields_.endFrame();
    }
    std::size_t heightfieldUploads()const noexcept{return heightfields_.uploads();}
    std::size_t heightfieldDrawnIndices()const noexcept{return heightfields_.drawnIndices();}
    void DrawSoft(const Mesh& mesh,const glm::mat4& viewProjection,bool isStatic){
        struct State {
            GLint program=0,vao=0,polygon[2]{},depthFunc=GL_LESS;
            GLfloat offsetFactor=0,offsetUnits=0;
            GLboolean cull=glIsEnabled(GL_CULL_FACE),depth=glIsEnabled(GL_DEPTH_TEST),write=GL_TRUE,
                offset=glIsEnabled(GL_POLYGON_OFFSET_LINE);
            State() {
                glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(gl::VertexArrayBinding,&vao);
                glGetIntegerv(GL_POLYGON_MODE,polygon);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);
                glGetBooleanv(GL_DEPTH_WRITEMASK,&write);
                glGetFloatv(GL_POLYGON_OFFSET_FACTOR,&offsetFactor);glGetFloatv(GL_POLYGON_OFFSET_UNITS,&offsetUnits);
            }
            ~State() {
                gl::UseProgram(program);gl::BindVertexArray(vao);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);
                if(cull)glEnable(GL_CULL_FACE);else glDisable(GL_CULL_FACE);
                if(depth)glEnable(GL_DEPTH_TEST);else glDisable(GL_DEPTH_TEST);
                if(offset)glEnable(GL_POLYGON_OFFSET_LINE);else glDisable(GL_POLYGON_OFFSET_LINE);
                glPolygonOffset(offsetFactor,offsetUnits);glDepthMask(write);glDepthFunc(depthFunc);
            }
        } restore;
        if(!softReady_){softShader_.loadSource(R"GLSL(
#ifdef VERTEX_SHADER
layout(location=0) in vec3 position;uniform mat4 viewProjection;
void main(){gl_Position=viewProjection*vec4(position,1);}
#endif
#ifdef FRAGMENT_SHADER
out vec4 color;
uniform vec3 wireColor;
void main(){color=vec4(wireColor,1);}
#endif
)GLSL");softReady_=true;}
        softShader_.use();softShader_.setVector3("wireColor",isStatic?glm::vec3(1,1,0):glm::vec3(.2f,1,.35f));softShader_.setMatrix4("viewProjection",viewProjection);mesh.bindSkin(softShader_);
        // Use scene depth for self/scene occlusion; offset only the coincident wire surface.
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LEQUAL);glDepthMask(GL_FALSE);glDisable(GL_CULL_FACE);
        glEnable(GL_POLYGON_OFFSET_LINE);glPolygonOffset(-1.f,-1.f);glPolygonMode(GL_FRONT_AND_BACK,GL_LINE);
        DrawCalls::Scope scope(std::nullopt,"Collision",{},"SoftCollisionGPU");mesh.draw();
    }
private:
    HeightfieldDebugMesh heightfields_;
    Shader heightfieldShader_;bool heightfieldReady_=false;
    template<class Fields> void drawHeightfields(const Fields& fields,const glm::mat4& viewProjection) {
        if(fields.empty())return;
        if(!heightfieldReady_) {
            heightfieldShader_.loadSource(R"(
#version 330 core
#ifdef VERTEX_SHADER
layout(location=0) in vec3 position;
uniform mat4 viewProjection;
void main(){gl_Position=viewProjection*vec4(position,1);}
#endif
#ifdef FRAGMENT_SHADER
uniform vec3 wireColor;
out vec4 color;
void main(){float bias=clamp(fwidth(gl_FragCoord.z),0.000001,0.00002);gl_FragDepth=max(0.0,gl_FragCoord.z-bias);color=vec4(wireColor,1);}
#endif
)");heightfieldReady_=true;
        }
        heightfieldShader_.use();
        for(const auto& field:fields) {
            const auto& p=field.pose;const auto& g=field.geometry;
            const auto model=glm::translate(glm::mat4(1),glm::vec3(p.p.x,p.p.y,p.p.z))*glm::mat4_cast(glm::quat(p.q.w,p.q.x,p.q.y,p.q.z))*glm::scale(glm::mat4(1),glm::vec3(g.rowScale,g.heightScale,g.columnScale));
            const auto matrix=viewProjection*model;
            const auto& cache=heightfields_.prepare(*g.heightField);
            heightfieldShader_.setMatrix4("viewProjection",matrix);heightfieldShader_.setVector3("wireColor",field.isStatic?glm::vec3(1,1,0):glm::vec3(.2f,1,.35f));
            DrawCalls::Scope scope(std::nullopt,"Collision",{},"HeightfieldCollision");heightfields_.draw(cache,matrix);
        }
    }
    Shader softShader_;bool softReady_=false;
    Shader shader_;
    GpuBuffer buffer_;
    GLuint vao_=0;
    struct Vertex { glm::vec3 position,color; };
    std::vector<Vertex> vertices_;
    glm::vec3 lineColor_{0.2f,1.0f,0.35f};
    void line(const physx::PxTransform& pose,physx::PxVec3 a,physx::PxVec3 b) {
        a=pose.transform(a); b=pose.transform(b);
        vertices_.push_back({{a.x,a.y,a.z},lineColor_}); vertices_.push_back({{b.x,b.y,b.z},lineColor_});
    }
    template<class Point> void curve(const physx::PxTransform& pose,Point point,float begin,float end,int segments=64) {
        auto previous=point(begin);
        for(int i=1;i<=segments;++i) {
            auto next=point(begin+(end-begin)*static_cast<float>(i)/segments);
            line(pose,previous,next); previous=next;
        }
    }
    void append(const physx::PxGeometry& geometry,const physx::PxTransform& pose) {
        using namespace physx;
        constexpr float pi=3.14159265358979323846f;
        switch(geometry.getType()) {
        case PxGeometryType::eBOX: {
            const auto half=static_cast<const PxBoxGeometry&>(geometry).halfExtents;
            PxVec3 points[8];
            for(int i=0;i<8;++i) points[i]={(i&1)?half.x:-half.x,(i&2)?half.y:-half.y,(i&4)?half.z:-half.z};
            for(int i=0;i<8;++i) for(int bit=1;bit<=4;bit*=2)
                if(!(i&bit)) line(pose,points[i],points[i|bit]);
            break;
        }
        case PxGeometryType::eSPHERE: {
            const float r=static_cast<const PxSphereGeometry&>(geometry).radius;
            for(int axis=0;axis<3;++axis) curve(pose,[=](float t) {
                PxVec3 p(0); p[(axis+1)%3]=r*std::cos(t); p[(axis+2)%3]=r*std::sin(t); return p;
            },0,2*pi);
            break;
        }
        case PxGeometryType::eCAPSULE: {
            const auto& capsule=static_cast<const PxCapsuleGeometry&>(geometry);
            const float r=capsule.radius,h=capsule.halfHeight;
            for(float sign:{-1.0f,1.0f}) {
                curve(pose,[=](float t) { return PxVec3(sign*h,r*std::cos(t),r*std::sin(t)); },0,2*pi);
                for(int axis=1;axis<=2;++axis) curve(pose,[=](float t) {
                    PxVec3 p(sign*(h+r*std::cos(t)),0,0); p[axis]=r*std::sin(t); return p;
                },-pi/2,pi/2,64);
            }
            for(int i=0;i<4;++i) {
                const float angle=i*pi/2,y=r*std::cos(angle),z=r*std::sin(angle);
                line(pose,{-h,y,z},{h,y,z});
            }
            break;
        }
        case PxGeometryType::eTRIANGLEMESH: {
            const auto& geometryMesh=static_cast<const PxTriangleMeshGeometry&>(geometry);
            const auto& mesh=*geometryMesh.triangleMesh;
            const auto* points=mesh.getVertices();
            const auto* triangles=mesh.getTriangles();
            const bool shortIndices=mesh.getTriangleMeshFlags().isSet(PxTriangleMeshFlag::e16_BIT_INDICES);
            const auto index=[&](size_t i)->PxU32 {
                return shortIndices?static_cast<const PxU16*>(triangles)[i]:static_cast<const PxU32*>(triangles)[i];
            };
            for(PxU32 i=0;i<mesh.getNbTriangles();++i) {
                const size_t first=static_cast<size_t>(i)*3;
                const auto a=geometryMesh.scale.transform(points[index(first)]);
                const auto b=geometryMesh.scale.transform(points[index(first+1)]);
                const auto c=geometryMesh.scale.transform(points[index(first+2)]);
                line(pose,a,b);line(pose,b,c);line(pose,c,a);
            }
            break;
        }
        case PxGeometryType::eCONVEXMESH: {
            const auto& convex=static_cast<const PxConvexMeshGeometry&>(geometry);
            const auto* points=convex.convexMesh->getVertices();
            const auto* indices=convex.convexMesh->getIndexBuffer();
            for(PxU32 i=0;i<convex.convexMesh->getNbPolygons();++i) {
                PxHullPolygon polygon;
                if(!convex.convexMesh->getPolygonData(i,polygon)) continue;
                for(PxU32 j=0;j<polygon.mNbVerts;++j) {
                    const auto a=indices[polygon.mIndexBase+j];
                    const auto b=indices[polygon.mIndexBase+(j+1)%polygon.mNbVerts];
                    line(pose,convex.scale.transform(points[a]),convex.scale.transform(points[b]));
                }
            }
            break;
        }
        default: break;
        }
    }
};
} // namespace engine
