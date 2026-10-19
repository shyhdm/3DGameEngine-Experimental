#pragma once
#include <filesystem>
#include <chrono>
#include <string>
#include <map>
#include <functional>
#include <vector>
namespace engine {
// Main-thread reload jobs: debounce saves, retain errors until a successful retry.
class LiveFiles {
public:
 struct Stamp {bool exists=false;std::filesystem::file_time_type time{};std::uintmax_t size=0;bool operator==(const Stamp&)const=default;};
 static Stamp stamp(const std::filesystem::path& p){std::error_code e;Stamp s;s.exists=std::filesystem::is_regular_file(p,e);if(s.exists){s.time=std::filesystem::last_write_time(p,e);s.size=std::filesystem::file_size(p,e);}return s;}
 struct Entry {std::filesystem::path path;Stamp applied,pending;std::chrono::steady_clock::time_point since{};std::function<void()> apply;std::string error;};
 static void watch(const void* owner,const std::filesystem::path& path,std::function<void()> apply){auto p=std::filesystem::absolute(path).lexically_normal();auto s=stamp(p);jobs_[{owner,p.generic_string()}]={p,s,s,{},std::move(apply),{}};}
 static void forget(const void* owner){std::erase_if(jobs_,[&](const auto& p){return p.first.first==owner;});}
 static void poll(){auto now=std::chrono::steady_clock::now();if(now<next_)return;next_=now+std::chrono::milliseconds(250);
  std::vector<Key> keys;for(const auto& [key,e]:jobs_)keys.push_back(key);
  for(const auto& key:keys){auto it=jobs_.find(key);if(it==jobs_.end())continue;auto& e=it->second;const auto s=stamp(e.path);if(s==e.applied)continue;if(s!=e.pending){e.pending=s;e.since=now;continue;}if(now-e.since<std::chrono::milliseconds(500))continue;
   auto fn=e.apply;const auto path=e.path;e.applied=s;
   try{if(!s.exists)throw std::runtime_error("File was removed: "+path.string());fn();if(auto found=jobs_.find(key);found!=jobs_.end())found->second.error.clear();++revision_;}
   catch(const std::exception& x){if(auto found=jobs_.find(key);found!=jobs_.end())found->second.error=path.string()+"\n"+x.what();}
  }
 }
 static std::string error(){std::string result;for(const auto& [k,e]:jobs_)if(!e.error.empty()){if(!result.empty())result+="\n\n";result+=e.error;}return result;}
 static std::uint64_t revision(){return revision_;}
private:
 using Key=std::pair<const void*,std::string>;inline static std::map<Key,Entry> jobs_;inline static std::chrono::steady_clock::time_point next_{};inline static std::uint64_t revision_=0;
};
}



