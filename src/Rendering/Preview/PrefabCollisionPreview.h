#pragma once
#include "Scene/Prefab.h"
#include "Physics/DebugTools/PhysicsDebugRenderer.h"
#include <optional>
namespace engine {
// Isolated, non-simulating scene: use the same type conversion as placed instances.
class PrefabCollisionPreview final {
public:
    void reset(){scene_.reset();object_=nullptr;requested_.reset();applied_.reset();jobs_.clear();error_.clear();pending_=false;}
    std::size_t revision() const{return revision_;}
    const SoftBody* primitiveSoftBody() const{return object_&&object_->softBody?object_->softBody.get():nullptr;}
    bool pending() const{return pending_;}
    const std::string& error() const{return error_;}
    void update(const Prefab& prefab,bool allowChanges=true) {
        const auto next=key(prefab);
        // Scaling does not change the cooked collision source. Apply it while the
        // slider is active, and retain the latest scale for any pending cook.
        if(!hasSoft(next)&&requested_&&sameGeometry(*requested_,next)&&requested_->scale!=next.scale) {
            requested_->scale=next.scale;snapshot_.initialScale=next.scale;
        }
        if(!hasSoft(next)&&object_&&applied_&&sameGeometry(*applied_,next)&&applied_->scale!=next.scale) {
            try {
                auto transform=object_->transform();transform.scale=next.scale;
                if(prefab.groundSlab)transform.scale.y=1;
                object_->setTransform(transform);applied_->scale=next.scale;error_.clear();
            }catch(const std::exception& e){error_=e.what();}
        }
        if(allowChanges&&(!requested_||!(*requested_==next))) {
            requested_=next;snapshot_=prefab;jobs_.clear();error_.clear();pending_=true;
            if(applied_&&applied_->model!=next.model){scene_.reset();object_=nullptr;}
            try {
                if(prefab.imported&&!prefab.imported->parts.empty()) {
                    for(std::size_t i=0;i<prefab.nodePhysics.size();++i)request(prefab,static_cast<int>(i),prefab.nodePhysics[i].collision);
                } else request(prefab,-1,prefab.physics.collision);
            }catch(const std::exception& e){error_=e.what();pending_=false;}
        }
        if(pending_ && std::all_of(jobs_.begin(),jobs_.end(),ConvexDecomposition::ready)) {
            try {
                for(const auto& job:jobs_)job.get();
                // Release the previous actors before changing the isolated world's backend.
                scene_.reset();object_=nullptr;
                const bool gpu=hasSoft(*requested_);
                if(!world_||(gpu&&!world_->UsesGpu()))world_=std::make_unique<PhysicsWorld>(gpu);
                auto replacement=std::make_unique<PreviewScene>(*world_);
                auto& root=replacement->addObject(std::make_unique<Object>(snapshot_.instantiate(*world_,glm::vec3(0),glm::vec3(1))));
                if(!snapshot_.deformableSurface)snapshot_.applyPhysics(*replacement,root);
                object_=&root;scene_=std::move(replacement);applied_=requested_;++revision_;
            }catch(const std::exception& e){error_=e.what();}
            pending_=false;
        }
    }
    void draw(const glm::mat4& viewProjection) {
        if(!scene_)return;
        renderer_.Draw(*world_,viewProjection);
        for(const auto& object:scene_->objects())object->forEachSoftBody([&](SoftBody& body){body.Sync();renderer_.DrawSoft(body.GetMesh(),viewProjection,body.IsStatic());});
    }
    std::optional<std::size_t> triangles() const {
        if(!object_||pending_||!error_.empty())return std::nullopt;
        std::size_t total=0;
        world_->ForEachCollisionShape([&](const physx::PxGeometry& g,const physx::PxTransform&,bool) {
            using namespace physx;
            if(g.getType()==PxGeometryType::eBOX)total+=12;
            else if(g.getType()==PxGeometryType::eTRIANGLEMESH)total+=static_cast<const PxTriangleMeshGeometry&>(g).triangleMesh->getNbTriangles();
            else if(g.getType()==PxGeometryType::eCONVEXMESH) {
                const auto* mesh=static_cast<const PxConvexMeshGeometry&>(g).convexMesh;
                for(PxU32 i=0;i<mesh->getNbPolygons();++i){PxHullPolygon p;if(mesh->getPolygonData(i,p)&&p.mNbVerts>=3)total+=p.mNbVerts-2;}
            }
        });
        for(const auto& object:scene_->objects())object->forEachSoftBody([&](SoftBody& body){total+=body.GetIndices().size()/3;});
        return total;
    }
private:
    class PreviewScene final:public Scene {
    public:
        explicit PreviewScene(PhysicsWorld& world):world_(world){}
        PhysicsWorld* editorPhysicsWorld() noexcept override{return &world_;}
        void render(float,int,int) override{}
    private: PhysicsWorld& world_;
    };
    struct Key {
        std::string model;BodyShape shape;bool ground,isStatic;int vertices;
        CollisionSettings settings;
        glm::vec3 scale;
        std::vector<CollisionSettings> nodes;std::vector<bool> statics;
        bool soft=false;std::vector<bool> softNodes;
        bool operator==(const Key&) const=default;
    };
    static Key key(const Prefab& prefab) {
        Key result{prefab.modelName,prefab.collision,prefab.groundSlab,prefab.isStatic,prefab.maxVertices,prefab.physics.collision,prefab.initialScale,{},{}};
        result.soft=prefab.physics.soft;
        for(const auto& node:prefab.nodePhysics){result.softNodes.push_back(node.soft);result.nodes.push_back(node.collision);result.statics.push_back(node.isStatic);}
        return result;
    }
    static bool hasSoft(const Key& key){return key.soft||std::any_of(key.softNodes.begin(),key.softNodes.end(),[](bool soft){return soft;});}
    static bool sameGeometry(Key a,const Key& b) {a.scale=b.scale;return a==b;}
    void request(const Prefab& prefab,int node,CollisionSettings settings) {
        if(settings.mode!=CollisionMode::Decomposition)return;
        std::vector<glm::vec3> points;std::vector<std::uint32_t> indices;prefab.collisionInput(node,points,indices);
        if(node<0)settings.maxVertices=prefab.maxVertices;
        jobs_.push_back(ConvexDecomposition::request(points,indices,settings));
    }
    std::unique_ptr<PhysicsWorld> world_;
    std::unique_ptr<PreviewScene> scene_;
    Object* object_=nullptr;
    std::size_t revision_=0;
    PhysicsDebugRenderer renderer_;
    Prefab snapshot_;
    std::optional<Key> requested_,applied_;
    std::vector<ConvexDecomposition::Job> jobs_;
    std::string error_;
    bool pending_=false;
};
}
