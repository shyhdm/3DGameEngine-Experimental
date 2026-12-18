#include "Rendering/Models/StaticModelBatches.h"
#include "Rendering/SceneInstanceBatches.h"
#include <iostream>
#include <random>
using namespace engine;
namespace engine {
class SceneInstanceBatchPlanTest {
    static void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
    using Groups=std::vector<std::vector<std::size_t>>;
    static Groups actual(SceneInstanceBatches& batch,const std::vector<SceneMeshDraw>& draws){auto& plan=batch.instancePlan(draws,false,false);Groups result;for(const auto& group:plan.groups)result.push_back(group.members);return result;}
    // Reference is the original ordered packing rule, independent of cached group predicates.
    static Groups reference(const std::vector<SceneMeshDraw>& draws){Groups groups;std::vector<std::size_t> owner;std::unordered_map<const Mesh*,std::vector<std::size_t>> candidates;
        for(std::size_t i=0;i<draws.size();++i){auto found=groups.size();if(draws[i].canInstance){auto& options=candidates[draws[i].mesh];for(auto group:options){if(!SceneInstanceBatches::compatible(draws[i],draws[groups[group].front()]))continue;bool safe=true;
            if(i-groups[group].front()!=groups[group].size())for(auto j=groups[group].front()+1;j<i;++j){if(owner[j]<=group||SceneInstanceBatches::compatible(draws[i],draws[j]))continue;if(SceneInstanceBatches::overlaps(draws[i].mesh->worldBounds(draws[i].matrix),draws[j].mesh->worldBounds(draws[j].matrix))){safe=false;break;}}
            if(safe){found=group;break;}}
            if(found==groups.size())options.push_back(found);
        }else candidates.clear();owner.push_back(found);if(found==groups.size())groups.emplace_back();groups[found].push_back(i);}return groups;
    }
public:
    static void run(){
        {
            MaterialSettings base,other;
            base.diamond=other.diamond=true;
            SceneMeshDraw a,b;a.settings=&base;b.settings=&other;
            b.color={.4f,.3f,1.f};
            check(!SceneInstanceBatches::sameInstanceState(a,b),"Uniform draws must retain tint");
            a.layout=b.layout=InstanceLayout::Diamond;
            check(SceneInstanceBatches::sameInstanceState(a,b),"Diamond tint batching failed");
            b.color=a.color;
            other.roughness=.05f;other.ior=1.61f;other.dispersion=1.7f;other.thickness=.61f;
            other.attenuationColor={1,.2f,.8f};other.attenuationDistance=7;
            check(SceneInstanceBatches::sameInstanceState(a,b)&&!base.renderEquivalent(other),"Instance optics changed uniform equality");
            other.doubleSided=!base.doubleSided;
            check(!SceneInstanceBatches::sameInstanceState(a,b),"Mixed culling modes");
            other=base;other.texture="different.png";
            check(!SceneInstanceBatches::sameInstanceState(a,b),"Mixed textures");
            other=base;b.matrix[0].x=-1;
            check(!SceneInstanceBatches::sameInstanceState(a,b),"Mixed winding");
        }
        {
            StaticModelBatches batches;
            Object prop("compact");
            prop.meshRenderer=std::make_unique<MeshRenderer>();
            auto model=std::make_shared<ModelData>(),triangle=std::make_shared<ModelData>();
            triangle->vertices.resize(3);
            triangle->vertices[0].position={0,0,0};
            triangle->vertices[1].position={1,0,0};
            triangle->vertices[2].position={0,1,0};
            for(float x:{0.f,4.f}){
                ImportedPart part;part.mesh=triangle;part.transform=glm::translate(glm::mat4(1),glm::vec3(x,0,0));
                model->parts.push_back(part);
            }
            prop.meshRenderer->importedModel=model;
            auto& slots=prop.meshRenderer->materialSlots;slots.resize(2);
            const auto& groups=*batches.get(prop);
            check(groups.size()==1&&groups[0].mesh->indices.size()==6,"Compact prop did not merge across cells");
            slots[1].material.roughness=.8f;
            check(batches.get(prop)->size()==2,"Different materials were merged");
            slots[1]=slots[0];slots[0].material.alphaMode=slots[1].material.alphaMode=1;
            check(batches.get(prop)->size()==2,"Masked parts were merged");
            slots[0].material.alphaMode=slots[1].material.alphaMode=0;
            auto transform=prop.transform();transform.scale=glm::vec3(10);prop.setTransform(transform);
            check(batches.get(prop)->size()==2,"Large model lost spatial culling");
            transform.scale=glm::vec3(1);prop.setTransform(transform);
            check(batches.get(prop)->size()==1,"Stale groups after scale edit");
        }
        Mesh mesh,other;mesh.updateProceduralBounds(glm::vec3(-.5f),glm::vec3(.5f));other.updateProceduralBounds(glm::vec3(-.8f),glm::vec3(.8f));
        std::vector<std::unique_ptr<Object>> objects;std::vector<MaterialSettings> materials(1000);std::vector<SceneMeshDraw> draws;
        for(int i=0;i<1000;++i){objects.push_back(std::make_unique<Object>("Cube"));SceneMeshDraw draw;draw.object=objects.back().get();draw.mesh=&mesh;draw.settings=&materials[i];draw.color=glm::vec3(i%2?.3f:.7f);draw.canInstance=true;draw.matrix=glm::translate(glm::mat4(1),glm::vec3(i*2.f,0,0));draws.push_back(draw);}
        {
            SceneInstanceBatches surfaces;
            auto instances=draws;
            auto settings=materials;
            for(int i=0;i<1000;++i){
                auto& d=instances[i];d.settings=&settings[i];d.layout=InstanceLayout::Surface;
                settings[i].roughness=float(i)/1000;settings[i].metallic=1-settings[i].roughness;
                settings[i].emissiveStrength=float(i%8);
                d.style.specularStrength=.25f;d.style.shininess=float(i+1);
            }
            surfaces.beginFrame();
            check(actual(surfaces,instances).size()==1,"Common surface parameters split one mesh");
            auto& d=instances[22];const auto data=packInstanceMaterial(d.layout,*d.settings,d.color,d.style,1,73);
            check(data.base==glm::vec4(d.color,settings[22].roughness)&&data.factors==glm::vec4(settings[22].metallic,.25f,23.f,73.f),"Incorrect instance payload");
            SceneInstanceBatches::resetInstanceBatchStats();
            settings[22].metallic=.51f;d.color={1,.2f,.3f};d.style.shininess=5.f;
            surfaces.beginFrame();
            check(actual(surfaces,instances).size()==1&&SceneInstanceBatches::instanceBatchStats().planBuilds==0,"Scalar edits rebuilt the batch");
            settings[22].texture="other.png";surfaces.beginFrame();
            check(actual(surfaces,instances).size()==2,"Texture edit failed to split");
            settings[22].texture.clear();surfaces.beginFrame();
            check(actual(surfaces,instances).size()==1,"Restored texture failed to rejoin");
            d.layout=InstanceLayout::Uniform;surfaces.beginFrame();
            check(actual(surfaces,instances).size()==2,"Uniform fallback joined an incompatible group");
        }
        const auto expected=reference(draws);SceneInstanceBatches::resetInstanceBatchStats();SceneInstanceBatches batch;check(actual(batch,draws)==expected,"Large alternating-material plan differs from reference");auto stats=SceneInstanceBatches::instanceBatchStats();check(stats.compatibilityChecks<4000,"Compatibility checks are still quadratic");
        SceneInstanceBatches::resetInstanceBatchStats();for(int i=0;i<60;++i)check(actual(batch,draws)==expected,"Cached camera-only plan changed");check(SceneInstanceBatches::instanceBatchStats().orderTests==0,"Unchanged geometry repeated overlap tests");
        std::mt19937 rng(7341);draws.resize(32);
        for(int frame=0;frame<180;++frame){batch.beginFrame();for(std::size_t i=0;i<draws.size();++i){auto& draw=draws[i];draw.matrix=glm::translate(glm::mat4(1),glm::vec3(float(int(rng()%12)-6)*.6f,float(rng()%3)*.5f,float(int(rng()%12)-6)*.6f));draw.canInstance=i%11!=0;draw.color=glm::vec3(i%3*.2f);draw.mesh=i%5?&mesh:&other;if(i%7==0)draw.matrix[0]*=-1.f;}
            if(frame%9==0)materials[5].roughness=frame%18?.2f:.7f;
            check(actual(batch,draws)==reference(draws),"Moved overlap/material/mirror plan differs from original order rule");check(actual(batch,draws)==reference(draws),"Stable cached plan differs from original rule");
        }
        std::vector<SceneMeshDraw> crossing(draws.begin(),draws.begin()+3);for(auto& d:crossing){d.mesh=&mesh;d.canInstance=true;d.matrix=glm::mat4(1);d.color=glm::vec3(.7f);}crossing[1].color=glm::vec3(.2f);
        check(actual(batch,crossing)==reference(crossing),"Initial overlap reordered incorrectly");crossing[1].matrix[3].x=4;check(actual(batch,crossing)==reference(crossing),"Moving obstruction away failed to merge");crossing[1].matrix[3].x=0;check(actual(batch,crossing)==reference(crossing),"Returning obstruction used stale cached order");
        crossing[1].mesh=&other;crossing[1].matrix[3].x=4;check(actual(batch,crossing)==reference(crossing),"Separated geometry baseline failed");other.updateProceduralBounds(glm::vec3(-5),glm::vec3(5));check(actual(batch,crossing)==reference(crossing),"Mesh bounds change reused stale overlap result");other.updateProceduralBounds(glm::vec3(-.8f),glm::vec3(.8f));check(actual(batch,crossing)==reference(crossing),"Restored mesh bounds did not merge correctly");
        std::cout<<"PASS CPU-only instance-plan regression: 1000 alternating objects, zero unchanged overlap tests, randomized motion/material/winding, and crossing back into cached plans\n";
    }
};
}
int main()try{SceneInstanceBatchPlanTest::run();}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
