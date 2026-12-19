#include "Imgui/PanelLayout.h"
#include <cstdio>
#include <stdexcept>
static void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
int main(){
    ImGui::CreateContext();
    auto& io=ImGui::GetIO();
    io.IniFilename=nullptr;io.ConfigFlags|=ImGuiConfigFlags_DockingEnable;
    unsigned char* pixels;int width,height;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&width,&height);
    engine::PanelLayout layout;
    const auto id=ImHashStr("EngineEditorDock");
    auto frame=[&](int x,int y,bool hidden=false){
        io.DisplaySize={float(x),float(y)};
        layout.beforeFrame(io.DisplaySize);
        ImGui::NewFrame();
        if(ImGui::GetFrameCount()==1){
            ImGui::DockBuilderAddNode(id);
            ImGui::DockBuilderSetNodePos(id,{960,0});
            ImGui::DockBuilderSetNodeSize(id,{480,900});
            ImGuiID top;
            auto bottom=ImGui::DockBuilderSplitNode(id,ImGuiDir_Down,1.f/3,nullptr,&top);
            ImGui::DockBuilderDockWindow("Hierarchy",top);
            ImGui::DockBuilderDockWindow("Properties",top);
            ImGui::DockBuilderDockWindow("Scene",bottom);
            ImGui::DockBuilderFinish(id);
        }
        if(!hidden){
            for(auto title:{"Hierarchy","Properties","Scene"}){ImGui::Begin(title);ImGui::End();}
            ImGui::SetNextWindowPos({0,600},ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({360,300},ImGuiCond_FirstUseEver);
            ImGui::Begin("Prefabs");ImGui::End();
            ImGui::SetNextWindowPos({480,0},ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({960,480},ImGuiCond_FirstUseEver);
            ImGui::Begin("Debug");ImGui::End();
            ImGui::SetNextWindowPos({0,248},ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSize({320,480},ImGuiCond_FirstUseEver);
            ImGui::Begin("Setting###Settings");ImGui::End();
            ImGui::SetNextWindowPos({0,900},ImGuiCond_FirstUseEver,{0,1});
            ImGui::SetNextWindowSize({450,360},ImGuiCond_FirstUseEver);
            ImGui::Begin("DrawCalls [Total: 37]###DrawCalls",nullptr,ImGuiWindowFlags_NoDocking);ImGui::End();
            ImGui::SetNextWindowPos({960,0},ImGuiCond_FirstUseEver,{1,0});
            ImGui::SetNextWindowSizeConstraints({192,0},{FLT_MAX,FLT_MAX});
            ImGui::Begin("MouseTools",nullptr,ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoDocking);
            ImGui::TextUnformatted("MouseTools");ImGui::End();
            ImGui::SetNextWindowPos({1440,900},ImGuiCond_FirstUseEver,{1,1});
            ImGui::SetNextWindowSize({480,360},ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSizeConstraints({420,320},{FLT_MAX,FLT_MAX});
            ImGui::Begin("MinSize",nullptr,ImGuiWindowFlags_NoDocking);ImGui::End();
            ImGui::SetNextWindowPos({0,900},ImGuiCond_FirstUseEver,{0,1});
            ImGui::SetNextWindowSize({420,320},ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowCollapsed(true,ImGuiCond_FirstUseEver);
            ImGui::Begin("Legit profiler [FPS: 123]###Legit profiler");ImGui::End();
        }
        ImGui::Render();
    };
    auto verify=[&](int w,int h){
        auto* a=ImGui::FindWindowByName("Hierarchy");
        auto* b=ImGui::FindWindowByName("Scene");
        auto* c=ImGui::FindWindowByName("Prefabs");
        auto* d=ImGui::FindWindowByName("Legit profiler [FPS: 123]###Legit profiler");
        std::printf("%dx%d right %.0f %.0f top %.0f bottom %.0f left %.0f %.0f collapsed %.0f\n",w,h,a->Pos.x,a->Size.x,a->Size.y,b->Pos.y+b->Size.y,c->Pos.y,c->Size.y,d->Pos.y+d->Size.y);
        auto* wide=ImGui::FindWindowByName("Debug");
        auto* tools=ImGui::FindWindowByName("MouseTools");
        check(wide->Pos.x+wide->Size.x==w&&wide->Size.x==960&&std::abs(wide->Size.y-h*480.f/900)<=1,"floating debug");
        check(tools->Size.x==192&&std::abs(tools->Pos.x+tools->Size.x-(w-480))<=1,"auto-fit");
        check(a->DockNode&&a->DockNode==ImGui::FindWindowByName("Properties")->DockNode,"tabs");
        check(a->Pos.x+a->Size.x==w&&a->Size.x==480,"right edge");
        check(std::abs(a->Size.y-h*2.f/3)<7&&b->Pos.y+b->Size.y==h,"split");
        check(c->Pos.x==0&&c->Pos.y+c->Size.y==h&&c->Size.x==360&&std::abs(c->Size.y-h/3.f)<=1,"lower left");
        auto* settings=ImGui::FindWindowByName("Setting###Settings");
        check(settings->SizeFull.x==320&&settings->SizeFull.y==480&&std::abs(settings->Pos.y-std::min(h-480.f,h*248.f/900))<=1,"settings");
        auto* calls=ImGui::FindWindowByName("###DrawCalls");
        check(calls->Size.x==450&&calls->Size.y==360&&calls->Pos.y+calls->Size.y==h,"draw calls");
        check(d->SizeFull.x==420&&d->SizeFull.y==320,"profiler size");
        check(d->Collapsed&&std::abs(d->Pos.y+d->Size.y-h)<=1,"collapsed");
    };
    try{
        for(int i=0;i<4;++i)frame(1440,900);
        verify(1440,900);
        for(int w=1441;w<=1920;w++)frame(w,900+(w-1440)/2);
        verify(1920,1140);
        frame(1920,1140);frame(960,600);frame(960,600);verify(960,600);
        auto* limited=ImGui::FindWindowByName("MinSize");
        check(limited->Pos.x+limited->Size.x==960&&limited->Pos.y+limited->Size.y==600,"minimum size anchor");
        layout.beforeFrame({0,0});
        frame(1440,900);frame(1440,900);verify(1440,900);
        check(limited->Size.x==480&&limited->Size.y==360,"restore after minimum");
        for(int i=0;i<4;++i)frame(1440,900,true);
        frame(1800,1200,true);
        for(int i=0;i<4;++i)frame(1800,1200);
        verify(1800,1200);
        auto* c=ImGui::FindWindowByName("Prefabs");
        ImGui::SetWindowPos(c,{120,300});ImGui::SetWindowSize(c,{600,240});
        frame(1800,1200);frame(900,600);
        check(c->Pos.x==60&&c->Pos.y==150&&c->Size.x==600&&c->Size.y==120,"manual move");
        frame(1669,921);frame(1669,921);
        auto* settings=ImGui::FindWindowByName("Setting###Settings");
        auto* upper=ImGui::FindWindowByName("###DrawCalls");
        auto* lower=ImGui::FindWindowByName("###Legit profiler");
        upper->Collapsed=true;
        ImGui::SetWindowPos(settings,{0,229});
        ImGui::SetWindowPos(lower,{0,921-lower->TitleBarHeight});
        ImGui::SetWindowPos(upper,{0,lower->Pos.y-upper->TitleBarHeight});
        frame(1669,921);frame(1669,921);
        for(int y=922;y<=1377;++y){
            frame(1669+(y-921)*891/456,y);
            check(upper->Pos.y+upper->Size.y==lower->Pos.y&&lower->Pos.y+lower->Size.y==y,"stack");
        }
        frame(2560,1377);
        std::printf("Setting top %.0f, gap %.0f\n",settings->Pos.y,lower->Pos.y-upper->Pos.y-upper->Size.y);
        check(settings->Pos.y==342,"top ratio");
        frame(1669,921);frame(1669,921);
        check(settings->Pos.y==229&&upper->Pos.y+upper->Size.y==lower->Pos.y,"restore");
        ImGui::SetWindowPos(upper,{0,810});
        frame(1669,921);frame(2560,1377);
        check(upper->Pos.y==std::round(810.f*1377/921),"detach");
        frame(900,600);frame(900,600);
        ImGui::DockBuilderDockWindow("Setting###Settings",ImGui::FindWindowByName("Scene")->DockNode->ID);
        ImGui::DockBuilderFinish(id);
        for(int i=0;i<4;++i)frame(900,600);
        auto* mix=ImGui::DockBuilderGetNode(id);
        const auto fixedSize=mix->Size;
        frame(1440,900);frame(1440,900);
        check(mix->Size.x==fixedSize.x&&mix->Size.y==fixedSize.y,"mixed group");
    }catch(const std::exception& e){std::printf("FAIL %s\n",e.what());return 1;}
    ImGui::DestroyContext();return 0;
}
