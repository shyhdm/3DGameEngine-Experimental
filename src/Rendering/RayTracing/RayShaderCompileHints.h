#pragma once
#include <cstdint>
#include <cstddef>
#include <span>
#include <stdexcept>
#include <vector>
#include <unordered_map>

namespace engine {
// Keep large pure material functions separate, but let the driver lower ray
// queries and the control flow which calls them together. Forcing DontInline
// on that call graph can hang divergent multi-bounce transmission on NVIDIA.
inline void LimitGlassShaderInlining(std::span<uint32_t> code) {
    constexpr uint32_t Magic=0x07230203,OpFunction=54,OpFunctionEnd=56,OpFunctionCall=57;
    constexpr uint32_t Inline=1,DontInline=2,OpRayQueryInitialize=4473;
    if(code.size()<5||code[0]!=Magic)throw std::runtime_error("Invalid glass SPIR-V header");
    for(std::size_t offset=5;offset<code.size();){
        const uint32_t words=code[offset]>>16,op=code[offset]&0xffff;
        if(!words||words>code.size()-offset||(op==OpFunction&&words!=5)||(op==OpFunctionEnd&&words!=1)||(op==OpFunctionCall&&words<4))
            throw std::runtime_error("Invalid glass SPIR-V instruction");
        offset+=words;
    }
    struct Function {std::size_t offset,instructions=0;bool rayQuery=false;std::vector<uint32_t> calls;};
    std::vector<Function> functions;
    std::unordered_map<uint32_t,std::size_t> byId;
    bool inside=false;
    for(std::size_t offset=5;offset<code.size();offset+=code[offset]>>16){
        const uint32_t op=code[offset]&0xffff;
        if(op==OpFunction){byId.emplace(code[offset+2],functions.size());functions.push_back({offset});inside=true;}
        if(!inside)continue;
        auto& function=functions.back();++function.instructions;
        if(op==OpRayQueryInitialize)function.rayQuery=true;
        if(op==OpFunctionCall)function.calls.push_back(code[offset+3]);
        if(op==OpFunctionEnd)inside=false;
    }
    bool changed=true;
    while(changed){changed=false;for(auto& function:functions){
        if(function.rayQuery)continue;
        for(auto target:function.calls){auto found=byId.find(target);if(found!=byId.end()&&functions[found->second].rayQuery){function.rayQuery=true;changed=true;break;}}
    }}
    for(const auto& function:functions){
        auto& control=code[function.offset+3];
        if(function.rayQuery)control&=~DontInline;
        else if(function.instructions>=64)control=(control&~Inline)|DontInline;
    }
}
}
