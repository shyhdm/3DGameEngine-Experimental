#include "Scene/SceneManager.h"
#include "Core/LiveFiles.h"
#include <fstream>
#include <iostream>
#include <thread>
int main(int argc,char** argv)try{
 using namespace engine;namespace fs=std::filesystem;int checks=0;
 auto check=[&](bool b){++checks;if(!b)throw std::runtime_error("Live catalog check "+std::to_string(checks));};
 struct Entry{std::string name;fs::path script;SceneGroup group=SceneGroup::Test;};
 std::vector<Entry> entries{{"Original","old.lua"},{"Other","other.lua",SceneGroup::Standard}};
 std::string constructed;int enters=0,exits=0;
 auto factory=[&](const fs::path& path){constructed=path.string();auto s=std::make_unique<Scene>();s->enters=&enters;s->exits=&exits;s->path=path;return s;};
 SceneManager m;m.syncCatalog(entries,factory,"Original");m.frame(0,0,1,1);
 auto* current=m.current();current->state=42;auto rev=m.activationRevision();
 check(current&&enters==1&&exits==0);entries[0].name="Renamed";entries[0].script="new.lua";
 m.syncCatalog(entries,factory,"Renamed","Original","Renamed");
 check(m.current()==current&&m.currentName()=="Renamed"&&m.activationRevision()==rev);
 check(current->state==42&&current->path=="new.lua"&&enters==1&&exits==0);
 check(m.names()==std::vector<std::string>({"Renamed","Other"})&&m.group("Other")==SceneGroup::Standard);
 m.frame(0,0,1,1);check(m.current()==current&&enters==1&&exits==0);
 m.requestSwitch("Other");m.frame(0,0,1,1);m.requestSwitch("Renamed");m.frame(0,0,1,1);
 check(constructed=="new.lua");
 entries.push_back({"Created","created.lua"});current=m.current();rev=m.activationRevision();
 m.syncCatalog(entries,factory);check(m.current()==current&&m.activationRevision()==rev);
 m.requestSwitch("Created");m.frame(0,0,1,1);check(m.currentName()=="Created");
 entries.pop_back();m.syncCatalog(entries,factory,"Renamed");check(m.currentName()=="Created");m.frame(0,0,1,1);check(m.currentName()=="Renamed"&&m.find("Created")==nullptr);
 entries.clear();m.syncCatalog(entries,factory);m.frame(0,0,1,1);check(m.current()==nullptr&&m.names().empty());
 entries.push_back({"Recovered","recovered.lua"});m.syncCatalog(entries,factory,"Recovered");m.frame(0,0,1,1);check(m.currentName()=="Recovered");
 const auto folder=fs::absolute(argv[1]);fs::create_directories(folder);const auto a=folder/"old.lua",b=folder/"new.lua",config=folder/"Game.lua";fs::remove(b);
 std::ofstream(a)<<"original";std::ofstream(config)<<"before";int owner=0,sceneChanges=0,configChanges=0;
 LiveFiles::watch(&owner,a,[&]{++sceneChanges;});LiveFiles::watch(&owner,config,[&]{++configChanges;});
 fs::rename(a,b);std::ofstream(config)<<"after";LiveFiles::relocate(&owner,a,b);LiveFiles::accept(&owner,config);
 auto pump=[](){for(int i=0;i<5;++i){LiveFiles::poll();std::this_thread::sleep_for(std::chrono::milliseconds(260));}};
 pump();check(sceneChanges==0&&configChanges==0&&LiveFiles::error().empty());
 std::ofstream(b)<<"changed-script";std::ofstream(config)<<"external-change";pump();
 check(sceneChanges==1&&configChanges==1&&LiveFiles::error().empty());LiveFiles::forget(&owner);
 std::cout<<"PASS: "<<checks<<" production registry identity/state/activation/factory/switch/delete/empty recovery and watcher relocation/own-write/external-edit checks; no engine window\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
