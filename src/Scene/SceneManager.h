#pragma once
#include "Scene/Scene.h"
#include "Rendering/OpenGL.h"
#include <array>
#include <algorithm>
#include <vector>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace engine {
namespace detail {
class SceneGpuTimer {
public:
    ~SceneGpuTimer() { if (initialized_) remove_(8, queries_.data()); }
    SceneGpuTimer() = default;
    SceneGpuTimer(const SceneGpuTimer&) = delete;
    SceneGpuTimer& operator=(const SceneGpuTimer&) = delete;
    double Milliseconds() const { return milliseconds_; }
    bool HasResult() const { return hasResult_; }
    double FreshMilliseconds() const { return freshSample_ ? lastMilliseconds_ : -1.0; }
    void Begin() {
        freshSample_=false;
        if (!supported_) return;
        if (!initialized_) {
            generate_ = reinterpret_cast<decltype(generate_)>(glfwGetProcAddress("glGenQueries"));
            remove_ = reinterpret_cast<decltype(remove_)>(glfwGetProcAddress("glDeleteQueries"));
            counter_ = reinterpret_cast<decltype(counter_)>(glfwGetProcAddress("glQueryCounter"));
            available_ = reinterpret_cast<decltype(available_)>(glfwGetProcAddress("glGetQueryObjectiv"));
            result_ = reinterpret_cast<decltype(result_)>(glfwGetProcAddress("glGetQueryObjectui64v"));
            if (!generate_ || !remove_ || !counter_ || !available_ || !result_) { supported_=false; return; }
            generate_(8, queries_.data()); initialized_ = true;
        }
        while (pending_) {
            GLint ready = 0; available_(queries_[read_ * 2 + 1], 0x8867, &ready);
            if (!ready)break;
            unsigned long long start = 0, end = 0;
            result_(queries_[read_ * 2], 0x8866, &start);
            result_(queries_[read_ * 2 + 1], 0x8866, &end);
            const double sample = double(end - start) / 1000000.0;
            lastMilliseconds_=sample;freshSample_=true;
            milliseconds_ = hasResult_ ? milliseconds_ * .9 + sample * .1 : sample;
            hasResult_ = true; read_ = (read_ + 1) % 4; --pending_;
        }
        measuring_ = pending_ < 4;
        if (measuring_)counter_(queries_[write_ * 2], 0x8E28);
    }
    void End() {
        if (!measuring_)return;
        counter_(queries_[write_ * 2 + 1], 0x8E28);
        write_ = (write_ + 1) % 4; ++pending_; measuring_ = false;
    }
private:
    std::array<GLuint, 8> queries_{};
    unsigned read_ = 0, write_ = 0, pending_ = 0;
    bool supported_ = true;
    bool initialized_ = false, measuring_ = false, hasResult_ = false;
    double milliseconds_ = 0, lastMilliseconds_ = 0;
    bool freshSample_=false;
    void(APIENTRY* generate_)(GLsizei, GLuint*) = nullptr;
    void(APIENTRY* remove_)(GLsizei, const GLuint*) = nullptr;
    void(APIENTRY* counter_)(GLuint, GLenum) = nullptr;
    void(APIENTRY* available_)(GLuint, GLenum, GLint*) = nullptr;
    void(APIENTRY* result_)(GLuint, GLenum, unsigned long long*) = nullptr;
};

} // namespace detail

// Owns scenes; use on the window thread while its GL context is current.
class SceneManager final {
public:
    SceneManager() = default;
    const std::shared_ptr<SceneRenderResources>& renderResources() const noexcept { return renderResources_; }
    ~SceneManager() { busy_=true; deactivate(); scenes_.clear(); }
    SceneManager(const SceneManager&) = delete;
    SceneManager& operator=(const SceneManager&) = delete;

    template<class T,class... Args>
    T& emplace(const std::string& name,Args&&... args) {
        static_assert(std::is_base_of_v<Scene,T>);
        requireIdle();
        if (name.empty()) throw std::invalid_argument("Scene name must not be empty.");
        if (scenes_.contains(name)||factories_.contains(name)) throw std::invalid_argument("Scene already registered: "+name);
        auto scene=std::make_unique<T>(std::forward<Args>(args)...);
        scene->setRenderResources(renderResources_);
        auto& result=*scene;
        scenes_.emplace(name,std::move(scene));
        return result;
    }
    void registerScene(const std::string& name,std::function<std::unique_ptr<Scene>()> factory) {
        requireIdle();
        if(name.empty()||!factory)throw std::invalid_argument("Scene name and factory are required.");
        if(scenes_.contains(name)||factories_.contains(name))throw std::invalid_argument("Scene already registered: "+name);
        factories_.emplace(name,std::move(factory));
    }
    [[nodiscard]] std::vector<std::string> names() const {
        std::vector<std::string> result;result.reserve(scenes_.size()+factories_.size());
        for(const auto& [name,scene]:scenes_)if(!factories_.contains(name))result.push_back(name);
        for(const auto& [name,factory]:factories_)result.push_back(name);
        std::sort(result.begin(),result.end());return result;
    }
    [[nodiscard]] Scene* find(const std::string& name) const noexcept {
        const auto it=scenes_.find(name);
        return it==scenes_.end()?nullptr:it->second.get();
    }
    [[nodiscard]] Scene* current() const noexcept { return current_; }
    [[nodiscard]] int currentIndex() const noexcept {
        if(!current_)return -1;
        auto index=std::distance(factories_.begin(),factories_.lower_bound(currentName_));
        for(auto it=scenes_.begin();it!=scenes_.lower_bound(currentName_);++it)
            if(!factories_.contains(it->first))++index;
        return static_cast<int>(index);
    }
    [[nodiscard]] double renderGpuMilliseconds() const noexcept {
        return renderTimer_ && renderTimer_->HasResult()?renderTimer_->Milliseconds():-1;
    }
    [[nodiscard]] double freshRenderGpuMilliseconds() const noexcept {
        return current_ && renderTimer_ ? renderTimer_->FreshMilliseconds() : -1.0;
    }
    [[nodiscard]] double drawMilliseconds() const noexcept { return drawMilliseconds_; }
    [[nodiscard]] double updateMilliseconds() const noexcept { return updateMilliseconds_; }
    [[nodiscard]] const std::string& currentName() const noexcept { return currentName_; }

    [[nodiscard]] std::uint64_t activationRevision() const noexcept {return activationRevision_;}

    // Last request wins. Apply at the next frame boundary, never inside a callback.
    void requestSwitch(const std::string& name,bool reload=false) {
        if (!scenes_.contains(name)&&!factories_.contains(name)) throw std::out_of_range("Unknown scene: "+name);
        pending_=name;pendingReload_=reload;
    }
    void frame(float deltaTime,float time,int width,int height,
               const std::function<void(Scene&,float)>& beforeUpdate={}) {
        requireIdle();
        drawMilliseconds_=0;
        updateMilliseconds_=0;
        if (width<=0 || height<=0) return;
        struct Guard {
            bool& busy;
            explicit Guard(bool& value):busy(value) { busy=true; }
            ~Guard() { busy=false; }
        } guard(busy_);
        if (!pending_.empty()) {
            std::string next=std::exchange(pending_,{});
            const bool reload=std::exchange(pendingReload_,false);
            if (next!=currentName_||reload) {
                const auto previousName=currentName_;
                if(current_)current_->releaseRenderSceneResources();
                deactivate();
                if(factories_.contains(previousName)){glFinish();gl::UseProgram(0);scenes_.erase(previousName);}
                Scene* scene=realize(next);
                try { scene->onEnter(); }
                catch (...) { scene->releaseRenderSceneResources();scene->onExit();if(factories_.contains(next)){glFinish();gl::UseProgram(0);scenes_.erase(next);}throw; }
                current_=scene;
                currentName_=std::move(next);++activationRevision_;
            }
        }
        if (current_) {
            if (beforeUpdate) beforeUpdate(*current_,deltaTime);
            const auto updateBegin=std::chrono::steady_clock::now();
            current_->updateAnimations(deltaTime);current_->update(deltaTime);
            updateMilliseconds_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-updateBegin).count();
            if(!renderTimer_) renderTimer_=std::make_unique<detail::SceneGpuTimer>();
            renderTimer_->Begin();
            const auto drawBegin=std::chrono::steady_clock::now();
            try { current_->render(time,width,height); }
            catch(...) { renderTimer_->End(); throw; }
            renderTimer_->End();
            drawMilliseconds_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-drawBegin).count();
        }
    }
    void remove(const std::string& name) {
        requireIdle();
        if (name==currentName_ || name==pending_)
            throw std::logic_error("Cannot remove an active or pending scene.");
        const auto instances=scenes_.erase(name);
        const auto factories=factories_.erase(name);
        if(!instances&&!factories)throw std::out_of_range("Unknown scene: "+name);
    }
    void clear() {
        requireIdle();
        // Reject structural changes from onExit as well.
        busy_=true;
        deactivate();
        pending_.clear();pendingReload_=false;
        factories_.clear();scenes_.clear();
        renderResources_=std::make_shared<SceneRenderResources>();
        busy_=false;
    }
private:
    std::shared_ptr<SceneRenderResources> renderResources_=std::make_shared<SceneRenderResources>();
    std::map<std::string,std::unique_ptr<Scene>> scenes_;
    std::map<std::string,std::function<std::unique_ptr<Scene>()>> factories_;
    Scene* realize(const std::string& name) {
        if(auto* scene=find(name))return scene;
        auto factory=factories_.find(name);
        if(factory==factories_.end())throw std::out_of_range("Unknown scene: "+name);
        auto scene=factory->second();
        if(!scene)throw std::runtime_error("Scene factory returned no scene: "+name);
        scene->setRenderResources(renderResources_);
        auto* result=scene.get();scenes_.emplace(name,std::move(scene));return result;
    }
    Scene* current_=nullptr;
    std::string currentName_,pending_;
    bool busy_=false,pendingReload_=false;
    std::uint64_t activationRevision_=0;
    std::unique_ptr<detail::SceneGpuTimer> renderTimer_;
    double drawMilliseconds_=0;
    double updateMilliseconds_=0;
    void requireIdle() const {
        if (busy_) throw std::logic_error("Scene registry cannot change during a scene callback.");
    }
    void deactivate() noexcept {
        renderTimer_.reset();
        Scene* previous=std::exchange(current_,nullptr);
        currentName_.clear();
        if (previous) previous->onExit();
    }
};
} // namespace engine
