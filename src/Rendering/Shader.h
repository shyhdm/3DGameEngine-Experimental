#pragma once
#include "Rendering/OpenGL.h"
#include "Rendering/LightingUniformState.h"
#include "Rendering/SurfaceProgram.h"
#include "Rendering/ProgramResources.h"
#include "Core/LiveFiles.h"
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace engine {
class Shader final {
    friend class SurfaceOfflineCompiler;
public:
    using PassMap = std::map<std::string, GLuint>;
    Shader() = default;
    explicit Shader(const std::filesystem::path& path,
                    std::initializer_list<std::string> passNames = {}) { load(path, passNames); }
    ~Shader() { LiveFiles::forget(this);release(); }
    Shader(const Shader&) = delete;
    Shader& operator=(const Shader&) = delete;
    Shader(Shader&& other) { swap(other);file_=std::move(other.file_);modules_=std::move(other.modules_);LiveFiles::forget(&other);watchFile(); }
    Shader& operator=(Shader&& other) {
        if (this != &other) { LiveFiles::forget(this);release(); swap(other);file_=std::move(other.file_);modules_=std::move(other.modules_);LiveFiles::forget(&other);watchFile(); } return *this;
    }

    void load(const std::filesystem::path& path, std::initializer_list<std::string> passNames = {}) {
        std::vector<std::filesystem::path> modules;
        loadSource(readModules(path,modules),passNames,path.string());
        file_=path;modules_=std::move(modules);watchFile();
    }
    // Transactional reload: a failure leaves all previous programs usable.
    void loadSource(const std::string& source, std::initializer_list<std::string> passNames = {},
                    const std::string& label = "<memory>") {
        loadSourceList(source,std::vector<std::string>(passNames),label);
    }
    void loadSourceList(const std::string& source,const std::vector<std::string>& passNames,const std::string& label) {
        gl::requireContext();
        Shader replacement;
        std::vector<std::string> names;
        if (passNames.size() == 0) names.push_back("Default");
        else for (const auto& name : passNames) {
            const auto normalized = normalizePassName(name);
            if (std::find(names.begin(), names.end(), normalized) != names.end())
                throw std::invalid_argument("Duplicate shader pass: " + normalized);
            names.push_back(normalized);
        }
        // Submit the complete pass group before resolving uniforms. Drain every
        // ticket on error so failed live edits cannot leak a later program.
        std::vector<std::future<GLuint>> jobs;
        jobs.reserve(names.size());
        try{
            for(const auto& name:names){
                const auto macro=name=="Default"?std::string{}:name;
                auto vs=stageSource(source,true,macro),fs=stageSource(source,false,macro);
                jobs.push_back(ProgramResources::enqueue(vs,fs,[vs,fs,title=label+" ["+name+"]"](auto parameter,GLenum hint){
                    return createProgram(vs,fs,title,parameter,hint);
                }));
            }
            for(size_t i=0;i<jobs.size();++i){
                auto program=jobs[i].get();
                try{replacement.passes_.emplace(names[i],program);}
                catch(...){gl::DeleteProgram(program);throw;}
            }
        }catch(...){
            for(auto& job:jobs)if(job.valid())try{gl::DeleteProgram(job.get());}catch(...){}
            throw;
        }
        replacement.current_ = replacement.passes_.at(names.front());
        replacement.currentName_ = names.front();
        replacement.searchSamplers(names);
        if(label.ends_with("StandardLighting.glsl")){
            replacement.lighting_.captureDefaults(replacement.passes_);
            if(replacement.passes_.contains("PASS_LIT")){
                replacement.startCompiler(source);
                for(const auto& [mask,key]:surfacePasses_)replacement.compiler_->request(mask,false);
            }
        }
        GLint bound = 0; glGetIntegerv(gl::CurrentProgram, &bound);
        const bool wasBound = current_ != 0 && static_cast<GLuint>(bound) == current_;
        swap(replacement);
        if (wasBound) use();
    }

    [[nodiscard]] static std::string normalizePassName(std::string name) {
        const auto first = name.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) throw std::invalid_argument("Empty shader pass name.");
        name = name.substr(first, name.find_last_not_of(" \t\r\n") - first + 1);
        for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (!name.starts_with("PASS_")) name = "PASS_" + name;
        if (name == "PASS_" || !std::all_of(name.begin(), name.end(), [](unsigned char c) {
            return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        })) throw std::invalid_argument("Invalid shader pass name: " + name);
        return name;
    }

    // GLSL performs conditional parsing. Preserve the entire file, including shared code.
    // Existing #version stays first; files without it default to the engine's GLSL 330.
    [[nodiscard]] static std::string stageSource(std::string source, bool vertex, const std::string& pass = {}) {
        if (source.starts_with("\xEF\xBB\xBF")) source.erase(0, 3);
        if (source.empty()) throw std::invalid_argument("Empty GLSL source.");
        std::string defines = vertex ? "#define VERTEX_SHADER\n" : "#define FRAGMENT_SHADER\n";
        if (!pass.empty()) defines += "#define " + normalizePassName(pass) + "\n";
        // Locate the first non-comment token so commented #version text is ignored.
        std::size_t pos = 0;
        while (pos < source.size()) {
            if (std::isspace(static_cast<unsigned char>(source[pos]))) { ++pos; continue; }
            if (source.compare(pos, 2, "//") == 0) {
                const auto end = source.find('\n', pos + 2);
                pos = end == std::string::npos ? source.size() : end + 1; continue;
            }
            if (source.compare(pos, 2, "/*") == 0) {
                const auto end = source.find("*/", pos + 2);
                if (end == std::string::npos) throw std::invalid_argument("Unterminated GLSL comment.");
                pos = end + 2; continue;
            }
            break;
        }
        if (pos < source.size() && source[pos] == '#') {
            auto directive = source.find_first_not_of(" \t", pos + 1);
            if (directive != std::string::npos && source.compare(directive, 7, "version") == 0 &&
                directive + 7 < source.size() && std::isspace(static_cast<unsigned char>(source[directive + 7]))) {
                const auto end = source.find('\n', directive);
                const auto split = end == std::string::npos ? source.size() : end + 1;
                const auto nextLine = std::count(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(split), '\n') + 1;
                auto prefix = source.substr(0, split);
                if (prefix.back() != '\n') prefix += '\n';
                return prefix + defines + "#line " + std::to_string(nextLine) + "\n" + source.substr(split);
            }
        }
        return "#version 330 core\n" + defines + "#line 1\n" + source;
    }

    void use() const {
        gl::requireContext();
        if (!current_) throw std::logic_error("Shader has no program.");
        gl::UseProgram(current_);
    }
    void usePass(const std::string& name) {
        const auto key = name == "Default" ? name : normalizePassName(name);
        const auto it = passes_.find(key);
        if (it == passes_.end()) throw std::out_of_range("Shader pass not found: " + key);
        current_ = it->second; currentName_ = key; use();
        if(isolated_)lighting_.enter(current_);
    }
    void anticipate(unsigned mask){
        if(compiler_&&mask&&!surfacePasses_.contains(mask))compiler_->request(mask,true);
    }
    bool supportsSurfaces()const{return bool(compiler_);}
    // Only promote completed programs between frames, never between facet
    // uniform uploads and the corresponding transparent draw.
    void pollSurfaces(){
        if(!compiler_)return;
        const auto [mask,program]=compiler_->take();
        if(program)installSurface(mask,program);
    }
    bool useSurface(unsigned mask){
        if(auto it=surfacePasses_.find(mask);it!=surfacePasses_.end()){
            usePass(it->second);
            return true;
        }
        if(demanded_.insert(mask).second)compiler_->request(mask,true);
        ++fallbackDraws_;
        usePass("Lit");
        setInt("pendingKind",mask==SurfaceProgram::Diamond?1:mask==SurfaceProgram::Jelly?2:mask==SurfaceProgram::Bubble?3:0);
        return false;
    }
    std::map<std::string,std::uint64_t> surfaceStats()const{
        if(!compiler_)return {};
        return {{"async",compiler_->available()},{"requested",compiler_->requested()},
                {"ready",surfacePasses_.size()},{"binary_hits",compiler_->cache.hits.load()},
                {"compiled",compiler_->cache.compiled.load()},{"external",compiler_->cache.external.load()},
                {"tool_error",compiler_->cache.toolError.load()},{"saved",compiler_->cache.saved.load()},
                {"failed",compiler_->failures.load()},{"fallback_draws",fallbackDraws_}};
    }
    [[nodiscard]] const PassMap& passes() const noexcept { return passes_; }
    [[nodiscard]] const std::vector<std::string>& sampler2DNames() const noexcept { return samplers_; }
    [[nodiscard]] GLuint id() const noexcept { return current_; }
    [[nodiscard]] const std::string& currentPass() const noexcept { return currentName_; }
    void setBool(const std::string& name, bool value) { setInt(name, value ? 1 : 0); }
    void setInt(const std::string& name, int value) { const auto loc=changed(name,&value,sizeof(value),true);if(loc>=0)gl::Uniform1i(loc,value); }
    void setFloat(const std::string& name, float value) { const auto loc=changed(name,&value,sizeof(value));if(loc>=0)gl::Uniform1f(loc,value); }
    void setVector2(const std::string& name, const glm::vec2& value) { const auto loc=changed(name,glm::value_ptr(value),2*sizeof(float));if(loc>=0)gl::Uniform2fv(loc,1,glm::value_ptr(value)); }
    void setVector3(const std::string& name, const glm::vec3& value) { const auto loc=changed(name,glm::value_ptr(value),3*sizeof(float));if(loc>=0)gl::Uniform3fv(loc,1,glm::value_ptr(value)); }
    void setVector4(const std::string& name, const glm::vec4& value) { const auto loc=changed(name,glm::value_ptr(value),4*sizeof(float));if(loc>=0)gl::Uniform4fv(loc,1,glm::value_ptr(value)); }
    void setMatrix4(const std::string& name, const glm::mat4& value) { const auto loc=changed(name,glm::value_ptr(value),16*sizeof(float));if(loc>=0)gl::UniformMatrix4fv(loc,1,GL_FALSE,glm::value_ptr(value)); }
    bool hasUniform(const std::string& name){return location(name)>=0;}
    class UniformBatch final {
    public:
        explicit UniformBatch(Shader& shader):shader_(shader) {shader_.validateBound();if(!shader_.batchDepth_)shader_.batchProgram_=shader_.current_;++shader_.batchDepth_;}
        ~UniformBatch(){--shader_.batchDepth_;}
        UniformBatch(const UniformBatch&)=delete;
        UniformBatch& operator=(const UniformBatch&)=delete;
    private:Shader& shader_;
    };
    [[nodiscard]] UniformBatch uniformBatch(){return UniformBatch(*this);}

private:
    std::filesystem::path file_;
    std::vector<std::filesystem::path> modules_;
    // One level of local material modules. Never resolve arbitrary paths from shader text.
    static std::string readModules(const std::filesystem::path& path,std::vector<std::filesystem::path>& modules){
        auto read=[](const std::filesystem::path& file){
            std::ifstream in(file,std::ios::binary);
            if(!in)throw std::runtime_error("Cannot read shader: "+file.string());
            std::ostringstream text;text<<in.rdbuf();
            if(in.bad())throw std::runtime_error("Failed reading shader: "+file.string());
            return text.str();
        };
        auto source=read(path);
        constexpr std::string_view prefix="#include \"Materials/";
        if(source.find(prefix)==std::string::npos)return source;
        std::istringstream input(source);
        std::string line,result;
        while(std::getline(input,line)){
            if(!line.empty()&&line.back()=='\r')line.pop_back();
            if(!line.starts_with(prefix)){result+=line+'\n';continue;}
            const auto name=line.substr(prefix.size(),line.size()-prefix.size()-1);
            if(!line.ends_with('"')||!name.ends_with(".glsl")||
               name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.")!=std::string::npos)
                throw std::runtime_error("Invalid material module: "+line);
            modules.push_back(path.parent_path()/"Materials"/name);
            result+=read(modules.back());
            if(!result.ends_with('\n'))result+='\n';
        }
        return result;
    }
    void watchFile(){
        LiveFiles::forget(this);
        if(file_.empty())return;
        auto reload=[this]{
            std::vector<std::string> names;
            for(const auto& [name,id]:passes_)if(name!="Default"&&!name.starts_with("PASS_SURFACE_"))names.push_back(name);
            std::vector<std::filesystem::path> modules;
            loadSourceList(readModules(file_,modules),names,file_.string());
            modules_=std::move(modules);
            watchFile();
        };
        LiveFiles::watch(this,file_,reload);
        for(const auto& path:modules_)LiveFiles::watch(this,path,reload);
    }
    std::unique_ptr<SurfaceCompiler> compiler_;
    std::map<unsigned,std::string> surfacePasses_;
    std::set<unsigned> demanded_;
    std::uint64_t fallbackDraws_=0;
    void startCompiler(const std::string& source){
        compiler_=std::make_unique<SurfaceCompiler>([source](unsigned mask,SurfaceBinaryCache& cache){
            const auto text=SurfaceProgram::defines(mask)+source;
            const auto vs=stageSource(text,true,"Lit"),fs=stageSource(text,false,"Lit");
            return cache.program(mask,vs,fs,[&](auto parameter,GLenum hint){
                return createProgram(vs,fs,SurfaceProgram::pass(mask),parameter,hint);
            });

        });
        for(unsigned mask:SurfaceProgram::common)compiler_->request(mask,false);
    }
    void installSurface(unsigned mask,GLuint program){
        const auto key=SurfaceProgram::pass(mask);
        try{
            passes_.emplace(key,program);
            searchSamplers({key});
            if(lighting_.ready())lighting_.captureDefaults({{key,program}});
            surfacePasses_.emplace(mask,key);
        }catch(...){
            passes_.erase(key);gl::DeleteProgram(program);throw;
        }
    }
    PassMap passes_;
    GLuint current_ = 0;
    std::string currentName_;
    std::vector<std::string> samplers_;
    std::map<GLuint, std::map<std::string, GLint>> locations_;
    struct UniformValue {std::array<unsigned char,16*sizeof(float)> data{};std::size_t size=0;bool integer=false;};
    std::map<GLuint,std::map<GLint,UniformValue>> values_;
    LightingUniformState lighting_;
    bool isolated_=false;
public:
    // The editor and scene render sequentially on the same GL context. Restore both
    // actual uniforms (including direct GL array uploads) and the CPU value cache.
    class PreviewScope {
        Shader& owner_;
        decltype(values_) sceneValues_;
        GLuint program_;
        std::string name_;
        GLint bound_=0;
    public:
        explicit PreviewScope(Shader& s):owner_(s),program_(s.current_),name_(s.currentName_){
            if(s.isolated_||s.batchDepth_)throw std::logic_error("Nested preview lighting");
            glGetIntegerv(gl::CurrentProgram,&bound_);
            sceneValues_.swap(s.values_);
            s.isolated_=true;
        }
        PreviewScope(const PreviewScope&)=delete;
        ~PreviewScope(){
            owner_.lighting_.restore();
            owner_.values_.swap(sceneValues_);
            owner_.current_=program_;
            owner_.currentName_.swap(name_);
            owner_.isolated_=false;
            gl::UseProgram(bound_);
        }
    };
    bool canShareLighting()const{return lighting_.ready();}
private:
    unsigned batchDepth_=0;GLuint batchProgram_=0;
    void validateBound() const {
        gl::requireContext();
        if(batchDepth_&&batchProgram_==current_)return;
        GLint bound=0;glGetIntegerv(gl::CurrentProgram,&bound);
        if(!current_||static_cast<GLuint>(bound)!=current_)throw std::logic_error("Call Shader::use/usePass before setting uniforms.");
    }
    GLint location(const std::string& name) {
        validateBound();auto& cache=locations_[current_];
        if(const auto it=cache.find(name);it!=cache.end())return it->second;
        const GLint loc=gl::GetUniformLocation(current_,name.c_str());cache.emplace(name,loc);return loc;
    }
    GLint changed(const std::string& name,const void* data,std::size_t size,bool integer=false) {
        const auto loc=location(name);if(loc<0)return -1;
        auto& cached=values_[current_][loc];
        if(cached.size==size&&cached.integer==integer&&std::memcmp(cached.data.data(),data,size)==0)return -1;
        std::memcpy(cached.data.data(),data,size);cached.size=size;cached.integer=integer;return loc;
    }
    static GLuint compile(GLenum type, const std::string& source, const std::string& label) {
        if (source.size() > static_cast<std::size_t>(std::numeric_limits<GLint>::max()))
            throw std::length_error("Shader source is too large.");
        const GLuint shader=gl::CreateShader(type);
        if (!shader) throw std::runtime_error("Cannot create shader: " + label);
        try {
            const char* text=source.c_str(); const GLint length=static_cast<GLint>(source.size());
            gl::ShaderSource(shader,1,&text,&length); gl::CompileShader(shader);
            GLint ok=0; gl::GetShaderiv(shader,gl::CompileStatus,&ok);
            if (!ok) {
                GLint size=0; gl::GetShaderiv(shader,gl::InfoLogLength,&size);
                std::string log(static_cast<std::size_t>(std::max(size,1)), '\0');
                gl::GetShaderInfoLog(shader,size,nullptr,log.data());
                throw std::runtime_error(label + (type==gl::VertexShader ? " vertex: " : " fragment: ") + log);
            }
        } catch (...) { gl::DeleteShader(shader); throw; }
        return shader;
    }
    static GLuint createProgram(const std::string& vs,const std::string& fs,const std::string& label,
                                void (APIENTRY *parameter)(GLuint,GLenum,GLint)=nullptr,GLenum hint=0) {
        const GLuint vertex=compile(gl::VertexShader,vs,label);
        GLuint fragment=0,program=0;
        try {
            fragment=compile(gl::FragmentShader,fs,label); program=gl::CreateProgram();
            if (!program) throw std::runtime_error("Cannot create shader program: " + label);
            if(parameter)parameter(program,hint,GL_TRUE);
            gl::AttachShader(program,vertex); gl::AttachShader(program,fragment); gl::LinkProgram(program);
            GLint ok=0; gl::GetProgramiv(program,gl::LinkStatus,&ok);
            if (!ok) {
                GLint size=0; gl::GetProgramiv(program,gl::InfoLogLength,&size);
                std::string log(static_cast<std::size_t>(std::max(size,1)), '\0');
                gl::GetProgramInfoLog(program,size,nullptr,log.data());
                throw std::runtime_error(label + " link: " + log);
            }
            gl::DetachShader(program,vertex); gl::DetachShader(program,fragment);
        } catch (...) {
            if (program) gl::DeleteProgram(program);
            if (fragment) gl::DeleteShader(fragment);
            gl::DeleteShader(vertex); throw;
        }
        gl::DeleteShader(vertex); gl::DeleteShader(fragment); return program;
    }
    void searchSamplers(const std::vector<std::string>& names) {
        GLint previous=0;glGetIntegerv(gl::CurrentProgram,&previous);
        struct RestoreProgram{GLint id;~RestoreProgram(){gl::UseProgram(id);}} restore{previous};
        std::set<std::string> seen(samplers_.begin(),samplers_.end());
        for (const auto& pass : names) {
            const auto program=passes_.at(pass);
            unsigned cubeUnit=7;gl::UseProgram(program);
            GLint count=0,maxLength=0;
            gl::GetProgramiv(program,gl::ActiveUniforms,&count);
            gl::GetProgramiv(program,gl::ActiveUniformMaxLength,&maxLength);
            std::string name(static_cast<std::size_t>(std::max(maxLength,1)),'\0');
            for (GLint index=0;index<count;++index) {
                GLsizei length=0; GLint size=0; GLenum type=0;
                gl::GetActiveUniform(program,static_cast<GLuint>(index),maxLength,&length,&size,&type,name.data());
                const std::string uniform=name.substr(0,static_cast<std::size_t>(length));
                if(type==0x8B5F)gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),29);
                if(type==0x8DC1)gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),31);
                if(type==0x8B60)gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),cubeUnit++);
                if(uniform=="terrainPomField")gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),45);
                if(uniform=="terrainPatchData")gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),37);
                if(uniform=="terrainBatchHeights"||uniform=="terrainBatchColors")gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),uniform=="terrainBatchHeights"?38:39);
                if(uniform=="terrainHeights"||uniform=="terrainColors"){gl::Uniform1i(gl::GetUniformLocation(program,uniform.c_str()),uniform=="terrainHeights"?35:36);continue;}
                if (type==gl::Sampler2D && seen.insert(uniform).second) samplers_.push_back(uniform);
            }
        }
    }
    void release() noexcept {
        compiler_.reset();surfacePasses_.clear();demanded_.clear();fallbackDraws_=0;
        // Unbind an owned program before deletion. Otherwise GL keeps it alive
        // until the next bind, and a nested state guard may later restore its
        // now-deleted name when a new scene compiles its first shader.
        GLint bound=0;if(!passes_.empty())glGetIntegerv(gl::CurrentProgram,&bound);
        for (const auto& [name,program] : passes_) { (void)name;if(GLuint(bound)==program)gl::UseProgram(0);gl::DeleteProgram(program); }
        passes_.clear(); locations_.clear(); values_.clear(); samplers_.clear(); current_=0; currentName_.clear();
    }
    void swap(Shader& other) noexcept {
        passes_.swap(other.passes_); std::swap(current_,other.current_); currentName_.swap(other.currentName_);
        compiler_.swap(other.compiler_);demanded_.swap(other.demanded_);
        std::swap(fallbackDraws_,other.fallbackDraws_);
        surfacePasses_.swap(other.surfacePasses_);
        std::swap(lighting_,other.lighting_);
        samplers_.swap(other.samplers_); locations_.swap(other.locations_); values_.swap(other.values_);
    }
};
} // namespace engine
