#pragma once
#include <cstdint>
#include <cstddef>
#include <span>
#include <stdexcept>

namespace engine {
// Keep large glass shader functions out of NVIDIA's aggressive inlining pass.
// This changes only SPIR-V function-control hints, not instructions or budgets.
// Small math functions remain eligible for normal driver optimization.
inline void LimitGlassShaderInlining(std::span<uint32_t> code) {
    constexpr uint32_t Magic=0x07230203,OpFunction=54,OpFunctionEnd=56;
    constexpr uint32_t Inline=1,DontInline=2;
    constexpr std::size_t LargeFunctionInstructions=64;
    if(code.size()<5||code[0]!=Magic)throw std::runtime_error("Invalid glass SPIR-V header");
    // Validate boundaries before editing so a truncated module is never patched.
    for(std::size_t offset=5;offset<code.size();){
        const uint32_t words=code[offset]>>16,op=code[offset]&0xffff;
        if(!words||words>code.size()-offset||(op==OpFunction&&words!=5)||(op==OpFunctionEnd&&words!=1))
            throw std::runtime_error("Invalid glass SPIR-V instruction");
        offset+=words;
    }
    std::size_t function=0,instructions=0;
    for(std::size_t offset=5;offset<code.size();offset+=code[offset]>>16){
        const uint32_t op=code[offset]&0xffff;
        if(op==OpFunction){function=offset;instructions=0;}
        if(function)++instructions;
        if(op==OpFunctionEnd&&function){
            if(instructions>=LargeFunctionInstructions)
                code[function+3]=(code[function+3]&~Inline)|DontInline;
            function=0;
        }
    }
}
}
