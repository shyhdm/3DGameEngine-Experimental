#pragma once
#include "Rendering/ShaderAssets.h"
#include "Rendering/TerrainMesh.h"
#include "Rendering/Effects/SubsurfaceEffect.h"
#include "Rendering/Effects/CausticEffect.h"
#include "Rendering/Effects/BloomEffect.h"
#include "Rendering/Effects/ScatterThickness.h"
#include "Scene/Prefab.h"
#include "Rendering/Graphics/Graphics.h"
#include "Rendering/ShadowMap.h"
#include "Rendering/EnvironmentLighting.h"
#include "Rendering/SpecialSurfaceRenderer.h"
#include "Rendering/Effects/LocalCaustics.h"
#include "Rendering/PbrLighting.h"
#include "Rendering/RayTracing/RayReflections.h"
#include "Tools/Camera.h"
#include "Rendering/Preview/PrefabCollisionPreview.h"

namespace engine {
// 独立离屏预览；碰撞辅助预览使用独立、不模拟的物理世界。
struct PreviewIllumination {
    glm::vec3 light=glm::normalize(glm::vec3{.6f,1,.4f}),radiance{1};
    const EnvironmentLighting* environment=nullptr;
    std::shared_ptr<Shader> lighting;
    GLuint lightingProgram=0;
    std::uint64_t revision=0;
    bool operator==(const PreviewIllumination&)const=default;
    static PreviewIllumination from(Scene* scene,const EnvironmentLighting* environment,const std::shared_ptr<Shader>& lighting={}){
        PreviewIllumination v;
        if(auto* sun=scene?scene->light():nullptr){
            v.light=-sun->direction();v.radiance=sun->radiance();
        }
        v.environment=environment;
        v.lighting=lighting;
        // Linking a replacement while the old programs are alive changes this ID.
        if(lighting&&!lighting->passes().empty())v.lightingProgram=lighting->passes().begin()->second;
        v.revision=environment?environment->revision():0;
        return v;
    }
};
class PrefabPreviewRenderer final {
public:
    explicit PrefabPreviewRenderer(const std::filesystem::path& assets,const std::shared_ptr<Shader>& lighting={})
        :subsurface_(assets/"Shaders/PostProcess/Subsurface.glsl"),bloom_(assets/"Shaders/PostProcess/Bloom.glsl"),reusedLighting_(lighting&&lighting->canShareLighting()),
         shader_(reusedLighting_?lighting:std::make_shared<Shader>(ShaderAssets::lighting(assets/"Shaders"),std::initializer_list<std::string>{"Lit","LitBasic","LitBasicPunctual","LitClassic","LitClassicPunctual","Shadow","Wireframe","Scatter","ScatterDepth","RayInputs"})),
         floor_(Mesh::plane(.5f)),shadow_(1024),material_(*shader_),floorMaterial_(*shader_),rayShaderPath_(assets/"Shaders") {
        for(auto* material:{&material_,&floorMaterial_}) {
            EnvironmentLighting::configure(*material);
            for(const auto* flag:{"hasNormalTexture","hasMetallicTexture","hasRoughnessTexture","hasAoTexture","hasEmissiveTexture"}) material->set(flag,false);
            material->set("emissiveStrength",0.f);
            material->set("hasShadowMap",true);material->set("shadowMap",1);
            material->set("lightDirection",glm::normalize(glm::vec3{-.6f,-1,-.4f}));
            material->set("lightColor",glm::vec3{1});material->set("ambientStrength",.25f);material->set("diffuseStrength",.75f);
            material->set("shadowBias",.0003f);material->set("shadowStrength",.8f);material->set("shadowFilterRadius",2);
        }
        auto& floorSettings=floorSettings_;floorSettings.texture=assets/"Textures"/"checker.png";floorSettings.ambient=.25f;floorSettings.diffuse=.75f;
        materialTextures_.apply(floorMaterial_,floorSettings,glm::vec3(1));
        material_.set("hasBaseTexture",false);

        floorMaterial_.set("materialColor",glm::vec3{1});
    }
    ~PrefabPreviewRenderer(){releaseTarget();}
    PrefabPreviewRenderer(const PrefabPreviewRenderer&)=delete;
    PrefabPreviewRenderer& operator=(const PrefabPreviewRenderer&)=delete;
    void setModel(const Prefab& prefab) {
        surfaces_.reset();
        localCaustics_.begin();
        if(reflections_)reflections_->resetHistory();rayFailed_=false;caustics_.reset();causticFailed_=false;
        transparent_.clear();
        mesh_=nullptr;privateMesh_.reset();parts_.clear();animationPose_.reset();
        source_=prefab.imported;
        if(const auto road=RoadModel::read(source_.get()))source_=road->scaled(*source_,prefab.initialScale);
        roadPreviewScale_=prefab.initialScale;
        models_.beginPreview();
        if(source_){
            parts_=source_->parts;
            if(source_->animation)animationPose_=std::make_shared<AnimationPose>(source_);
        }
        animationSettings_={};collisionPreview_.reset();tickAnimation(0);
        // A multipart GLB draws the parts below. The aggregate vertex stream is
        // only used for dimensions and counts, never upload a second copy of it.
        if(parts_.empty())mesh_=source_?&models_.Get(source_):&models_.Get(prefab.model);
        if(source_){
            std::erase_if(bounds_,[](const auto& x){return x.first.expired();});
            auto [it,fresh]=bounds_.try_emplace(source_);
            if(fresh)it->second=measure(source_->vertices,source_->indices.size());
            setBounds(it->second);
        }else setBounds(measure(mesh_->vertices(),mesh_->indices().size()));
        updateBounds(prefab);
        referenceCenter_=center_;referenceDimensions_=dimensions_;referenceRadius_=radius_;referenceBottom_=bottom_;
        groundUvScale_=glm::vec3(-1);updateGroundTextureCoordinates(prefab);
    }
    auto modelUploads()const{return models_.uploads()+privateUploads_;}
    auto modelReuses()const{return models_.reuses();}
    std::size_t vertices()const{return vertices_;}
    std::size_t triangles()const{return triangles_;}
    glm::vec3 dimensions()const{return dimensions_;}
    std::optional<std::size_t> collisionTriangles() const{return collisionPreview_.triangles();}
    const std::string& collisionError() const{return collisionPreview_.error();}
    GLuint texture() const{return color_;}
    bool reusedLighting()const{return reusedLighting_;}
    bool rayTracingPending()const{return reflections_&&reflections_->accumulating();}
    bool collisionPending() const{return collisionPreview_.pending();}
    bool tickAnimation(float dt) {
        if(!animationPose_)return false;
        const bool changed=animationPose_->update(animationSettings_,dt);
        for(std::size_t i=0;i<parts_.size();++i){parts_[i].mesh=animationPose_->meshes[i];parts_[i].transform=animationPose_->transforms[i];}
        return changed;
    }
    AnimationPose* animationPose(){return animationPose_.get();}
    AnimatorSettings& animationSettings(){return animationSettings_;}
    GLuint render(const Prefab& prefab,int width,int height,float yaw,float pitch,float zoom,LightingModel lighting=LightingModel::CookTorranceGGX,float exposureEV=0.76f,float environmentStrength=0.60f,bool showGround=true,bool wireframe=false,bool showCollision=false,bool allowCollisionChanges=true,bool collisionOnly=false,bool rayTracing=false,const RayTracingSettings& rayParameters={},const CausticSettings& causticSettings={},const BloomSettings& bloomSettings={false},const PreviewIllumination& illumination={}) {
        if((!mesh_&&parts_.empty())||(RoadModel::read(prefab.imported.get())&&roadPreviewScale_!=prefab.initialScale))setModel(prefab);
        collisionPreview_.update(prefab,allowCollisionChanges);
        updatePhysicsMesh(prefab);
        const bool pbr=lighting==LightingModel::CookTorranceGGX;
        if(pbr_!=pbr)materialTextures_.apply(floorMaterial_,floorSettings_,glm::vec3(1),pbr);
        pbr_=pbr;
        updateBounds(prefab);
        updateGroundTextureCoordinates(prefab);
        center_.y+=previewOffset().y;
        DrawCalls::Scope previewScope(DrawCalls::Stage::Preview,"Preview",prefab.name,prefab.modelName);
        State state;TransparentState restoreTransparency;
        std::optional<Shader::PreviewScope> lightingScope;
        if(!reusedLighting_)shader_->pollSurfaces();
        if(reusedLighting_)lightingScope.emplace(*shader_);
        resize(std::clamp(width,64,2048),std::clamp(height,64,2048));
        glDisable(GL_SCISSOR_TEST);glDisable(GL_BLEND);glDisable(GL_CULL_FACE);glCullFace(GL_BACK);glFrontFace(GL_CCW);glDisable(0x8DB9 /* FRAMEBUFFER_SRGB */);
        glEnable(GL_DEPTH_TEST);glDepthFunc(GL_LESS);glDepthMask(GL_TRUE);glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
        Camera camera;
        const float aspect=float(width_)/height_;
        const float distance=previewDistance(aspect,yaw,pitch,zoom);
        camera.position=referenceCenter_+glm::vec3(std::cos(pitch)*std::sin(yaw),std::sin(pitch),std::cos(pitch)*std::cos(yaw))*distance;
        camera.nearPlane=referenceRadius_*.01f;camera.farPlane=std::max(std::max(radius_,referenceRadius_)*60,distance+radius_*4);// 轨道上方向随俯仰旋转，穿越极点时不会翻转或锁定。
        const glm::vec3 orbitUp{-std::sin(pitch)*std::sin(yaw),std::cos(pitch),-std::sin(pitch)*std::cos(yaw)};
        const float extent=radius_*4;
        const auto studioMaterial=[](const MaterialSettings& m){return m.diamond||m.useJelly();};
        bool special=studioMaterial(prefab.material);
        for(std::size_t i=0;!special&&i<parts_.size();++i)
            special=studioMaterial(i<prefab.materialSlots.size()?prefab.materialSlots[i].material:parts_[i].material);
        const auto studio=pbr_&&special?illumination:PreviewIllumination{};
        const auto light=studio.light;
        for(auto* target:{&material_,&floorMaterial_}){
            target->set("lightDirection",-light);
            target->set("lightColor",studio.radiance);
        }
        const auto lightSpace=glm::orthoRH_NO(-extent,extent,-extent,extent,radius_*.01f,radius_*30)*
            glm::lookAtRH(center_+light*radius_*10.f,center_,std::abs(light.y)>.999f?glm::vec3{0,0,1}:glm::vec3{0,1,0});
        for(auto* material:{&material_,&floorMaterial_}) {material->set("exposureEV",exposureEV);material->set("environmentStrength",environmentStrength);material->set("lightingModel",static_cast<int>(lighting));material->set("lightSpaceMatrix",lightSpace);material->set("cameraPosition",camera.position);}
        material_.set("hasRayReflections",false);floorMaterial_.set("hasRayReflections",false);
        material_.set("hasCaustics",false);floorMaterial_.set("hasCaustics",false);
        if(!causticSettings.enabled)causticFailed_=false;
        if(!rayTracing){rayFailed_=false;if(reflections_)reflections_->resetHistory();}
        material_.set("hasSceneColor",false);floorMaterial_.set("hasSceneColor",false);
        const auto lights=prefab.imported?importedPunctualLights(*prefab.imported,glm::scale(glm::translate(glm::mat4(1),previewOffset()),prefab.initialScale)):std::vector<PunctualLightData>{};
        setPunctualLights(material_,lights);setPunctualLights(floorMaterial_,lights);
        materialTextures_.apply(material_,prefab.material,prefab.color,pbr_);
        const auto floorSize=groundSize();
        const auto floorModel=glm::scale(glm::translate(glm::mat4{1},glm::vec3{center_.x,referenceBottom_,center_.z}),glm::vec3{floorSize.x,1,floorSize.y});
        DrawStyle objectStyle;objectStyle.textureTiling=prefab.material.tiling;objectStyle.specularStrength=prefab.surface.x;objectStyle.shininess=prefab.surface.y;
        DrawStyle groundStyle{groundTiling(),.03f,8.f};
        const bool onlyCollision=showCollision&&collisionOnly;
        if(!wireframe&&!onlyCollision) {auto scope=shadow_.bind();
         drawModel(prefab,glm::mat4{1},"Shadow",objectStyle);
         glDisable(GL_CULL_FACE);glFrontFace(GL_CCW);
         if(showGround) {DrawCalls::Scope groundScope(std::nullopt,"Shadow","PreviewGround","Plane");graphics_.DrawMesh(floor_,floorMaterial_,floorModel,glm::mat4{1},"Shadow",groundStyle);}}
        gl::BindFramebuffer(gl::Framebuffer,framebuffer_);glViewport(0,0,width_,height_);
        const bool lodDebug=pbr_&&rayTracing&&rayParameters.radianceCascades&&rayParameters.probeLodDebug;
        const bool hdr=bloom_.begin(width_,height_,!wireframe&&!onlyCollision&&!lodDebug&&bloomSettings.enabled&&bloomSettings.strength>0);
        struct BloomGuard {BloomEffect& effect;~BloomGuard(){effect.cancel();}} bloomGuard{bloom_};
        material_.set("hdrOutput",hdr);floorMaterial_.set("hdrOutput",hdr);
        const auto background=hdr?BloomEffect::inverseDisplay({.16f,.18f,.21f}):glm::vec3(.16f,.18f,.21f);
        glClearColor(background.x,background.y,background.z,1);glClearDepth(1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glDisable(GL_CULL_FACE);glFrontFace(GL_CCW);shadow_.bindTexture(1);if(pbr_){
            if(studio.environment)studio.environment->bind();
            else{
                // The scene's sky filter modifies its IBL. Normal previews use the fixed studio map.
                if(!environment_)environment_=std::make_unique<EnvironmentLighting>(rayShaderPath_.parent_path()/"Environments"/"kiara_1_dawn.ibl");
                environment_->bind();
            }
        }
        const auto vp=camera.projection(aspect)*glm::lookAtRH(camera.position,referenceCenter_,orbitUp);
        if(rayTracing&&!wireframe&&!onlyCollision&&!rayFailed_) {
            try {
                if(!reflections_)reflections_=std::make_unique<RayReflections>(rayShaderPath_);
                std::vector<RayReflections::Entry> entries;
                const auto add=[&](const Mesh& mesh,const glm::mat4& matrix,const MaterialSettings& settings,glm::vec3 color,glm::vec2 surface){
                    if(pbr_&&settings.useJelly())return;
                    if(std::abs(glm::determinant(matrix))<0.0000001f)return;
                    const Texture* base=settings.images[0]?&materialTextures_.get(settings.images[0]):settings.texture.empty()?nullptr:&materialTextures_.get(settings.texture);
                    entries.push_back({&mesh,matrix,color,settings.metallic,settings.roughness,&settings,base,RayReflections::materialMaps(settings,materialTextures_),surface});
                };
                const auto model=glm::scale(glm::translate(glm::mat4{1},previewOffset()),prefab.initialScale);
                auto objectSettings=prefab.material;objectSettings.tiling=objectStyle.textureTiling;
                if(parts_.empty())add(*mesh_,model,objectSettings,prefab.color,prefab.surface);
                else for(std::size_t i=0;i<parts_.size();++i){
                    const auto& part=parts_[i];const auto* slot=i<prefab.materialSlots.size()?&prefab.materialSlots[i]:nullptr;
                    add(models_.Get(part.mesh),model*part.transform,slot?slot->material:part.material,(slot?slot->color:part.color)*prefab.color,slot?slot->surface:prefab.surface);
                }
                // Ray geometry needs the same floor UV tiling as the rasterized preview.
                auto floorSettings=floorSettings_;floorSettings.tiling=groundStyle.textureTiling;
                if(showGround)add(floor_,floorModel,floorSettings,glm::vec3(1),{groundStyle.specularStrength.value_or(.03f),groundStyle.shininess.value_or(8.f)});
                if(reflections_->render(entries,width_,height_,vp,camera.position,light,studio.radiance,[&]{
                    if(showGround)graphics_.DrawMesh(floor_,floorMaterial_,floorModel,vp,"RayInputs",groundStyle);
                    drawModel(prefab,vp,"RayInputs",objectStyle);
                },DrawCalls::Stage::Preview,lights,environmentStrength,!pbr_,0.f,rayParameters,
                    causticSettings.enabled&&!causticFailed_&&pbr_&&caustics_.ready()?std::clamp(causticSettings.strength,0.f,1.f):0.f,causticSettings.maxDistance)){
                    reflections_->bind(material_);reflections_->bind(floorMaterial_);
                    if(causticSettings.enabled&&!causticFailed_&&pbr_&&causticSettings.strength>0){
                        try{
                            caustics_.prepare(rayShaderPath_,entries,*reflections_,width_,height_,vp,light,studio.radiance,causticSettings);
                            caustics_.bind(material_);caustics_.bind(floorMaterial_);
                        }catch(const std::exception& e){causticFailed_=true;std::cerr<<"Preview glass caustics unavailable: "<<e.what()<<'\n';}
                    }
                }
            }catch(const std::exception& e){rayFailed_=true;material_.set("hasRayReflections",false);floorMaterial_.set("hasRayReflections",false);std::cerr<<"Preview ray reflections unavailable: "<<e.what()<<'\n';}
        }
        glPolygonMode(GL_FRONT_AND_BACK,wireframe?GL_LINE:GL_FILL);
        const std::string pass=wireframe?"Wireframe":"Lit";
        if(!onlyCollision) {
            glDisable(GL_CULL_FACE);glFrontFace(GL_CCW);
            const auto view=glm::lookAtRH(camera.position,referenceCenter_,orbitUp);
            if(!wireframe)collectTransparent(prefab,view,objectStyle);
            if(showGround)prepareFloor(!wireframe&&pbr_,rayTracing,-light,vp);
         if(showGround) {DrawCalls::Scope groundScope(std::nullopt,pass,"PreviewGround","Plane");graphics_.DrawMesh(floor_,floorMaterial_,floorModel,vp,pass,groundStyle);}
            drawModel(prefab,vp,pass,objectStyle);
            if(!wireframe&&pbr_) {
                const auto active=[](const MaterialSettings& m){return m.volumeScatter>0&&m.thickness>0&&!m.unlit&&m.metallic<1&&!m.transparent();};
                bool scatter=parts_.empty()?active(prefab.material):false;
                for(std::size_t i=0;i<parts_.size();++i)scatter|=active(i<prefab.materialSlots.size()?prefab.materialSlots[i].material:parts_[i].material);
                if(scatter)subsurface_.apply(width_,height_,camera.projection(aspect),exposureEV,hdr,[&]{drawModel(prefab,vp,"Scatter",objectStyle);});
            }
            if(!wireframe)drawTransparent(vp,rayTracing);
            material_.set("hasRayReflections",false);floorMaterial_.set("hasRayReflections",false);
        }
        if(hdr){LensFlareSettings flare;flare.enabled=false;bloom_.finish(bloomSettings,flare,glm::vec4(0),glm::vec3(0));}
        material_.set("hdrOutput",false);floorMaterial_.set("hdrOutput",false);
        if(showCollision)collisionPreview_.draw(vp*glm::translate(glm::mat4{1},previewOffset()));
        return color_;
    }
private:
    PrefabCollisionPreview collisionPreview_;
    std::size_t physicsRevision_=0;
    void updatePhysicsMesh(const Prefab& prefab) {
        if(physicsRevision_==collisionPreview_.revision())return;
        physicsRevision_=collisionPreview_.revision();
        // Imported soft bodies bind the authored surface without changing its topology.
        // Primitives use the FEM boundary surface, just like scene rendering.
        if(prefab.imported)return;
        if(const auto* soft=collisionPreview_.primitiveSoftBody()){
            auto vertices=soft->GetVertices();const auto& indices=soft->GetIndices();
            for(auto& vertex:vertices){vertex.position/=prefab.initialScale;vertex.normal=glm::normalize(vertex.normal*prefab.initialScale);}
            privateMesh_=std::make_unique<Mesh>(vertices,indices);++privateUploads_;
            mesh_=privateMesh_.get();
        }else if(privateMesh_&&!prefab.groundSlab){
            privateMesh_.reset();mesh_=&models_.Get(prefab.model);
        }else return;
        setBounds(measure(mesh_->vertices(),mesh_->indices().size()));
        groundUvScale_=glm::vec3(-1);
        if(reflections_)reflections_->resetHistory();
    }
    std::shared_ptr<AnimationPose> animationPose_;AnimatorSettings animationSettings_;
    SpecialSurfaceRenderer surfaces_;
    LocalCaustics localCaustics_;
    SubsurfaceEffect subsurface_;
    CausticEffect caustics_;
    BloomEffect bloom_;
    bool causticFailed_=false;
    ScatterThickness scatterThickness_;
    glm::vec3 roadPreviewScale_{0};
    std::vector<ImportedPart> parts_;
    ModelLibrary models_;
    void drawModel(const Prefab& prefab,const glm::mat4& vp,const std::string& pass,const DrawStyle& style) {
        DrawCalls::Scope passScope(std::nullopt,pass);
        const auto model=glm::scale(glm::translate(glm::mat4{1},previewOffset()),prefab.initialScale);
        if(parts_.empty()){if(pass=="RayInputs"&&pbr_&&prefab.material.useJelly())return;if(pass=="Scatter"&&(prefab.material.volumeScatter<=0||prefab.material.thickness<=0||prefab.material.unlit||prefab.material.metallic>=1||prefab.material.transparent(pbr_)))return;material_.set("thicknessScale",std::max({prefab.initialScale.x,prefab.initialScale.y,prefab.initialScale.z}));if(prefab.material.transparent(pbr_)&&(pass=="Lit"||pass=="Shadow"))return;materialTextures_.apply(material_,prefab.material,prefab.color,pbr_);if(pbr_&&(pass=="Lit"||pass=="Scatter")&&prefab.material.volumeScatter>0&&prefab.material.thickness>0&&!prefab.material.unlit&&prefab.material.metallic<1)captureScatterThickness(*mesh_,model,vp,style);graphics_.DrawMesh(*mesh_,material_,model,vp,pass,style);return;}
        for(std::size_t i=0;i<parts_.size();++i){const auto& part=parts_[i];const auto* slot=i<prefab.materialSlots.size()?&prefab.materialSlots[i]:nullptr;
            const auto& settings=slot?slot->material:part.material;auto drawStyle=style;drawStyle.textureTiling=settings.tiling;
            if(slot){drawStyle.specularStrength=slot->surface.x;drawStyle.shininess=slot->surface.y;}
            if(pass=="RayInputs"&&pbr_&&settings.useJelly())continue;
            if(pass=="Scatter"&&(settings.volumeScatter<=0||settings.thickness<=0||settings.unlit||settings.metallic>=1||settings.transparent(pbr_)))continue;
            material_.set("thicknessScale",std::max({glm::length(glm::vec3((model*part.transform)[0])),glm::length(glm::vec3((model*part.transform)[1])),glm::length(glm::vec3((model*part.transform)[2]))}));
            if(settings.transparent(pbr_)&&(pass=="Lit"||pass=="Shadow"))continue;materialTextures_.apply(material_,settings,(slot?slot->color:part.color)*prefab.color,pbr_);if(settings.doubleSided)glDisable(GL_CULL_FACE);else glEnable(GL_CULL_FACE);glFrontFace(glm::determinant(glm::mat3(model*part.transform))<0?GL_CW:GL_CCW);
            const std::string_view nodeName=prefab.imported&&part.node<prefab.imported->nodes.size()?std::string_view(prefab.imported->nodes[part.node].name):std::string_view(prefab.modelName);
            DrawCalls::Scope meshScope(std::nullopt,{},{},nodeName);
            const auto& mesh=models_.Get(part.mesh);if(pbr_&&(pass=="Lit"||pass=="Scatter")&&settings.volumeScatter>0&&settings.thickness>0&&!settings.unlit&&settings.metallic<1)captureScatterThickness(mesh,model*part.transform,vp,drawStyle);
            graphics_.DrawMesh(mesh,material_,model*part.transform,vp,pass,drawStyle);}
    }
    struct Layer {SceneMeshDraw draw;std::string_view node;float depth;};
    std::vector<Layer> transparent_;
    void collectTransparent(const Prefab& prefab,const glm::mat4& view,const DrawStyle& style){
        transparent_.clear();
        const auto model=glm::scale(glm::translate(glm::mat4{1},previewOffset()),prefab.initialScale);
        auto append=[&](const Mesh& mesh,const glm::mat4& matrix,const MaterialSettings& settings,
                        glm::vec3 color,DrawStyle drawStyle,std::string_view node,std::size_t index){
            if(!settings.transparent(pbr_))return;
            const auto center=view*matrix*glm::vec4(mesh.center(),1);
            SceneMeshDraw surface{nullptr,&mesh,matrix,&settings,color,drawStyle,prefab.modelName};
            surface.rayPart=index;
            transparent_.push_back({surface,node,-center.z});
        };
        if(parts_.empty())append(*mesh_,model,prefab.material,prefab.color,style,prefab.modelName,0);
        for(std::size_t i=0;i<parts_.size();++i){
            const auto& part=parts_[i];
            const auto* slot=i<prefab.materialSlots.size()?&prefab.materialSlots[i]:nullptr;
            const auto& settings=slot?slot->material:part.material;
            auto drawStyle=style;drawStyle.textureTiling=settings.tiling;
            if(slot){drawStyle.specularStrength=slot->surface.x;drawStyle.shininess=slot->surface.y;}
            const auto node=prefab.imported&&part.node<prefab.imported->nodes.size()?
                std::string_view(prefab.imported->nodes[part.node].name):std::string_view(prefab.modelName);
            append(models_.Get(part.mesh),model*part.transform,settings,
                   (slot?slot->color:part.color)*prefab.color,drawStyle,node,i);
        }
        std::stable_sort(transparent_.begin(),transparent_.end(),[](const auto& a,const auto& b){return a.depth>b.depth;});
    }
    void prepareFloor(bool enabled,bool rayTracing,glm::vec3 incoming,const glm::mat4& vp){
        localCaustics_.begin();
        int jelly=0;
        if(enabled)for(const auto& layer:transparent_){
            const auto& d=layer.draw;
            if(d.settings->useJelly()){
                if(!rayTracing)localCaustics_.jelly(d);
                else if(jelly<4){
                    const auto [lo,hi]=d.mesh->selectionBounds(d.matrix);
                    const auto i="["+std::to_string(jelly++)+"]";
                    floorMaterial_.set("jellyCenter"+i,(lo+hi)*.5f);
                    floorMaterial_.set("jellyHalf"+i,glm::max((hi-lo)*.5f,glm::vec3(.001f)));
                }
            }else if(surfaces_.diamondPlanes(d,true,rayTracing)){
                localCaustics_.diamond(d,incoming);
            }
        }
        floorMaterial_.set("jellyCount",jelly);
        floorMaterial_.set("diamondCount",0);
        localCaustics_.bind(floorMaterial_,rayShaderPath_,width_,height_,vp,incoming,0,referenceBottom_);
    }
    void drawTransparent(const glm::mat4& vp,bool rayTracing){
        TransparentState restore;
        surfaces_.beginTransparent();
        for(const auto& layer:transparent_){
            const auto& d=layer.draw;
            surfaces_.prepare(d,material_,materialTextures_,restore,vp,width_,height_,pbr_,rayTracing,[&]{
                captureScatterThickness(*d.mesh,d.matrix,vp,d.style);
            });
            if(d.settings->doubleSided)glDisable(GL_CULL_FACE);else glEnable(GL_CULL_FACE);
            glFrontFace(glm::determinant(glm::mat3(d.matrix))<0?GL_CW:GL_CCW);
            DrawCalls::Scope scope(std::nullopt,d.settings->alphaMode==2?"Transparent":"Transmission",{},layer.node);
            graphics_.DrawMesh(*d.mesh,material_,d.matrix,vp,"Lit",d.style);
        }
        material_.set("diamondCount",0);
        glDisable(GL_CULL_FACE);glFrontFace(GL_CCW);
    }
    void captureScatterThickness(const Mesh& mesh,const glm::mat4& model,const glm::mat4& vp,const DrawStyle& style) {
        glFrontFace(glm::determinant(glm::mat3(model))<0?GL_CW:GL_CCW);
        const float scale=std::max({glm::length(glm::vec3(model[0])),glm::length(glm::vec3(model[1])),glm::length(glm::vec3(model[2]))});
        scatterThickness_.capture(material_,width_,height_,vp,mesh.extent()*scale,[&]{graphics_.DrawMesh(mesh,material_,model,vp,"ScatterDepth",style);});
    }
    struct State {
        GLint draw=0,read=0,viewport[4]{},program=0,active=0,textures[32]{},cubes[32]{},samplers[32]{},array31=0,depthFunc=0,cullMode=GL_BACK,frontFace=GL_CCW,polygon[2]{};
        GLboolean seamless,depth,blend,cull,scissor,srgb,depthWrite,colorWrite[4];GLfloat clear[4];GLdouble clearDepth;
        State():seamless(glIsEnabled(0x884F)),depth(glIsEnabled(GL_DEPTH_TEST)),blend(glIsEnabled(GL_BLEND)),cull(glIsEnabled(GL_CULL_FACE)),scissor(glIsEnabled(GL_SCISSOR_TEST)),srgb(glIsEnabled(0x8DB9)) {
            glGetIntegerv(gl::FramebufferBinding,&draw);glGetIntegerv(0x8CAA,&read);glGetIntegerv(GL_VIEWPORT,viewport);
            glGetIntegerv(gl::CurrentProgram,&program);glGetIntegerv(0x84E0,&active);
            for(int i=0;i<32;++i){gl::ActiveTexture(gl::Texture0+i);glGetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);glGetIntegerv(0x8514,&cubes[i]);glGetIntegerv(0x8919,&samplers[i]);}
            gl::ActiveTexture(gl::Texture0+31);glGetIntegerv(0x8C1D,&array31);
            gl::ActiveTexture(active);glGetIntegerv(GL_DEPTH_FUNC,&depthFunc);glGetIntegerv(GL_POLYGON_MODE,polygon);
            glGetIntegerv(GL_CULL_FACE_MODE,&cullMode);glGetIntegerv(GL_FRONT_FACE,&frontFace);
            glGetBooleanv(GL_DEPTH_WRITEMASK,&depthWrite);glGetBooleanv(GL_COLOR_WRITEMASK,colorWrite);
            glGetFloatv(GL_COLOR_CLEAR_VALUE,clear);glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clearDepth);
        }
        ~State(){
            gl::BindFramebuffer(0x8CA9,draw);gl::BindFramebuffer(0x8CA8,read);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
            gl::UseProgram(program);for(int i=0;i<32;++i){gl::ActiveTexture(gl::Texture0+i);glBindTexture(GL_TEXTURE_2D,textures[i]);glBindTexture(0x8513,cubes[i]);gl::BindSampler(i,samplers[i]);}gl::ActiveTexture(gl::Texture0+31);glBindTexture(0x8C1A,array31);gl::ActiveTexture(active);
            restore(0x884F,seamless);restore(GL_DEPTH_TEST,depth);restore(GL_BLEND,blend);restore(GL_CULL_FACE,cull);restore(GL_SCISSOR_TEST,scissor);restore(0x8DB9,srgb);
            glCullFace(cullMode);glFrontFace(frontFace);glDepthFunc(depthFunc);glDepthMask(depthWrite);glColorMask(colorWrite[0],colorWrite[1],colorWrite[2],colorWrite[3]);
            glPolygonMode(GL_FRONT_AND_BACK,polygon[0]);glClearColor(clear[0],clear[1],clear[2],clear[3]);glClearDepth(clearDepth);
        }
        static void restore(GLenum flag,GLboolean on){if(on)glEnable(flag);else glDisable(flag);}
    };
    bool pbr_=true,rayFailed_=false;MaterialSettings floorSettings_;
    std::filesystem::path rayShaderPath_;std::unique_ptr<RayReflections> reflections_;
    MaterialTextures materialTextures_;
    bool reusedLighting_=false;
    std::shared_ptr<Shader> shader_;
    std::unique_ptr<EnvironmentLighting> environment_;
    Mesh floor_;ShadowMap shadow_;Material material_,floorMaterial_;Graphics graphics_;
    glm::vec3 previewOffset() const {return {0,referenceBottom_-bottom_,0};}
    glm::vec3 groundUvScale_{-1};
    float groundUvRepeat_=-1;
    void updateGroundTextureCoordinates(const Prefab& prefab) {
        if(!prefab.groundSlab||prefab.imported||!mesh_||(groundUvScale_==prefab.initialScale&&groundUvRepeat_==prefab.material.groundRepeatMeters))return;
        const auto source=mesh_->vertices();std::vector<Vertex> vertices(source.begin(),source.end());
        for(auto& vertex:vertices)vertex.texCoord=vertex.texCoord1=vertex.texCoord2=groundTextureCoordinate(vertex.position*prefab.initialScale,prefab.material.groundRepeatMeters);
        privateMesh_=std::make_unique<Mesh>(vertices,mesh_->indices());++privateUploads_;mesh_=privateMesh_.get();groundUvScale_=prefab.initialScale;groundUvRepeat_=prefab.material.groundRepeatMeters;
    }
    float referenceGroundSize() const {return std::max({referenceDimensions_.x,referenceDimensions_.z,referenceRadius_})*3;}
    glm::vec2 groundSize() const {
        const float margin=std::max(referenceRadius_*.5f,std::max(dimensions_.x,dimensions_.z)*.25f);
        return glm::max(glm::vec2(referenceGroundSize()),glm::vec2(dimensions_.x,dimensions_.z)+2.f*margin);
    }
    glm::vec2 groundTiling() const {return terrainPlaneTiling(groundSize());}
    float previewDistance(float aspect,float yaw,float pitch,float zoom) const {
        const glm::vec3 orbit{std::cos(pitch)*std::sin(yaw),std::sin(pitch),std::cos(pitch)*std::cos(yaw)};
        const glm::vec3 up{-std::sin(pitch)*std::sin(yaw),std::cos(pitch),-std::sin(pitch)*std::cos(yaw)};
        const glm::vec3 right{std::cos(yaw),0,-std::sin(yaw)};
        const float vertical=std::tan(glm::radians(30.f))*.85f,horizontal=vertical*aspect;
        float distance=referenceRadius_*3.3f/std::min(aspect,1.f);
        for(int corner=0;corner<8;++corner) {
            const auto offset=center_-referenceCenter_+dimensions_*.5f*glm::vec3(corner&1?1.f:-1.f,corner&2?1.f:-1.f,corner&4?1.f:-1.f);
            distance=std::max(distance,glm::dot(offset,orbit)+std::max(std::abs(glm::dot(offset,right))/horizontal,std::abs(glm::dot(offset,up))/vertical));
        }
        return distance*zoom;
    }
    void updateBounds(const Prefab& prefab) {
        dimensions_=(high_-low_)*prefab.initialScale;center_=(low_+high_)*.5f*prefab.initialScale;bottom_=low_.y*prefab.initialScale.y;
        radius_=std::max(glm::length(dimensions_)*.5f,.01f);
    }
    struct Bounds {
        glm::vec3 low{std::numeric_limits<float>::max()},high{-std::numeric_limits<float>::max()};
        std::size_t vertices=0,triangles=0;
    };
    static Bounds measure(std::span<const Vertex> vertices,std::size_t indices){
        Bounds b;
        b.vertices=vertices.size();b.triangles=(indices?indices:b.vertices)/3;
        for(const auto& v:vertices){b.low=glm::min(b.low,v.position);b.high=glm::max(b.high,v.position);}
        return b;
    }
    void setBounds(const Bounds& b){
        low_=b.low;high_=b.high;vertices_=b.vertices;triangles_=b.triangles;
    }
    using ModelKey=std::weak_ptr<const ModelData>;
    std::map<ModelKey,Bounds,std::owner_less<ModelKey>> bounds_;
    std::shared_ptr<const ModelData> source_;
    const Mesh* mesh_=nullptr; // Borrowed from models_ or privateMesh_.
    std::unique_ptr<Mesh> privateMesh_;
    std::uint64_t privateUploads_=0;
    glm::vec3 center_{0},dimensions_{1},low_{0},high_{1};float radius_=1,bottom_=0;
    glm::vec3 referenceCenter_{0},referenceDimensions_{1};float referenceRadius_=1,referenceBottom_=0;
    std::size_t vertices_=0,triangles_=0;
    GLuint framebuffer_=0,color_=0,depth_=0;int width_=0,height_=0;
    void releaseTarget(){if(framebuffer_)gl::DeleteFramebuffers(1,&framebuffer_);if(color_)glDeleteTextures(1,&color_);if(depth_)glDeleteTextures(1,&depth_);framebuffer_=color_=depth_=0;}
    void resize(int width,int height){
        if(width==width_ && height==height_ && framebuffer_)return;
        releaseTarget();width_=width;height_=height;gl::ActiveTexture(gl::Texture0);
        glGenTextures(1,&color_);glBindTexture(GL_TEXTURE_2D,color_);
        glTexImage2D(GL_TEXTURE_2D,0,gl::Rgba8,width,height,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,gl::ClampToEdge);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,gl::ClampToEdge);
        glGenTextures(1,&depth_);glBindTexture(GL_TEXTURE_2D,depth_);
        glTexImage2D(GL_TEXTURE_2D,0,gl::DepthComponent24,width,height,0,GL_DEPTH_COMPONENT,GL_FLOAT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        gl::GenFramebuffers(1,&framebuffer_);gl::BindFramebuffer(gl::Framebuffer,framebuffer_);
        gl::FramebufferTexture2D(gl::Framebuffer,0x8CE0,GL_TEXTURE_2D,color_,0);
        gl::FramebufferTexture2D(gl::Framebuffer,gl::DepthAttachment,GL_TEXTURE_2D,depth_,0);
        glDrawBuffer(0x8CE0);glReadBuffer(0x8CE0);
        if(gl::CheckFramebufferStatus(gl::Framebuffer)!=gl::FramebufferComplete){releaseTarget();throw std::runtime_error("Preview framebuffer is incomplete.");}
    }
};
} // namespace engine
