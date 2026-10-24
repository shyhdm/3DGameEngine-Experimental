#include "Scene/SceneGroup.h"
#include "Scripting/LuaGameConfig.h"
#include <iostream>

int main(int argc,char** argv)try {
    using namespace engine;
    if(argc!=3)throw std::runtime_error("Expected fixture and assets paths");
    const auto root=std::filesystem::absolute(argv[1]);
    std::filesystem::create_directories(root/"Scripts/Scene");
    const auto script=root/"Scripts/Scene/probe.lua";
    int checks=0;
    const auto require=[&](bool value){++checks;if(!value)throw std::runtime_error("Scene group check failed: "+std::to_string(checks));};
    const auto write=[&](const std::string& text){std::ofstream(script,std::ios::binary)<<text;};
    const auto verify=[&](const std::string& text,SceneGroup expected){write(text);require(readSceneGroup(script)==expected);};
    verify("scene_group = \"Test\"\nfunction on_start() error('must not execute') end",SceneGroup::Test);
    verify("scene_group = 'Standard'\n",SceneGroup::Standard);
    verify("\xEF\xBB\xBFscene_group = 'Standard'\r\n",SceneGroup::Standard);
    verify("\n \t-- description\r\n\tscene_group = 'Standard'; -- group\r\n",SceneGroup::Standard);
    verify("function on_start() end\nscene_group = 'Standard'\n",SceneGroup::Test);
    verify("local text='scene_group = Standard'\n",SceneGroup::Test);
    verify("--[[\nscene_group = 'Standard'\n]]\n",SceneGroup::Test);
    verify("-- ordinary comment\n",SceneGroup::Test);
    verify("-- @scene-group: Standard\n",SceneGroup::Test);
    verify("scene_group_other = 'Standard'\n",SceneGroup::Test);
    for(const auto* text:{"scene_group = 'Unknown'\n","scene_group = ''\n","scene_group = 'Test'\nscene_group = 'Standard'\n","scene_group = choose_group()\n","scene_group = 'Test'; error('trailing code')\n"}) {
        write(text);bool rejected=false;try{readSceneGroup(script);}catch(const std::runtime_error&){rejected=true;}require(rejected);
    }
    require(std::string(sceneGroupName(SceneGroup::Standard))=="Standard");
    require(std::string(sceneGroupName(SceneGroup::Test))=="Test");
    std::filesystem::create_directories(root/"Scripts/Config");
    const auto config=root/"Scripts/Config/Game.lua";
    std::ofstream(config)<<"return {startup='Probe',scenes={{name='Probe',script='Scene/probe.lua'}}}";
    write("scene_group = 'Test'\nerror('scene must not execute during discovery')\n");
    auto game=LuaGameConfig::load(config);require(game.scenes.size()==1&&game.scenes[0].group==SceneGroup::Test);
    write("scene_group = 'Standard'\n");require(LuaGameConfig::load(config).scenes[0].group==SceneGroup::Standard);
    write("function on_start() end\n");require(LuaGameConfig::load(config).scenes[0].group==SceneGroup::Test);
    const auto actual=LuaGameConfig::load(std::filesystem::path(argv[2])/"Scripts/Config/Game.lua");
    require(actual.scenes.size()==11);
    std::unique_ptr<lua_State,decltype(&lua_close)> state(luaL_newstate(),lua_close);
    require(bool(state));
    for(const auto& entry:actual.scenes){
        require(entry.group==(entry.name=="比奇堡"?SceneGroup::Standard:SceneGroup::Test));
        require(entry.script.extension()==".json");const auto document=nlohmann::json::parse(std::ifstream(entry.script));require(document.contains("objects")||document.contains("construction"));
    }
    require(actual.startup=="Default");
    std::cout<<"PASS: "<<checks<<" scene assignment/config/syntax checks; actual 11 data scene registrations; no window\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
