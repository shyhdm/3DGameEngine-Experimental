#pragma once
#include "Scene/Scene.h"
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace engine {
// Owns scenes; use on the window thread while its GL context is current.
class SceneManager final {
public:
    SceneManager() = default;
    ~SceneManager() { busy_=true; deactivate(); scenes_.clear(); }
    SceneManager(const SceneManager&) = delete;
    SceneManager& operator=(const SceneManager&) = delete;

    template<class T,class... Args>
    T& emplace(const std::string& name,Args&&... args) {
        static_assert(std::is_base_of_v<Scene,T>);
        requireIdle();
        if (name.empty()) throw std::invalid_argument("Scene name must not be empty.");
        if (scenes_.contains(name)) throw std::invalid_argument("Scene already registered: "+name);
        auto scene=std::make_unique<T>(std::forward<Args>(args)...);
        auto& result=*scene;
        scenes_.emplace(name,std::move(scene));
        return result;
    }
    [[nodiscard]] Scene* find(const std::string& name) const noexcept {
        const auto it=scenes_.find(name);
        return it==scenes_.end()?nullptr:it->second.get();
    }
    [[nodiscard]] Scene* current() const noexcept { return current_; }
    [[nodiscard]] const std::string& currentName() const noexcept { return currentName_; }

    // Last request wins. Apply at the next frame boundary, never inside a callback.
    void requestSwitch(const std::string& name) {
        if (!find(name)) throw std::out_of_range("Unknown scene: "+name);
        pending_=name;
    }
    void frame(float deltaTime,float time,int width,int height,
               const std::function<void(Scene&,float)>& beforeUpdate={}) {
        requireIdle();
        if (width<=0 || height<=0) return;
        struct Guard {
            bool& busy;
            explicit Guard(bool& value):busy(value) { busy=true; }
            ~Guard() { busy=false; }
        } guard(busy_);
        if (!pending_.empty()) {
            std::string next=std::exchange(pending_,{});
            if (next!=currentName_) {
                deactivate();
                Scene* scene=find(next);
                try { scene->onEnter(); }
                catch (...) { scene->onExit(); throw; }
                current_=scene;
                currentName_=std::move(next);
            }
        }
        if (current_) {
            if (beforeUpdate) beforeUpdate(*current_,deltaTime);
            current_->update(deltaTime);
            current_->render(time,width,height);
        }
    }
    void remove(const std::string& name) {
        requireIdle();
        if (name==currentName_ || name==pending_)
            throw std::logic_error("Cannot remove an active or pending scene.");
        if (!scenes_.erase(name)) throw std::out_of_range("Unknown scene: "+name);
    }
    void clear() {
        requireIdle();
        // Reject structural changes from onExit as well.
        busy_=true;
        deactivate();
        pending_.clear();
        scenes_.clear();
        busy_=false;
    }
private:
    std::map<std::string,std::unique_ptr<Scene>> scenes_;
    Scene* current_=nullptr;
    std::string currentName_,pending_;
    bool busy_=false;
    void requireIdle() const {
        if (busy_) throw std::logic_error("Scene registry cannot change during a scene callback.");
    }
    void deactivate() noexcept {
        Scene* previous=std::exchange(current_,nullptr);
        currentName_.clear();
        if (previous) previous->onExit();
    }
};
} // namespace engine
