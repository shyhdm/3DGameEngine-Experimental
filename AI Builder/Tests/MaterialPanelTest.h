#include "Imgui/MaterialEditor.h"
#include "Editor/SceneArchiveCodec.h"
#include <set>
#include <iostream>
using namespace engine;

static std::set<std::string> fields;
static void check(bool ok,const std::string& what){
    if(!ok)throw std::runtime_error(what);
}
static void panel(MaterialSettings m,const char* expected,const char* present,const char* absent,
                  const ImportedPart* original=nullptr,bool pbr=true){
    auto before=m;
    glm::vec3 color(1);glm::vec2 surface(.25f,32.f);
    fields.clear();
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({720,1500});
    ImGui::Begin("Material");
    MaterialEditor::draw(m,color,surface,pbr,original,true);
    ImGui::End();ImGui::Render();
    check(m==before,"unexpected edit "+m.id);
    check(fields.contains("Shader")&&!fields.contains("高级材质"),m.id+" header");
    check(fields.contains(present)&&!fields.contains(absent),m.id+" expected "+present+" without "+absent);
    if(expected)check(MaterialShading::resolve(m,pbr,false,nullptr).name()==std::string(expected),m.id+" shader");
}
int main(){
    Prefab::load("Assets/Scripts/Config/Prefabs.lua","Assets");
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();io.IniFilename=nullptr;io.DisplaySize={800,1600};
    unsigned char* pixels;int w,h;io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    EditorCode::configure=[](void*,EditorField* f){if(*f->label)fields.insert(f->label);};
    for(const auto& preset:MaterialLibrary::all()){
        const auto& m=preset.settings;
        panel(m,nullptr,"颜色","高级材质");
        panel(m,m.unlit?"Unlit":"Blinn-Phong",m.unlit?"颜色":"高光指数","金属度",nullptr,false);
    }
    auto get=[](const char* id){auto* p=MaterialLibrary::find(id);check(p!=nullptr,id);return p->settings;};
    panel(get("material.standard"),"PBR","金属度","清漆强度");
    auto coat=get("material.paint.red.coated");
    panel(coat,"Clearcoat","清漆强度","绒光颜色");
    coat.clearcoat=0;panel(coat,nullptr,"清漆强度","色散");
    panel(get("material.fabric.velvet"),"Sheen","绒光颜色","清漆强度");
    panel(get("material.volume.jade"),"Volume","体积散射","各向异性");
    panel(get("material.metal.iridescent"),"Iridescence","虹彩强度","体积散射");
    panel(get("material.metal.brushedgold"),"Anisotropy","各向异性","虹彩强度");
    panel(get("material.translucent.leaf"),"Diffuse Transmission","漫透射","透射强度");
    panel(get("material.reflective.retro"),"Retroreflection","回归反射","漫透射");
    auto glass=get("material.glass.dispersive");
    panel(glass,"Glass","透射强度","绒光颜色");
    check(!MaterialLibrary::find("material.diamond"),"diamond leaked into shared library");
    check(!Prefab::localMaterial("Cube")&&!Prefab::localMaterial("Models/Other.obj"),"unrelated model has diamond");
    const auto* large=Prefab::localMaterial("Models/BrilliantDiamond.obj");
    const auto* smallDiamond=Prefab::localMaterial("Models/LowPolyDiamond.obj");
    check(large&&smallDiamond&&large->material==smallDiamond->material,"missing shared local definition");
    auto diamond=large->material;
    auto draft=*large;
    draft.material.ior=2.1f;
    Prefab::save(draft);
    check(Prefab::find(draft.name)->material.ior==2.1f&&Prefab::find(draft.name)->material.diamond,"local save failed");
    check(Prefab::find(smallDiamond->name)->material==diamond,"editing large modified smallDiamond");
    panel(diamond,"Diamond","色散","金属度");
    check(diamond.diamond&&!glass.diamond&&!diamond.renderEquivalent(glass),"independent shader selection");
    auto same=diamond;same.diamond=false;
    check(same.renderEquivalent(glass),"diamond optical parameters must match dispersive glass");
    for(auto label:{"Models/BrilliantDiamond.obj","Models/LowPolyDiamond.obj"}){
        MeshRenderer mesh;mesh.modelLabel=label;mesh.material=glass;
        auto saved=SceneArchiveCodec{}.encode(mesh);
        check(!SceneArchiveCodec{}.decode<MeshRenderer>(saved).material.diamond,"explicit glass must stay glass");
        saved.at("material").at("value").erase("diamond");
        const auto migrated=SceneArchiveCodec{}.decode<MeshRenderer>(saved);
        check(migrated.material==diamond,"legacy diamond migration");
        auto updated=SceneArchiveCodec{}.encode(migrated);
        check(SceneArchiveCodec{}.decode<MeshRenderer>(updated).material==diamond,"diamond archive");
        saved["modelLabel"]="Models/Other.obj";
        check(SceneArchiveCodec{}.decode<MeshRenderer>(saved).material==glass,"unrelated legacy glass");
        auto& resource=saved.at("material").at("value");
        resource["ior"]=2.417f;resource["dispersion"]=.4f;
        auto tables=nlohmann::json::object();
        tables["materials"]["1"]=resource;
        saved["material"]={{"materialRef",1}};
        SceneArchiveCodec reader(nullptr,{},&tables);
        check(!reader.decode<MeshRenderer>(saved).material.diamond,"shared resource stays glass");
        saved["modelLabel"]=label;
        const auto custom=reader.decode<MeshRenderer>(saved).material;
        check(custom.diamond&&custom.ior==2.417f&&custom.dispersion==.4f,"preserve museum optics");
        saved["modelLabel"]="Models/Other.obj";
        check(!reader.decode<MeshRenderer>(saved).material.diamond,"migration cannot mutate shared glass");
    }
    ImportedPart slot;slot.material=glass;slot.material.id="embedded";slot.material.jelly=true;
    panel(slot.material,"Jelly","厚度","色散",&slot);
    panel(get("material.standard"),"PBR","金属度","厚度",&slot);
    slot.material.jelly=false;slot.material.sheenColor=glm::vec3(.5f);
    panel(slot.material,"Glass","绒光颜色","清漆强度",&slot);
    slot.variants.push_back({"Variant",coat,glm::vec3(1)});
    slot.variants.back().material.id="variant";slot.variants.back().material.clearcoat=1;
    coat.id="variant";panel(coat,nullptr,"清漆强度","厚度",&slot);
    ImGui::DestroyContext();
    std::cout<<"PASS "<<MaterialLibrary::all().size()<<" presets, classic/PBR, diamond, imported slots and variants"<<std::endl;
}
