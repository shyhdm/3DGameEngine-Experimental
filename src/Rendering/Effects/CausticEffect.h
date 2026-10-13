#pragma once
#include "Rendering/RayTracing/RayReflections.h"
#include <memory>
namespace engine {
class CausticEffect final {
public:
    ~CausticEffect(){glDeleteTextures(5,photons_);glDeleteTextures(1,&image_);if(fbo_)gl::DeleteFramebuffers(1,&fbo_);if(vao_)gl::DeleteVertexArrays(1,&vao_);}
    bool ready()const{return valid_&&active_;}
    void reset(){keys_.clear();active_=false;valid_=false;projectionValid_=false;}
    void prepare(const std::filesystem::path& path,const std::vector<RayReflections::Entry>& entries,RayReflections& rays,int width,int height,const glm::mat4& vp,glm::vec3 sun,glm::vec3 radiance,const CausticSettings& settings){
        active_=false;if(width<=0||height<=0||glm::dot(sun,sun)<.001f||std::max({radiance.x,radiance.y,radiance.z})<=0)return;
        sun=glm::normalize(sun);glm::vec3 u=glm::normalize(glm::cross(std::abs(sun.y)<.99f?glm::vec3(0,1,0):glm::vec3(0,0,1),sun)),v=glm::cross(sun,u);
        glm::vec2 low(FLT_MAX),high(-FLT_MAX);float start=-FLT_MAX;bool glass=false,animated=false,spectrum=false;std::vector<Key> keys;
        for(const auto& e:entries){if(!e.mesh)continue;MaterialSettings m=e.settings?*e.settings:MaterialSettings{};keys.push_back({e.mesh,e.mesh->geometryRevision(),e.mesh->poseRevision(),e.matrix,e.color,e.metallic,e.roughness,m,e.baseTexture,e.maps});for(const auto& mapping:m.mappings)animated|=bool(mapping.animation);
            auto [a,b]=e.mesh->worldBounds(e.matrix);bool transmitting=m.transmission>.001f&&!m.unlit&&e.roughness<=.12f;
            for(int i=0;i<8;++i){glm::vec3 q(i&1?b.x:a.x,i&2?b.y:a.y,i&4?b.z:a.z);start=std::max(start,glm::dot(q,sun));if(transmitting){glm::vec2 projected(glm::dot(q,u),glm::dot(q,v));low=glm::min(low,projected);high=glm::max(high,projected);}}
            glass|=transmitting;spectrum|=transmitting&&m.dispersion>0.f;
        }
        if(!glass)return;
        const bool photonChanged=!valid_||animated||keys!=keys_||sun!=sun_||radiance!=radiance_||settings.radius!=previousSettings_.radius;
        const int requestedResolution=std::clamp(settings.photonResolution,64,512);
        if(!photonChanged&&projectionValid_&&resolution_==requestedResolution&&width_==width&&height_==height&&previousVP_==vp&&previousSettings_==settings){active_=true;return;}
        State saved;
        if(!trace_){std::ifstream input(path/"RayTracing/Tracing/RayReflections.glsl"),snippet(path/"RayTracing/Caustics/PhotonTrace.glsl");if(!input||!snippet)throw std::runtime_error("Cannot read caustic shaders");std::string source((std::istreambuf_iterator<char>(input)),{}),body((std::istreambuf_iterator<char>(snippet)),{});auto main=source.rfind("void main(){");if(main==std::string::npos)throw std::runtime_error("Caustic shader entry missing");source.insert(main,body+"\n");const std::string call="    evaluateRays(ivec2(gl_FragCoord.xy),ivec2(viewport),outputColor,outputLighting,outputTransmission,outputReservoir,outputReservoirWeight);";auto pos=source.find(call);if(pos==std::string::npos)throw std::runtime_error("Caustic shader dispatch missing");source.replace(pos,call.size(),"#if defined(PASS_CAUSTIC)\n    evaluatePhoton();\n#else\n"+call+"\n#endif");auto trace=std::make_unique<Shader>();trace->loadSource(source,{"Caustic"},"PhotonTrace");auto splat=std::make_unique<Shader>(path/"RayTracing/Caustics/PhotonSplat.glsl",std::initializer_list<std::string>{"Splat"});trace_=std::move(trace);splat_=std::move(splat);gl::GenFramebuffers(1,&fbo_);gl::GenVertexArrays(1,&vao_);glGenTextures(5,photons_);glGenTextures(1,&image_);}
        int resolution=std::clamp(settings.photonResolution,64,512);const int photonGrid=spectrum?int(std::sqrt(double(resolution*resolution)/3.0)):resolution;
        if(resolution!=resolution_){for(auto texture:photons_)allocate(texture,resolution,resolution,0x8814);resolution_=resolution;valid_=false;}
        if(width_!=width||height_!=height){allocate(image_,width,height,0x8814);width_=width;height_=height;}
        glDisable(GL_DEPTH_TEST);glDisable(GL_CULL_FACE);glDisable(GL_BLEND);glDisable(GL_SCISSOR_TEST);glDisable(GL_STENCIL_TEST);glDisable(0x8DB9);glDepthMask(GL_FALSE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);gl::BindVertexArray(vao_);
        if(photonChanged||!valid_){
            low-=glm::vec2(.01f);high+=glm::vec2(.01f);trace_->usePass("Caustic");rays.bindCausticScene(*trace_);trace_->setVector2("viewport",glm::vec2(float(resolution)));trace_->setVector4("previousEye",glm::vec4(radiance,0));trace_->setVector3("photonU",u);trace_->setVector3("photonV",v);trace_->setVector3("photonDirection",sun);trace_->setVector4("photonDomain",glm::vec4(low,high));trace_->setFloat("photonStart",start+1);trace_->setFloat("photonArea",(high.x-low.x)*(high.y-low.y)/float(photonGrid*photonGrid));trace_->setFloat("photonSmoothing",std::clamp(settings.radius,.005f,.5f)/.035f*2.f);trace_->setBool("packedSpectrum",spectrum);trace_->setInt("photonGrid",photonGrid);
            gl::BindFramebuffer(gl::Framebuffer,fbo_);for(int i=0;i<5;++i)gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0+i,GL_TEXTURE_2D,photons_[i],0);const GLenum targets[]={0x8CE0,0x8CE1,0x8CE2,0x8CE3,0x8CE4};gl::DrawBuffers(5,targets);glReadBuffer(0x8CE0);check();glViewport(0,0,resolution,resolution);glDrawArrays(GL_TRIANGLES,0,3);
            keys_=std::move(keys);sun_=sun;radiance_=radiance;valid_=true;
        }
        gl::BindFramebuffer(gl::Framebuffer,fbo_);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,image_,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE1,GL_TEXTURE_2D,0,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE2,GL_TEXTURE_2D,0,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE3,GL_TEXTURE_2D,0,0);gl::FramebufferTexture2D(gl::Framebuffer,0x8CE4,GL_TEXTURE_2D,0,0);glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);check();glViewport(0,0,width,height);glClearColor(0,0,0,0);glClear(GL_COLOR_BUFFER_BIT);glEnable(GL_BLEND);glBlendFunc(GL_ONE,GL_ONE);State::equation()(0x8006,0x8006);
        splat_->usePass("Splat");splat_->setInt("photonPosition",0);splat_->setInt("photonNormal",1);splat_->setInt("photonFlux",2);splat_->setInt("photonDu",4);splat_->setInt("photonDv",5);splat_->setInt("guides",3);splat_->setInt("photonResolution",resolution);splat_->setInt("photonGrid",photonGrid);splat_->setBool("packedSpectrum",spectrum);splat_->setInt("guideBank",rays.causticBank());splat_->setVector2("guideSize",rays.causticGuideSize());splat_->setVector2("viewport",glm::vec2(float(width),float(height)));splat_->setMatrix4("viewProjection",vp);splat_->setFloat("maxDistance",std::clamp(settings.maxDistance,.1f,10.f));splat_->setFloat("strength",std::clamp(settings.strength,0.f,2.f));gl::ActiveTexture(gl::Texture0+3);gl::BindSampler(3,0);glBindTexture(0x8C1A,rays.causticGuides());
        for(int i=0;i<3;++i)bind(i,photons_[i]);bind(4,photons_[3]);bind(5,photons_[4]);gl::DrawArraysInstanced(GL_TRIANGLES,0,6,spectrum?photonGrid*photonGrid*7:resolution*resolution);
        active_=true;projectionValid_=true;previousVP_=vp;previousSettings_=settings;
    }
    void bind(Material& material){material.set("hasCaustics",active_);if(active_){material.set("causticImage",28);GLint active;glGetIntegerv(0x84E0,&active);bind(28,image_);gl::ActiveTexture(active);}}
private:
    struct Key{const Mesh* mesh;std::uint64_t geometry,pose;glm::mat4 matrix;glm::vec3 color;float metallic,roughness;MaterialSettings material;const Texture* texture;std::array<const Texture*,materialMapCount> maps;bool operator==(const Key&)const=default;};
    struct State{
        using Equation=void(APIENTRY*)(GLenum,GLenum);static Equation equation(){static auto f=reinterpret_cast<Equation>(glfwGetProcAddress("glBlendEquationSeparate"));return f;}
        GLint draw,read,readBuffer,viewport[4],program,vao,active,buffer,textures[6][3],samplers[6],polygon[2],blend[6];GLboolean depth,cull,blending,scissor,stencil,srgb,write,colors[4];GLfloat clear[4];
        State():depth(glIsEnabled(GL_DEPTH_TEST)),cull(glIsEnabled(GL_CULL_FACE)),blending(glIsEnabled(GL_BLEND)),scissor(glIsEnabled(GL_SCISSOR_TEST)),stencil(glIsEnabled(GL_STENCIL_TEST)),srgb(glIsEnabled(0x8DB9)){
            glGetIntegerv(0x8CA6,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_READ_BUFFER,&readBuffer);glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x85B5,&vao);glGetIntegerv(0x84E0,&active);glGetIntegerv(0x8C2A,&buffer);glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&write);glGetBooleanv(GL_COLOR_WRITEMASK,colors);glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);const GLenum params[]={0x80C9,0x80C8,0x80CB,0x80CA,0x8009,0x883D};for(int i=0;i<6;++i)glGetIntegerv(params[i],&blend[i]);for(int i=0;i<6;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i][0]);glGetIntegerv(0x8C1D,&textures[i][1]);glGetIntegerv(0x8C2C,&textures[i][2]);glGetIntegerv(0x8919,&samplers[i]);}gl::ActiveTexture(active);
        }
        ~State(){gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glReadBuffer(readBuffer);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);gl::UseProgram(program);gl::BindVertexArray(vao);for(int i=0;i<6;++i){gl::ActiveTexture(gl::Texture0+i);glBindTexture(GL_TEXTURE_2D,textures[i][0]);glBindTexture(0x8C1A,textures[i][1]);glBindTexture(0x8C2A,textures[i][2]);gl::BindSampler(i,samplers[i]);}gl::BindBuffer(0x8C2A,buffer);gl::ActiveTexture(active);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blending);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(GL_STENCIL_TEST,stencil);restore(0x8DB9,srgb);glDepthMask(write);glColorMask(colors[0],colors[1],colors[2],colors[3]);glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glClearColor(clear[0],clear[1],clear[2],clear[3]);gl::BlendFuncSeparate(blend[0],blend[1],blend[2],blend[3]);equation()(blend[4],blend[5]);}
        static void restore(GLenum flag,bool enabled){if(enabled)glEnable(flag);else glDisable(flag);}
    };
    std::unique_ptr<Shader> trace_,splat_;GLuint photons_[5]{},image_=0,fbo_=0,vao_=0;int resolution_=0,width_=0,height_=0;bool active_=false,valid_=false,projectionValid_=false;glm::mat4 previousVP_{1};CausticSettings previousSettings_{};glm::vec3 sun_{},radiance_{};std::vector<Key> keys_;
    static void bind(int unit,GLuint texture){gl::ActiveTexture(gl::Texture0+unit);gl::BindSampler(unit,0);glBindTexture(GL_TEXTURE_2D,texture);}
    static void allocate(GLuint texture,int w,int h,GLint format){bind(0,texture);glTexImage2D(GL_TEXTURE_2D,0,format,w,h,0,GL_RGBA,GL_FLOAT,nullptr);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);}
    static void check(){if(gl::CheckFramebufferStatus(gl::Framebuffer)!=0x8CD5)throw std::runtime_error("Caustic framebuffer is incomplete");}
};
}

