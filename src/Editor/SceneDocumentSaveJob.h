#pragma once
#include <future>
#include <optional>
#include <string>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace engine {
class SceneDocumentSaveJob final {
public:
    struct Result {std::string source,data,settings;};
    bool active()const{return task_.valid();}
    template<class Work> void start(Work&& work){if(active())throw std::runtime_error("Scene save already in progress.");task_=std::async(std::launch::async,std::forward<Work>(work));}
    std::optional<Result> finish(bool wait=false){
        if(!active()||(!wait&&task_.wait_for(std::chrono::seconds(0))!=std::future_status::ready))return {};
        return task_.get();
    }
    void wait()const{if(active())task_.wait();}
private:
    std::future<Result> task_;
};
}
