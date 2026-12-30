#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <gdiplus.h>
#include "resource.hpp"
#include "viewport.hpp"
#include "preview.hpp"
#include <commdlg.h>
#include <shellapi.h>
#pragma comment(lib,"shell32.lib")
#include <sstream>
#include <cmath>
#include <iostream>
#include <array>
#include <iomanip>
#include <algorithm>
#include <memory>
#include <numbers>
#include <cstdlib>
#include <thread>
#include <unordered_set>

namespace fs=std::filesystem;
using namespace bryce;

namespace {
const std::array<const char*,4> resources={"createpalette.dat","editpalette.dat","skyfogpalette.dat","controlpalette.dat"};
const std::array<const wchar_t*,4> titles={L"Create",L"Edit",L"Sky & Fog",L"Control"};
fs::path findData(){
    std::wstring path(32768,L'\0');
    DWORD n=GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
    if(!n||n>=path.size())throw std::runtime_error("Cannot locate executable");
    path.resize(n);
    auto folder=fs::path(path).parent_path();
    for(int i=0;i<4;i++){
        auto data=folder/"app-private"/"Data";
        if(fs::is_regular_file(data/"createpalette.dat"))return data;
        folder=folder.parent_path();
    }
    fs::path data=LR"(C:\Program Files (x86)\DAZ 3D\Bryce7\Data)";
    if(fs::is_regular_file(data/"createpalette.dat"))return data;
    throw std::runtime_error("Specify the Data directory of your local Bryce installation");
}
void writePng(const fs::path& path,Image& image){
    if(fs::exists(path))throw std::runtime_error("Choose a new PNG filename. Existing files are protected.");
    ULONG_PTR startup=0;
    Gdiplus::GdiplusStartupInput settings;
    if(Gdiplus::GdiplusStartup(&startup,&settings,nullptr)!=Gdiplus::Ok)throw std::runtime_error("GDI+ unavailable");
    Gdiplus::Status result;
    {
        Gdiplus::Bitmap view(image.width,image.height,image.width*4,PixelFormat32bppARGB,reinterpret_cast<BYTE*>(image.pixels.data()));
        const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        result=view.Save(path.c_str(),&png);
    }
    Gdiplus::GdiplusShutdown(startup);
    if(result!=Gdiplus::Ok)throw std::runtime_error("Capture write failed");
}
int check(const fs::path& data,const fs::path& captures){
    size_t containers=0,records=0,images=0,pixels=0;
    for(const auto& file:fs::directory_iterator(data)){
        if(file.path().extension()!=".dat" || file.path().filename()=="starcat.dat")continue;
        try{
            Composite c(file.path());
            ++containers;records+=c.count();
            for(auto& r:c.records("ImageIV32ARGB")){
                auto decoded=Image::decode(r);
                ++images;pixels+=decoded.pixels.size();
            }
        }catch(const std::exception& ex){
            std::cerr<<file.path().filename().string()<<": "<<ex.what()<<"\n";return 1;
        }
    }
    std::cout<<"Windows x64 / "<<sizeof(void*)*8<<"-bit pointers | "<<containers<<" composites | "<<records
        <<" records | "<<images<<" images | "<<pixels<<" decoded pixels\n";
    if(!containers||!images)return 2;
    if(!captures.empty())fs::create_directories(captures);
    for(auto file:resources){
        Palette panel(data/file);
        auto image=panel.compose();
        size_t normal=0,hover=0,pressed=0,actions=0;
        for(const auto& button:panel.items()){
            normal+=!button.normal.empty();hover+=!button.highlight.empty();pressed+=!button.pressed.empty();
            if(button.normal.empty())continue;
            int x=button.bounds.left+button.bounds.width()/2,y=button.bounds.top+button.bounds.height()/2;
            Action a;
            if(panel.press(x,y) && panel.release(x,y,a) && a.id==button.id)actions++;
            panel.cancel();
        }
        std::cout<<file<<" | "<<image.width<<"x"<<image.height<<" | "<<normal<<" layers | "<<hover<<" hover | "
            <<pressed<<" pressed | "<<actions<<" center hits\n";
        if(!captures.empty())writePng(captures/(fs::path(file).stem().string()+".png"),image);
        if(file==resources[1]){
            int found=0;
            for(const auto& c:panel.items()){
                for(size_t j=0;j<c.handles.size();j++){
                    bool matched=false;
                    for(size_t pos=0;pos<c.pickMap.size() && !matched;pos++){
                        if(c.pickMap[pos]!=j+1)continue;
                        int x=c.bounds.left+int(pos%c.bounds.width()),y=c.bounds.top+int(pos/c.bounds.width());
                        Action a;
                        panel.move(x,y);
                        auto focus=panel.compose();
                        panel.press(x,y);
                        auto held=panel.compose();
                        matched=panel.release(x,y,a) && a.id==c.id && a.detail==c.handles[j].name &&
                            // The three rotation pairs have identical RGB in the local originals.
                            focus.pixels!=image.pixels && held.pixels!=image.pixels &&
                            (c.name=="rotate" || held.pixels!=focus.pixels);
                        panel.cancel();
                    }
                    if(!matched)throw std::runtime_error("Edit handle lookup failed for "+c.handles[j].name);
                    ++found;
                }
            }
            if(found!=16)throw std::runtime_error("Missing Edit handles");
            std::cout<<found<<" Edit handles | hover, press and command verified\n";
        }
        if(file==resources[2]){
            auto it=std::find_if(panel.items().begin(),panel.items().end(),[](auto& x){return x.name=="fog height & intensity";});
            if(it==panel.items().end()||it->frames.size()!=72)throw std::runtime_error("Missing fog grid");
            int x=it->bounds.left+2,y=it->bounds.bottom-2;
            Action action;
            panel.press(x,y);panel.move(x+48,y-36);
            if(panel.compose().pixels==image.pixels || !panel.release(x+48,y-36,action) ||
               action.detail!="fog 5, 11"||action.column!=5||action.row!=11)throw std::runtime_error("Fog grid mismatch");
            auto before=panel.compose();
            panel.press(x,y);panel.move(x-48,y+36);panel.cancel();
            if(panel.compose().pixels!=before.pixels)throw std::runtime_error("Fog rollback failed");
            std::cout<<"Fog | 6 x 12 frames, drag and cancel verified\n";
        }
        if(file==resources[0]){
            auto it=std::find_if(panel.items().begin(),panel.items().end(),[](auto& x){return x.name=="terrain";});
            if(it==panel.items().end())throw std::runtime_error("Missing terrain control");
            const auto x=it->bounds.left+it->bounds.width()/2,y=it->bounds.top+it->bounds.height()/2;
            panel.move(x,y);auto lit=panel.compose();panel.press(x,y);auto down=panel.compose();
            Action a;
            if(lit.pixels==image.pixels||down.pixels==lit.pixels||down.pixels==image.pixels||!panel.release(x,y,a)||a.name!="terrain")
                throw std::runtime_error("Terrain button state check failed");
            panel.press(x,y);
            if(panel.release(-1,-1,a)||panel.compose().pixels!=image.pixels)throw std::runtime_error("Release outside failed");
            std::cout<<"Terrain #"<<it->id<<" | normal, hover, press, release and cancel verified\n";
        }
    }
    return 0;
}
// This path feeds the same Edit hit maps, pointer-up action and BR7 writer
// as the window. It requires an explicit input and a new output name.
int checkCopy(const fs::path& dir,const fs::path& path,const fs::path& copy){
    Scene scene(path);
    Palette edit(dir/resources[1]);
    auto before=scene.active();
    auto drag=[&](const std::string& name,int amount){
        for(auto& c:edit.items())for(size_t k=0;k<c.handles.size();k++){
            if(c.handles[k].name!=name)continue;
            for(size_t p=0;p<c.pickMap.size();p++){
                if(c.pickMap[p]!=k+1)continue;
                int x=c.bounds.left+int(p%c.bounds.width()), y=c.bounds.top+int(p/c.bounds.width());
                Action a;
                if(!edit.press(x,y))continue;
                edit.move(x+amount,y);
                if(edit.release(x+amount,y,a,true) && a.detail==name && scene.apply(a.detail,amount))return;
            }
        }
        throw std::runtime_error("Could not apply "+name);
    };
    drag("rotate y",30);drag("resize all",64);
    if(!scene.step(false)||!scene.step(false)||scene.dirty())throw std::runtime_error("Undo mismatch");
    drag("reposition x+",32);
    auto expected=before.pose;expected[9]+=1.0;
    if(scene.active().pose!=expected||!scene.step(false)||scene.dirty()||!scene.step(true)||scene.active().pose!=expected)
        throw std::runtime_error("Reposition or history mismatch");
    scene.saveCopy(copy);
    Scene reopened(copy);
    if(reopened.active().id!=before.id||reopened.active().pose!=expected||reopened.shapes().size()!=scene.shapes().size())
        throw std::runtime_error("Saved transform mismatch");
    std::cout<<"BR7 | "<<scene.shapes().size()<<" editable objects | "<<before.name<<" X "<<before.pose[9]<<" -> "
             <<reopened.active().pose[9]<<" | rotate, resize, undo, reposition, redo, saved copy and reopen verified\n";
    return 0;
}
std::wstring describe(const Scene& scene){
    const auto& o=scene.active();
    std::wstring name(o.name.begin(),o.name.end());
    std::wostringstream result;
    result<<name<<L" ["<<(scene.index()+1)<<L"/"<<scene.shapes().size()<<L"]  "<<std::fixed<<std::setprecision(3)
          <<o.pose[9]<<L", "<<o.pose[10]<<L", "<<o.pose[11];
    if(scene.dirty())result<<L" *";
    return result.str();
}
bool confirmLoss(HWND win){
    return MessageBoxW(win,L"Close the current session? Only changes saved to new copies are kept.",
        L"8ryce | BR7 edits",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
}
fs::path chooseScene(HWND win,bool save){
    std::array<wchar_t,32768> buf{};
    OPENFILENAMEW request{};
    request.lStructSize=sizeof(request);request.hwndOwner=win;
    request.lpstrFilter=L"Bryce project (*.br7)\0*.br7\0\0";
    request.lpstrFile=buf.data();request.nMaxFile=DWORD(buf.size());request.lpstrDefExt=L"br7";
    request.lpstrTitle=save?L"Save a new BR7 copy (existing files are protected)":L"Open a BR7 lab copy read-only";
    request.Flags=OFN_EXPLORER|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_HIDEREADONLY;
    if(!save)request.Flags|=OFN_FILEMUSTEXIST;
    if(save?GetSaveFileNameW(&request):GetOpenFileNameW(&request))return fs::path(buf.data());
    return {};
}
using Art=std::unordered_map<Id,Image>;
Art artwork(const fs::path& path){
    Art art;Composite c(path);
    for(const auto& r:c.records("ImageIV32ARGB"))art.emplace(r.id,Image::decode(r));
    return art;
}
#include "panels.inl"
#include "deep.inl"
#include "materials.inl"
#include "cloudtime.inl"
#include "skylab.inl"
#include "lightlab.inl"
struct Tool {int id;const char* kind;const wchar_t* name;};
constexpr Tool createTools[]{
    {10,"plne",L"Water Plane"},{30,"plne",L"Ground Plane"},{40,"hfld",L"Terrain"},{70,"sphr",L"Sphere"},
    {100,"toru",L"Torus"},{120,"cylr",L"Cylinder"},{150,"cube",L"Cube"},
    {180,"pyra",L"Pyramid"},{210,"cone",L"Cone"},{250,"circ",L"2D Disk"},{280,"sqre",L"2D Face"},
    {290,"lsphr",L"&Radial Light"},{300,"lcone",L"Spotlight"},{350,"lcyln",L"Round Parallel Light"},
    {310,"lpyrm",L"Square Spotlight"},{320,"lcube",L"Parallel Light"},{20,"slab",L"Cloud Slab"}
};
enum Command {Open=100,Save,Quit,Undo,Redo,Next,Prev,Home,Fit,ZoomIn,ZoomOut,Wire,Shadows,Paper,EditObject,About,NewDoc,Duplicate,Erase,Attrs,Materials,Land,Sculpt,RecordView,QuickMaterial,HighCloud,LowCloud,OpenSky,OpenCloud,OpenAir,LocalLab,GpuMode,GpuInfo,PreviewFrame,ExportPreview,ExportDocument,ExportClouds,VolumeMode,PlayClouds,FirstCloud,PrevCloud,NextCloud,LastCloud,ImportOBJ,MakeGroup,BreakGroup,Neutral,Positive,Negative,IntersectRole,FilterPics,Cam=200,CreateTool=500};
enum class Drag {None,Scrub,Palette,Pan,Orbit,Bank,Lens,Slide,Dolly,Ground,Move,Scale,Edit};
struct Host {
    std::optional<MaterialClip> materialClipboard;
    std::unique_ptr<Scene> scene;
    fs::path file;
    std::array<std::unique_ptr<Palette>,4> palettes;
    Art time,display;
    Image fullDot;
    Viewport viewport;
    std::optional<Sky> weather;
    int width=0,height=0,index=0,px=0,py=0,hot=-1;
    bool unsaved=false,labOpen=false;
    Drag drag=Drag::None;
    Palette* held=nullptr;
    int bx=0,by=0;
    View beforeView;
    Basis beforePose{};
    std::string handle;
    std::wstring hint,detail;
    std::array<std::optional<View>,8> slots;
    std::uint64_t saved=0;
    fs::path data;
    std::unique_ptr<Scene> library,lamps;
    std::optional<Image> rendered;
    CloudClock clock;
    std::uint64_t cloudHandle=0;
    int beforeScrub=0;
    void cloudFrame(){
        if(!scene||!weather)return;
        // Single-sample playback uses one unbroken GPU pass. A still
        // render and a document export continue to use full 2x2 sampling.
        if(!rendered||!viewport.hardware||!preview::playback(cloudHandle,viewport.clouds.seconds,rendered->pixels)){
            rendered=viewport.nano(*scene,&*weather,true,nullptr,4);
            cloudHandle=viewport.hardware?preview::playbackHandle():0;
        }
    }
    void showCloudFrame(HWND win){
        cloudFrame();InvalidateRect(win,nullptr,FALSE);
    }
    void clockTick(HWND win){
        if(clock.advance(win,viewport.clouds))showCloudFrame(win);
    }
    // An image sequence is always written to new files. Full document
    // renders are tiled. Playback exports reuse the GPU's stationary scene.
    static constexpr UINT_PTR exportTimer=0x8c12;
    struct Export {
        std::vector<fs::path> files;
        double start,rate,savedTime;
        size_t next=0;
        bool full;
    };
    std::optional<Export> job;
    void finishExport(HWND win){
        if(!job)return;
        if(win)KillTimer(win,exportTimer);
        viewport.clouds.seconds=job->savedTime;cloudHandle=0;
        job.reset();rendered.reset();
        if(win){caption(win);InvalidateRect(win,nullptr,FALSE);}
    }
    void saveFrame(HWND win){
        if(!job)return;
        auto& q=*job;
        viewport.clouds.seconds=q.start+double(q.next)/q.rate;
        if(q.full){
            auto image=viewport.renderDocument(*scene,&*weather);
            writePng(q.files[q.next],image);
        }else{
            cloudFrame();
            writePng(q.files[q.next],*rendered);
        }
        ++q.next;
        if(win){
            auto progress=L"8ryce   "+std::to_wstring(q.next)+L" / "+std::to_wstring(q.files.size())+L"   Esc to stop";
            SetWindowTextW(win,progress.c_str());
            InvalidateRect(win,nullptr,FALSE);
        }
        if(q.next>=q.files.size())finishExport(win);
    }
    void sequence(const fs::path& path,int count,double rate,double start,bool full,HWND win=nullptr){
        if(!weather||!scene)throw std::runtime_error("Cloud export requires a supported sky.");
        if(!path.has_filename()||count<=0||rate<=0.)throw std::runtime_error("Invalid sequence.");
        Export q{{},start,rate,viewport.clouds.seconds,0,full};
        for(int i=0;i<count;i++){
            wchar_t suffix[32]{};swprintf_s(suffix,L"-%04d.png",i);
            auto fileName=path.parent_path()/(path.stem().wstring()+suffix);
            if(fs::exists(fileName))throw std::runtime_error("A frame already exists. Choose another name.");
            q.files.push_back(fileName);
        }
        if(win&&!SetTimer(win,exportTimer,10,nullptr))throw std::runtime_error("Unable to start sequence.");
        cloudHandle=0;job=std::move(q);
        // Interactive export yields to the window between every frame.
        if(!win)while(job)saveFrame(nullptr);
    }
    void timeCommand(HWND win,int command){
        if(!weather||!scene)return;
        auto& state=viewport.clouds;
        if(command==PlayClouds)clock.toggle(win,state);
        else{
            clock.pause(win);
            int n=state.frame();
            state.seek(command==FirstCloud?0:command==LastCloud?CloudState::last:command==PrevCloud?n-1:n+1);
        }
        showCloudFrame(win);
    }
    bool transport(HWND win,int x,int y){
        if(!weather||y<height-38||x<140)return false;
        if(y<height-21&&x<width-24){
            clock.pause(win);beforeScrub=viewport.clouds.frame();
            drag=Drag::Scrub;SetCapture(win);
            viewport.clouds.seek(CloudClock::scrub(x,157,width-50));
            showCloudFrame(win);return true;
        }
        if(y>=height-21&&x>=148&&x<250){
            int k=x-148;
            timeCommand(win,k<20?FirstCloud:k<40?PrevCloud:k<62?PlayClouds:k<82?NextCloud:LastCloud);
            return true;
        }
        return false;
    }
    explicit Host(const fs::path& dir):time(artwork(dir/"timepalette.dat")),display(artwork(dir/"displaypalette.dat")),viewport(dir){
        data=dir;
        library=std::make_unique<Scene>(examples()/"Primitives.br7");
        Composite controls(dir/resources[3]);
        if(auto r=controls.find("ImageIV32ARGB",1101))fullDot=Image::decode(*r);
        for(size_t i=0;i<resources.size();i++)palettes[i]=std::make_unique<Palette>(dir/resources[i]);
    }
    Rect area()const{return {140,80,width-20,height-38};}
    void viewFrame(){
        int n=viewport.view.number;
        palettes[3]->setFrame(3,n==7?0:n+1);
    }
    void remember(){
        saved=scene->revision();
        unsaved=false;
    }
    void load(const fs::path& input){
        auto next=std::make_unique<Scene>(input);
        next->importMaterials(*library);
        next->loadVolumes(data.parent_path()/"Presets"/"Materials"/"Atmospherics");
        auto sample=examples()/"Glasswater.br7";
        if(fs::is_regular_file(sample)&&input!=sample)next->importMaterials(Scene(sample));
        View v;v.reset(*next,next->view);
        weather.reset();cloudHandle=0;rendered.reset();
        viewport.clouds.seconds=0;viewport.clouds.overrideWind=false;
        try{weather=next->weather();}catch(const std::runtime_error&){/* Keep unfamiliar scenes viewable. */}
        materialClipboard.reset();scene=std::move(next);file=input;viewport.view=v;slots={};slots[0]=v;
        viewFrame();remember();
    }
    void caption(HWND win){
        unsaved=scene&&saved!=scene->revision();
        std::wstring title=L"8ryce  x64  -  "+(scene?file.stem().wstring():L"Open a BR7 copy");
        if(unsaved)title+=L" *";
        SetWindowTextW(win,title.c_str());
    }
    void zoom(double factor,int x,int y){
        auto& v=viewport.view;
        auto a=area();double cx=(a.left+a.right)*.5,cy=(a.top+a.bottom)*.5;
        double value=std::clamp(v.zoom*factor,.01,32.);
        double q=value/v.zoom;
        v.offsetX=(cx+v.offsetX-x)*q+(x-cx);
        v.offsetY=(cy+v.offsetY-y)*q+(y-cy);
        v.zoom=value;
    }
    void material(HWND win){
        auto& o=scene->active();
        auto menu=CreatePopupMenu();
        std::unordered_set<std::string> seen;
        for(size_t i=0;i<scene->materials.size();++i){
            auto& m=scene->materials[i];
            if(!seen.insert(m.name).second)continue;
            auto current=std::find_if(scene->materials.begin(),scene->materials.end(),[&](auto& k){return k.id==o.material;});
            AppendMenuA(menu,current!=scene->materials.end()&&current->name==m.name?MF_CHECKED:0,i+1,m.name.c_str());
        }
        POINT p{};GetCursorPos(&p);
        POINT client=p;ScreenToClient(win,&client);
        if(!area().contains(client.x,client.y)){
            p={width/2,height/2};ClientToScreen(win,&p);
        }
        int item=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,win,nullptr);
        DestroyMenu(menu);
        if(item)scene->attributes(o.name,o.pose,scene->materials.at(item-1).id);
    }
    ULONGLONG pressedAt=0;
    bool altCreate=false;
    void importMesh(HWND win){
        std::array<wchar_t,32768> buf{};
        OPENFILENAMEW dialog{sizeof(dialog)};
        dialog.hwndOwner=win;dialog.lpstrFile=buf.data();dialog.nMaxFile=DWORD(buf.size());
        dialog.lpstrTitle=L"Import Object";
        dialog.lpstrFilter=L"Wavefront OBJ (*.obj)\0*.obj\0\0";
        dialog.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_HIDEREADONLY;
        if(GetOpenFileNameW(&dialog))scene->importOBJ(fs::path(buf.data()),*library);
    }
    void create(Id button){
        if(scene&&button==21){
            Scene plane(examples()/"Cloud Plane.br7");
            scene->importMaterials(plane);
            scene->create(plane,"cloudplane");
            return;
        }
        if(!scene)return;
        for(auto& tool:createTools)if(Id(tool.id)==button){
            if(button==10){
                auto source=examples()/"Glasswater.br7";
                Scene water(source);
                scene->importMaterials(water);
                scene->create(water,tool.kind,true);
            }else if(tool.kind[0]=='l'){
                if(!lamps)lamps=std::make_unique<Scene>(examples()/"LampLibrary.br7");
                scene->create(*lamps,tool.kind);
            }else scene->create(*library,tool.kind);
            return;}
    }
    void change(HWND win,int command){
        if(drag!=Drag::None)return;
        if(command>=PlayClouds&&command<=LastCloud){timeCommand(win,command);return;}
        clock.pause(win);
        if(command==VolumeMode){
            viewport.clouds.volume=!viewport.clouds.volume;
            auto objMenu=GetSubMenu(GetMenu(win),2);
            auto viewMenu=GetSubMenu(objMenu,GetMenuItemCount(objMenu)-1);
            CheckMenuItem(viewMenu,VolumeMode,MF_BYCOMMAND|(viewport.clouds.volume?MF_CHECKED:MF_UNCHECKED));
            cloudHandle=0;
            if(weather&&scene)rendered=renderPreview();
            InvalidateRect(win,nullptr,FALSE);return;
        }
        if(command!=GpuInfo)cloudHandle=0;
        auto& v=viewport.view;
        if(command==Quit){SendMessageW(win,WM_CLOSE,0,0);return;}
        if(command==GpuInfo){
            bool supported=scene&&(weather.has_value()||std::any_of(scene->shapes().begin(),scene->shapes().end(),[&](auto& o){
                auto m=scene->findMaterial(o.material);
                return o.lamp.has_value()||o.kind=="sphr"||o.kind=="hfld"||
                    (weather&&m&&(m->surface.level[Surface::Reflect]>0||m->surface.level[Surface::Transparent]>0));
            }));
            auto info=!supported?std::string("There are no active GPU passes for this scene."):
                viewport.hardware?preview::info():std::string("CPU selected");
            info+="\n\nSpace plays or pauses cloud motion. V switches between volume and sheet rendering. F9 toggles the still preview. F7 changes the backend. Bitmap filtering runs with geometry. The CPU evaluates procedural pigments.";
            MessageBoxA(win,info.c_str(),"Preview rendering",MB_OK);return;
        }
        if(command==FilterPics){
            viewport.smoothMaps=!viewport.smoothMaps;
            auto objMenu=GetSubMenu(GetMenu(win),2);
            auto viewMenu=GetSubMenu(objMenu,GetMenuItemCount(objMenu)-1);
            CheckMenuItem(viewMenu,FilterPics,MF_BYCOMMAND|(viewport.smoothMaps?MF_CHECKED:MF_UNCHECKED));
            if(rendered)rendered=renderPreview();
            InvalidateRect(win,nullptr,FALSE);return;
        }
        if(command==GpuMode){
            viewport.hardware=!viewport.hardware;
            auto objMenu=GetSubMenu(GetMenu(win),2);
            auto viewMenu=GetSubMenu(objMenu,GetMenuItemCount(objMenu)-1);
            CheckMenuItem(viewMenu,GpuMode,MF_BYCOMMAND|(viewport.hardware?MF_CHECKED:MF_UNCHECKED));
            rendered.reset();InvalidateRect(win,nullptr,FALSE);return;
        }
        if((command==ExportPreview||command==ExportDocument||command==ExportClouds)&&scene){
            if(command==ExportClouds&&(!weather||viewport.clouds.frame()==0)){
                MessageBoxW(win,L"Move the time marker to the last frame to export. Frames start at zero.",L"Cloud animation",MB_OK);return;
            }
            wchar_t path[32768]{};
            OPENFILENAMEW spec{sizeof(spec)};
            spec.hwndOwner=win;spec.lpstrFile=path;spec.nMaxFile=DWORD(std::size(path));
            spec.lpstrFilter=L"PNG image\0*.png\0\0";spec.lpstrDefExt=L"png";
            spec.lpstrTitle=command==ExportClouds?L"Choose a prefix for 640 x 480 cloud frames from zero to the current time":command==ExportDocument?L"Render at document size to a new PNG":L"Save preview as a new PNG";
            spec.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST;
            if(GetSaveFileNameW(&spec)){
                if(command==ExportClouds){
                    sequence(path,1+viewport.clouds.frame(),CloudState::fps,0.,false,win);
                }else if(command==ExportDocument){
                    auto image=viewport.renderDocument(*scene,weather?&*weather:nullptr);
                    writePng(path,image);
                }else {auto previewImage=renderPreview();writePng(path,previewImage);}
            }
            return;
        }
        if(command==PreviewFrame&&scene){
            if(rendered)rendered.reset();
            else rendered=renderPreview();
            InvalidateRect(win,nullptr,FALSE);return;
        }
        if(command!=About)rendered.reset();
        if(command==About){
            MessageBoxW(win,L"8ryce native x64   v0.14\n\nBR7 wireframe reconstruction. Drag a line to move, drag a black grip to scale. Right-drag to orbit, middle-drag to pan. F fits the document, Home restores its camera.\n\nA opens attributes, M opens Materials Lab. Ctrl+I imports an OBJ. Shift-click the wireframes and press Ctrl+G to group. Ctrl+U ungroups. A sets Boolean roles. In Materials Lab choose Load Picture from a Diffuse color cell. Click a picture to replace it or a procedural texture to edit it. Shift+M assigns a preset and Ctrl+D duplicates. Delete removes the selection. E or Ctrl+E opens Light Lab for a light and the Terrain Editor for terrain. F9 shows the render preview. Ctrl+Shift+P saves a preview PNG. Ctrl+Shift+R renders a document-size PNG. See Help for the GPU status. K opens Sky Lab. Space plays cloud motion. V toggles volumetric clouds. Drag the timeline to scrub. Ctrl+H and Ctrl+L edit high and low cloud textures. Ctrl+K stores a Camera or Director view. Save Copy writes a new BR7. Some original controls are artwork only.",L"8ryce",MB_OK);return;
        }
        if(command==NewDoc){
            if(unsaved&&!confirmLoss(win))return;
            load(examples()/"Default.br7");file="Untitled.br7";index=0;
        }
        if(command==Open){
            if(unsaved&&!confirmLoss(win))return;
            auto p=chooseScene(win,false);if(!p.empty())load(p);
        }
        if(!scene)return;
        if(command==Save){

            auto p=chooseScene(win,true);
            if(!p.empty()){
                scene->saveCopy(p);file=p;remember();
                MessageBoxW(win,p.filename().c_str(),L"New BR7 copy verified",MB_OK);
            }
        }
        if(command==HighCloud||command==LowCloud){
            const size_t layer=command==LowCloud?1:0;
            Texture draft=scene->cloud(layer);
            DeepEditor panel(*scene,data,draft);
            labOpen=true;InvalidateRect(win,nullptr,FALSE);UpdateWindow(win);
            try{panel.show(win);}
            catch(...){labOpen=false;InvalidateRect(win,nullptr,FALSE);throw;}
            labOpen=false;scene->setCloud(layer,draft);
        }
        if(command>=OpenSky&&command<=OpenAir){
            SkyLab panel(*scene,data,command-OpenSky,viewport);
            labOpen=true;InvalidateRect(win,nullptr,FALSE);UpdateWindow(win);
            try{panel.show(win);}
            catch(...){labOpen=false;InvalidateRect(win,nullptr,FALSE);throw;}
            labOpen=false;
        }
        if(command==ImportOBJ)importMesh(win);
        if(command==MakeGroup)scene->group();
        if(command==BreakGroup)scene->ungroup();
        if(command>=Neutral&&command<=IntersectRole){
            constexpr Id roles[]={0,8,16,32};
            scene->booleanRole(roles[command-Neutral]);
        }
        if(command>=CreateTool)create(command-CreateTool);
        if(command==Duplicate)scene->duplicate();
        if(command==Erase)scene->erase();
        if(scene->selection){
            if(command==Attrs)Attributes(*scene,data).show(win);
            if(scene->active().children&&(command==Materials||command==QuickMaterial))
                throw std::runtime_error("Ungroup first (Ctrl+U), then select a member to edit its material.");
            if(scene->active().lamp&&(command==LocalLab||command==Sculpt||command==Materials||command==QuickMaterial)){
                if(!scene->flat())throw std::runtime_error("Light Lab requires a fully decoded scene.");
                LightLab panel(*scene,data,viewport,weather?&*weather:nullptr);
                labOpen=true;InvalidateRect(win,nullptr,FALSE);UpdateWindow(win);
                try{panel.show(win);}
                catch(...){labOpen=false;InvalidateRect(win,nullptr,FALSE);throw;}
                labOpen=false;
            }else if(command==Materials){
                MaterialLab panel(*scene,data,materialClipboard);panel.hardware=viewport.hardware;
                labOpen=true;InvalidateRect(win,nullptr,FALSE);UpdateWindow(win);
                try{panel.show(win);}
                catch(...){labOpen=false;InvalidateRect(win,nullptr,FALSE);throw;}
                labOpen=false;
            }
            if(command==QuickMaterial&&!scene->active().lamp)material(win);
            if(command==Land){
                auto pose=scene->active().pose;
                pose[10]-=Viewport::baseY(scene->active());scene->transform(pose);
            }
            if(command==Sculpt&&scene->active().side)TerrainPanel(*scene,data).show(win);
        }
        if(command==RecordView)v.record(*scene);
        if(command==Undo||command==Redo){
            auto cameras=scene->cameras;int oldView=scene->view;
            if(scene->step(command==Redo)&&(oldView!=scene->view||scene->cameras!=cameras))v.reset(*scene,scene->view);
        }
        if((command>=OpenSky&&command<=OpenAir)||(weather&&(command==Undo||command==Redo||command==HighCloud||command==LowCloud)))
            weather=scene->weather();
        if(command==Next||command==Prev)scene->cycle(command==Prev);
        if(command==Home)v.reset(*scene,scene->view);
        if(command==Fit){
            v.zoom=std::clamp(std::min((area().width()-16.)/scene->width,(area().height()-16.)/scene->height),.01,32.);
            v.offsetX=v.offsetY=0;
        }
        if(command==ZoomIn||command==ZoomOut)zoom(command==ZoomIn?1.25:.8,(area().left+area().right)/2,(area().top+area().bottom)/2);
        if(command>=Cam&&command<=Cam+7)v.reset(*scene,command-Cam);
        if(command==Wire)viewport.density=(viewport.density+1)%4;
        if(command==Shadows)viewport.shadows=!viewport.shadows;
        if(command==Paper)viewport.paper=(viewport.paper+1)%6;
        if(command==EditObject && scene->selection)index=1;
        viewFrame();caption(win);InvalidateRect(win,nullptr,FALSE);
    }
    void key(HWND win,int k){
        if(drag!=Drag::None){if(k==VK_ESCAPE)ReleaseCapture();return;}
        bool ctrl=GetKeyState(VK_CONTROL)<0;
        if(k==VK_SHIFT||k==VK_CONTROL||k==VK_MENU)return;
        if(!ctrl&&k==VK_SPACE){change(win,PlayClouds);return;}
        if(!ctrl&&k=='V'){change(win,VolumeMode);return;}
        if(!ctrl&&(k==VK_OEM_COMMA||k==VK_OEM_PERIOD)){timeCommand(win,k==VK_OEM_COMMA?PrevCloud:NextCloud);return;}
        clock.pause(win);
        if(k=='R'&&ctrl&&GetKeyState(VK_SHIFT)<0){change(win,ExportDocument);return;}
        if(k=='P'&&ctrl&&GetKeyState(VK_SHIFT)<0){change(win,ExportPreview);return;}
        if(k==VK_F9){change(win,PreviewFrame);return;}
        if(k==VK_F8){change(win,GpuInfo);return;}
        if(k==VK_F7){change(win,GpuMode);return;}
        if(rendered){
            rendered.reset();InvalidateRect(win,nullptr,FALSE);
            if(k==VK_ESCAPE)return;
        }
        if(k>=VK_F1&&k<=VK_F3){index=k-VK_F1;InvalidateRect(win,nullptr,FALSE);return;}
        if(ctrl){
            int c=k=='G'?MakeGroup:k=='U'?BreakGroup:k=='I'?ImportOBJ:k=='E'?Sculpt:k=='H'?HighCloud:k=='L'?LowCloud:k=='M'?Materials:k=='K'?RecordView:k=='N'?NewDoc:k=='D'?Duplicate:k=='O'?Open:k=='S'?Save:k=='Z'?Undo:k=='Y'?Redo:0;
            if(c)change(win,c);
            return;
        }
        if(!scene)return;
        if(k==VK_ESCAPE)scene->selection=false;
        if(scene->selection&&(k==VK_LEFT||k==VK_RIGHT||k==VK_UP||k==VK_DOWN)){
            auto pose=scene->active().pose;
            int step=GetKeyState(VK_SHIFT)<0?10:1;
            auto shift=viewport.view.drag({pose[9],pose[10],pose[11]},
                k==VK_LEFT?-step:k==VK_RIGHT?step:0,k==VK_UP?-step:k==VK_DOWN?step:0);
            pose[9]+=shift.x;pose[10]+=shift.y;pose[11]+=shift.z;
            scene->transform(pose);caption(win);
        }
        if(k==VK_TAB)change(win,GetKeyState(VK_SHIFT)<0?Prev:Next);
        if(k==VK_HOME)change(win,Home);
        if(k=='F')change(win,Fit);
        if(k=='K')change(win,OpenSky);
        if(k>='0'&&k<='7')change(win,Cam+k-'0');
        if(k==VK_ADD||k==VK_OEM_PLUS)change(win,ZoomIn);
        if(k==VK_SUBTRACT||k==VK_OEM_MINUS)change(win,ZoomOut);
        if(k=='W')change(win,Wire);
        if(k=='A')change(win,Attrs);
        if(k=='M')change(win,GetKeyState(VK_SHIFT)<0?QuickMaterial:Materials);
        if(k=='E')change(win,Sculpt);
        if(k=='L')change(win,Land);
        if(k==VK_DELETE||k==VK_BACK)change(win,Erase);
        InvalidateRect(win,nullptr,FALSE);
    }
    Image renderPreview(){
        if(!scene)throw std::runtime_error("Open a BR7 scene first.");
        return viewport.nano(*scene,weather?&*weather:nullptr,false,nullptr,8);
    }
    Image frame(int w,int h){
        width=w;height=h;
        Image out{w,h,std::vector<Id>(size_t(w)*h,0xff888b7b)};
        if(rendered){
            auto a=area();
            for(int y=std::max(0,a.top);y<std::min(h,a.bottom);y++)
                std::fill(out.pixels.begin()+y*w+std::clamp(a.left,0,w),
                          out.pixels.begin()+y*w+std::clamp(std::max(a.left,a.right),0,w),0xff191919u);
            out.draw(*rendered,(a.left+a.right-rendered->width)/2,(a.top+a.bottom-rendered->height)/2);
        }else viewport.draw(out,area(),scene.get());
        for(int y=0;y<h;y++)std::fill_n(out.pixels.data()+size_t(y)*w,std::min(w,140),0xfffcfcfc);
        out.draw(palettes[index]->compose(),140,0);
        out.draw(palettes[3]->compose(),0,0);
        if(rendered){
            // Reuse the displayed 640 x 480 frame. Painting a menu should
            // never dispatch another lighting pass over the navigator.
            Image thumb{80,60,std::vector<Id>(4800)};
            for(int y=0;y<60;y++)for(int x=0;x<80;x++){
                unsigned red=0,green=0,blue=0;
                for(int j=0;j<8;j++)for(int i=0;i<8;i++){
                    Id col=rendered->pixels[(8*y+j)*rendered->width+8*x+i];
                    red+=(col>>16)&255;green+=(col>>8)&255;blue+=col&255;
                }
                thumb.pixels[y*80+x]=0xff000000u|((red/64)<<16)|((green/64)<<8)|(blue/64);
            }
            out.draw(thumb,30,19);
        }else if(scene)out.draw(viewport.nano(*scene,weather?&*weather:nullptr),30,19);
        for(int k=1;k<=7;++k)if(slots[k])out.draw(fullDot,8,10+9*k);
        int y=h-398;
        out.draw(display.at(1),w-20,y);
        out.draw(display.at(4),w-20,y+294);
        for(int j=134;j<140;j++)if(y+j>=0)
            for(int i=6;i<=10;i++)out.pixels[size_t(y+j)*w+w-20+i]=0xffef0000;
        for(auto [id,top]:std::initializer_list<std::pair<int,int>>{{100,306},{110,322},{120,338}}){
            out.draw(display.at(id+(hot==id?1:0)),w-21,y+top);
        }
        int line=h-38;
        out.draw(time.at(6),140,line);
        for(int x=456;x<w-152;++x)out.draw(time.at(7),x,line);
        out.draw(time.at(8),w-152,line);
        for(int x=146;x<w-36;x+=9)for(int j=10;j<=14;j++)
            if(line+j>=0)out.pixels[size_t(line+j)*w+x]=0xffaaaa9f;
        out.draw(time.at(120),w-54,line);
        int head=144+(w-207)*viewport.clouds.frame()/CloudState::last;
        out.draw(time.at(drag==Drag::Scrub?11:10),head,line+7);
        for(int j=std::max(0,line+17);j<h;++j)if(w>140)
            std::fill_n(out.pixels.data()+size_t(j)*w+140,w-140,0xfffcfcfc);
        out.draw(time.at(9),w-500,line+17);
        out.draw(time.at(501),w-602,line+15);
        out.draw(time.at(601),w-157,line+15);
        if(weather){
            out.draw(time.at(20),148,line+21);
            out.draw(time.at(30),168,line+21);
            out.draw(time.at(clock.playing?52:50),188,line+21);
            out.draw(time.at(60),210,line+21);
            out.draw(time.at(70),230,line+21);
        }
        out.draw(time.at(180),w-21,line+16);
        return out;
    }
    void bottom(int x){
        if(!scene)return;
        int i=x-width+157;
        if(i>=3&&i<=101){
            if(i<22)scene->select(0);
            else if(i<41)scene->cycle(true);
            else if(i>=83)scene->select(scene->shapes().size()-1);
            else if(i>=63)scene->cycle(false);
            return;
        }
        i=x-width+602;
        std::string kind=i>=21&&i<42?"plne":i>=42&&i<60?"hfld":i>=118&&i<132?"sphr":i>=132&&i<148?"toru":i>=148&&i<162?"cylr":i>=162&&i<177?"cube":i>=177&&i<192?"pyra":i>=192&&i<207?"cone":i>=207&&i<221?"circ":i>=221&&i<234?"sqre":"";
        if(kind.empty())return;
        auto& list=scene->shapes();
        for(size_t j=1;j<=list.size();j++){
            size_t k=(j+scene->index())%list.size();
            if(list[k].kind==kind){scene->select(k);return;}
        }
    }
    void down(HWND win,int x,int y,UINT button){
        if(drag!=Drag::None)return;
        if(button==WM_LBUTTONDOWN&&transport(win,x,y))return;
        clock.pause(win);cloudHandle=0;
        if(rendered){
            rendered.reset();InvalidateRect(win,nullptr,FALSE);
            if(area().contains(x,y)||(x>=49&&x<88&&y>=373&&y<415))return;
        }
        px=x;py=y;beforeView=viewport.view;
        if(scene&&scene->selection)beforePose=scene->active().pose;
        if(button==WM_MBUTTONDOWN&&scene)drag=Drag::Pan;
        else if(button==WM_RBUTTONDOWN&&scene&&area().contains(x,y))drag=Drag::Orbit;
        else if(button!=WM_LBUTTONDOWN)return;
        else if(x<140||y<80){
            bool left=x<140;
            bx=left?0:140;by=0;
            if(!left && y<20 && x<380){
                index=x<220?0:x<277?1:2;
            }else{
                auto& p=*palettes[left?3:index];
                if(p.press(x-bx,y)){
                    pressedAt=GetTickCount64();altCreate=GetKeyState(VK_MENU)<0;
                    drag=Drag::Palette;held=&p;
                    if(scene&&left){
                        if(y>=276&&y<360&&x>=26&&x<110)drag=Drag::Orbit;
                        else if(y>=265&&y<281&&x>=20&&x<36)drag=Drag::Bank;
                        else if(y>=265&&y<281&&x>=99&&x<115)drag=Drag::Lens;
                        else if(y>=219&&y<267&&x>=32&&x<104)drag=Drag::Ground;
                        else if(y>=172&&y<234&&x<67)drag=Drag::Dolly;
                        else if(y>=172&&y<234&&x<129)drag=Drag::Slide;
                    }else if(scene && scene->selection && index==1 && !p.capturedHandle().empty()){
                        handle=p.capturedHandle();drag=Drag::Edit;
                    }
                }
            }
        }else if(y>=height-38)bottom(x);
        else if(x>=width-20){
            int dy=y-height+398;
            if(dy>=338 && scene)drag=Drag::Pan;
            else if(dy>=306)change(win,dy<322?ZoomIn:ZoomOut);
            else if(dy>=88&&dy<=98)change(win,Paper);
            else if(dy>=189&&dy<=199)change(win,Shadows);
            else if(dy>=233&&dy<=246)change(win,Wire);
            else if(dy>=167&&dy<=177)viewport.dark=!viewport.dark;
        }else if(scene){
            if(scene->selection)for(size_t j=0;j<viewport.buttons.size();j++)if(viewport.buttons[j].contains(x,y)){
                auto id=viewport.buttonIds[j];
                if(id==3)change(win,MakeGroup);
                if(id==4)change(win,BreakGroup);
                if(id==1)change(win,Attrs);
                if(id==0)change(win,Materials);
                if(id==6)change(win,Land);
                if(id==2)change(win,(scene->active().side||scene->active().lamp)?Sculpt:EditObject);
                return;
            }
            if(scene->selection&&GetKeyState(VK_SHIFT)>=0)for(auto& r:viewport.grips)if(r.contains(x,y)){drag=Drag::Scale;break;}
            if(drag==Drag::None){
                int id=viewport.pick(x,y);
                if(GetKeyState(VK_SHIFT)<0){
                    if(id>=0)scene->toggle(size_t(id));
                    InvalidateRect(win,nullptr,FALSE);return;
                }
                scene->select(size_t(id));
                if(id>=0){beforePose=scene->active().pose;drag=Drag::Move;}
            }
        }
        if(drag!=Drag::None)SetCapture(win);
        InvalidateRect(win,nullptr,FALSE);
    }
    void hover(HWND win,int x,int y){
        int nextHot=-1;
        std::wstring nextHint,nextDetail;
        if(weather&&x>=140&&y>=height-38&&y<height&&(y<height-21||x<250)){
            nextHint=L"Clouds";
            nextDetail=y<height-21?L"Scrub time":x<168?L"Start":x<188?L"Previous frame":x<210?
                (clock.playing?L"Pause":L"Play"):x<230?L"Next frame":L"End";
        }else if(x>=width-21&&y>=80&&y<height-38){
            int dy=y-height+398;
            nextHot=dy>=338?120:dy>=322?110:dy>=306?100:-1;
            nextHint=L"Display";
            nextDetail=nextHot==120?L"Pan":nextHot==110?L"Zoom Out":nextHot==100?L"Zoom In":dy>=270?L"Display Modes":dy>=233?L"Wireframe Resolution":dy>=189?L"Wireframe Shadows":dy>=167?L"Depth Cue":L"Background";
        }else if(x>=0&&y>=0&&(x<140||y<80)){
            bool left=x<140;
            auto& p=*palettes[left?3:index];
            for(const auto& c:p.items())if(c.bounds.contains(left?x:x-140,y) && !c.normal.empty() && c.id>1){
                nextHint=titles[left?3:index];
                nextDetail=std::wstring(c.name.begin(),c.name.end());
                if(!nextDetail.empty())nextDetail[0]=wchar_t(towupper(nextDetail[0]));
            }
        }else if(scene&&viewport.inside(x,y)){
            auto id=viewport.pick(x,y);
            if(id>=0){
                auto& s=scene->shapes()[id].name;
                nextHint=L"Object";nextDetail=std::wstring(s.begin(),s.end());
            }
        }
        bool redraw=hot!=nextHot||hint!=nextHint||detail!=nextDetail;
        hot=nextHot;hint=nextHint;detail=nextDetail;
        redraw|=palettes[index]->move(y<80?x-140:-1,y);
        redraw|=palettes[3]->move(x<140?x:-1,y);
        if(redraw)InvalidateRect(win,nullptr,FALSE);
    }
    bool editing()const{return drag==Drag::Edit||drag==Drag::Scale||drag==Drag::Move;}
    void motion(HWND win,int x,int y){
        if(drag==Drag::None){hover(win,x,y);return;}
        if(drag==Drag::Scrub){
            int n=CloudClock::scrub(x,157,width-50);
            if(n!=viewport.clouds.frame()){viewport.clouds.seek(n);showCloudFrame(win);}
            return;
        }
        int dx=x-px,dy=y-py;
        if(held)held->move(x-bx,y-by);
        auto& v=viewport.view;
        v=beforeView;
        if(drag==Drag::Pan)v.pan(dx,dy);
        if(drag==Drag::Orbit)v.rotate(dx*.008,-dy*.008);
        if(drag==Drag::Bank)v.rotate(0,0,dx*.008);
        if(drag==Drag::Lens)v.focal=std::clamp(beforeView.focal*std::exp2((dx-dy)/120.),.001,1e8);
        if(drag==Drag::Slide)v.eye=v.eye+v.right*(dx/60.)-v.up*(dy/60.);
        if(drag==Drag::Ground)v.eye=v.eye+v.right*(dx/60.)-v.forward*(dy/60.);
        if(drag==Drag::Dolly)v.eye=v.eye+v.forward*(dx/60.)-v.up*(dy/60.);
        if(scene && editing()){
            auto pose=beforePose;
            if(drag==Drag::Move){
                auto shift=v.drag({pose[9],pose[10],pose[11]},dx,dy);
                pose[9]+=shift.x;pose[10]+=shift.y;pose[11]+=shift.z;
            }else{
                scene->preview(beforePose);
                int delta=std::abs(dx)>=std::abs(dy)?dx:-dy;
                scene->evaluate(drag==Drag::Scale?"resize all":handle,delta,pose);
            }
            scene->preview(pose);
            auto title=describe(*scene);SetWindowTextW(win,title.c_str());
        }
        InvalidateRect(win,nullptr,FALSE);
    }
    void end(HWND win,int x,int y,bool commit){
        if(drag==Drag::None)return;
        if(drag==Drag::Scrub){
            if(commit)motion(win,x,y);
            else{viewport.clouds.seek(beforeScrub);showCloudFrame(win);}
            drag=Drag::None;if(GetCapture()==win)ReleaseCapture();
            InvalidateRect(win,nullptr,FALSE);return;
        }
        if(commit)motion(win,x,y);
        if(scene&&editing()){
            auto pose=scene->active().pose;
            scene->preview(beforePose);
            if(commit)scene->transform(pose);
        }
        if(!commit)viewport.view=beforeView;
        Action a;
        bool left=held==palettes[3].get();
        bool click=held&&commit&&drag==Drag::Palette&&held->release(x-bx,y-by,a);
        if(held)held->cancel();
        held=nullptr;drag=Drag::None;
        if(GetCapture()==win)ReleaseCapture();
        if(scene&&click&&!left&&index==0){
            if(a.id==20&&!altCreate){
                int choice=21;
                if(GetTickCount64()-pressedAt>=420){
                    HMENU options=CreatePopupMenu();
                    AppendMenuW(options,0,21,L"Surface");
                    AppendMenuW(options,0,20,L"Volume");
                    POINT point{x,y};ClientToScreen(win,&point);
                    choice=TrackPopupMenu(options,TPM_RETURNCMD|TPM_NONOTIFY,point.x,point.y,0,win,nullptr);
                    DestroyMenu(options);
                }
                if(choice)create(choice);
            }else create(a.id);
        }
        if(scene&&click&&!left&&index==2){
            switch(a.id){
            case 30:case 90:case 260:case 270:change(win,OpenSky);break;
            case 40:case 50:change(win,OpenAir);break;
            case 60:case 70:case 80:change(win,OpenCloud);break;
            }
        }
        if(scene&&click&&!left&&index==2&&a.id==230){
            HMENU clouds=CreatePopupMenu();
            AppendMenuW(clouds,0,OpenSky,L"Sky Lab...\tK");
            AppendMenuW(clouds,0,OpenCloud,L"Cloud Cover...");
            AppendMenuW(clouds,0,OpenAir,L"Atmosphere...");
            AppendMenuW(clouds,MF_SEPARATOR,0,nullptr);
            AppendMenuW(clouds,0,HighCloud,L"High cloud texture...\tCtrl+H");
            AppendMenuW(clouds,0,LowCloud,L"Low cloud texture...\tCtrl+L");
            POINT p{x,y};ClientToScreen(win,&p);
            int cmd=TrackPopupMenu(clouds,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,win,nullptr);
            DestroyMenu(clouds);if(cmd)change(win,cmd);
        }
        if(scene&&click&&left){
            if(a.id==12||a.id==14)change(win,PreviewFrame);
            else if(a.id==3)change(win,Cam+(a.column==0?7:(a.column-1)%8));
            else if(a.id>=15&&a.id<=22){
                auto& slot=slots[a.id-15];
                if(GetKeyState(VK_SHIFT)<0||!slot)slot=viewport.view;
                else viewport.view=*slot;
            }
        }
        viewFrame();caption(win);InvalidateRect(win,nullptr,FALSE);
    }
};
void paintText(HDC dc,Host& host){
    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(60,60,60));
    auto label=[&](std::wstring str,int y,int size){
        if(str.empty())return;
        HFONT font=CreateFontW(-size,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Arial");
        HGDIOBJ prior=SelectObject(dc,font);
        RECT r{1,y,139,y+size+4};
        DrawTextW(dc,str.c_str(),-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        SelectObject(dc,prior);DeleteObject(font);
    };
    if(host.height>=490){
        if(host.hint.empty()&&host.scene){
            auto& scene=*host.scene;
            if(scene.selection){
                auto& name=scene.active().name;
                label(std::wstring(name.begin(),name.end()),host.height-50,14);
            }
            auto size=scene.shapes().size();
            label(std::to_wstring(size)+(size==1?L" editable object":L" editable objects"),host.height-34,12);
        }else{
            label(host.hint,host.height-59,22);
            label(host.detail,host.height-35,12);
        }
        label(CloudClock::timecode(host.viewport.clouds),host.height-17,12);
    }
}
HMENU menus(){
    HMENU bar=CreateMenu();
    auto menu=[&](const wchar_t* name){
        HMENU sub=CreatePopupMenu();
        AppendMenuW(bar,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),name);return sub;
    };
    auto file=menu(L"&File");AppendMenuW(file,0,NewDoc,L"&New\tCtrl+N");AppendMenuW(file,0,Open,L"&Open...\tCtrl+O");AppendMenuW(file,0,Save,L"Save &Copy...\tCtrl+S");
    AppendMenuW(file,0,ImportOBJ,L"&Import Object...\tCtrl+I");
    AppendMenuW(file,0,ExportDocument,L"Render document to PNG...\tCtrl+Shift+R");
    AppendMenuW(file,0,ExportPreview,L"Save preview &PNG...\tCtrl+Shift+P");
    AppendMenuW(file,0,ExportClouds,L"Save cloud frames to current time...");
    AppendMenuW(file,MF_SEPARATOR,0,nullptr);AppendMenuW(file,0,Quit,L"E&xit\tAlt+F4");
    auto edit=menu(L"&Edit");AppendMenuW(edit,0,Undo,L"&Undo\tCtrl+Z");AppendMenuW(edit,0,Redo,L"&Redo\tCtrl+Y");
    AppendMenuW(edit,MF_SEPARATOR,0,nullptr);
    AppendMenuW(edit,0,Duplicate,L"&Duplicate\tCtrl+D");AppendMenuW(edit,0,Erase,L"&Delete\tDel");
    auto obj=menu(L"&Objects");
    auto make=CreatePopupMenu();for(auto& t:createTools)AppendMenuW(make,0,CreateTool+t.id,t.name);
    AppendMenuW(make,0,CreateTool+21,L"Cloud Plane");
    AppendMenuW(obj,MF_POPUP,reinterpret_cast<UINT_PTR>(make),L"&Create");
    AppendMenuW(obj,0,MakeGroup,L"&Group\tCtrl+G");AppendMenuW(obj,0,BreakGroup,L"&Ungroup\tCtrl+U");
    auto booleanMenu=CreatePopupMenu();
    AppendMenuW(booleanMenu,0,Neutral,L"Neutral");
    AppendMenuW(booleanMenu,0,Positive,L"Positive");
    AppendMenuW(booleanMenu,0,Negative,L"Negative");
    AppendMenuW(booleanMenu,0,IntersectRole,L"Intersect");
    AppendMenuW(obj,MF_POPUP,reinterpret_cast<UINT_PTR>(booleanMenu),L"Boolean");
    AppendMenuW(obj,0,Attrs,L"&Attributes...\tA");AppendMenuW(obj,0,Materials,L"&Materials Lab...\tM");
    AppendMenuW(obj,0,QuickMaterial,L"Assign material...\tShift+M");
    AppendMenuW(obj,0,Sculpt,L"Terrain &Editor...\tE");
    AppendMenuW(obj,0,LocalLab,L"&Light Lab...\tCtrl+E");
    AppendMenuW(obj,0,Land,L"Land\tL");
    auto weather=CreatePopupMenu();
    AppendMenuW(weather,0,OpenSky,L"&Sky Lab...\tK");
    AppendMenuW(weather,0,OpenCloud,L"&Cloud Cover...");
    AppendMenuW(weather,0,OpenAir,L"&Atmosphere...");
    AppendMenuW(weather,MF_SEPARATOR,0,nullptr);
    AppendMenuW(weather,0,HighCloud,L"&High cloud texture...\tCtrl+H");
    AppendMenuW(weather,0,LowCloud,L"&Low cloud texture...\tCtrl+L");
    AppendMenuW(obj,MF_POPUP,reinterpret_cast<UINT_PTR>(weather),L"Sky && Fog");
    AppendMenuW(obj,MF_SEPARATOR,0,nullptr);
    AppendMenuW(obj,0,Next,L"Next\tTab");AppendMenuW(obj,0,Prev,L"Previous\tShift+Tab");AppendMenuW(obj,0,EditObject,L"Edit palette\tF2");
    auto view=CreatePopupMenu();
    AppendMenuW(view,0,PreviewFrame,L"Render preview\tF9");
    AppendMenuW(view,MF_CHECKED,GpuMode,L"Use GPU for rendering\tF7");
    AppendMenuW(view,0,FilterPics,L"Bilinear picture filtering");
    AppendMenuW(view,MF_CHECKED,VolumeMode,L"Volumetric clouds\tV");
    AppendMenuW(view,0,PlayClouds,L"Play or pause clouds\tSpace");
    AppendMenuW(view,0,FirstCloud,L"Go to start");
    AppendMenuW(view,0,PrevCloud,L"Previous frame\t,");
    AppendMenuW(view,0,NextCloud,L"Next frame\t.");
    AppendMenuW(view,0,LastCloud,L"Go to end");
    AppendMenuW(view,0,RecordView,L"Record Camera or Director\tCtrl+K");
    AppendMenuW(view,0,Home,L"Restore document camera\tHome");AppendMenuW(view,0,Fit,L"Fit document\tF");
    AppendMenuW(view,0,Wire,L"Wireframe resolution\tW");AppendMenuW(view,0,Shadows,L"Toggle shadows");
    AppendMenuW(view,MF_SEPARATOR,0,nullptr);
    int i=Cam;for(auto name:{L"Camera",L"Top",L"Right",L"Front",L"Left",L"Back",L"Bottom",L"Director"})AppendMenuW(view,0,i++,name);
    AppendMenuW(obj,MF_POPUP,reinterpret_cast<UINT_PTR>(view),L"View");
    AppendMenuW(bar,MF_GRAYED,0,L"Links");
    auto help=menu(L"&Help");
    AppendMenuW(help,0,About,L"Editor controls");
    AppendMenuW(help,0,GpuInfo,L"Preview rendering status\tF8");
    return bar;
}
LRESULT CALLBACK dispatch(HWND win,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_NCCREATE){
        auto create=reinterpret_cast<CREATESTRUCTW*>(l);
        SetWindowLongPtrW(win,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto ptr=reinterpret_cast<Host*>(GetWindowLongPtrW(win,GWLP_USERDATA));
    if(!ptr)return DefWindowProcW(win,msg,w,l);
    auto& host=*ptr;
    int x=GET_X_LPARAM(l),y=GET_Y_LPARAM(l);
    try{
        if(host.job){
            if(msg==WM_CLOSE)host.finishExport(win);
            else if(msg==WM_KEYDOWN&&w==VK_ESCAPE){host.finishExport(win);return 0;}
            else if(msg==WM_COMMAND||msg==WM_KEYDOWN||msg==WM_MOUSEWHEEL||
                    (msg>=WM_MOUSEFIRST&&msg<=WM_MOUSELAST))return 0;
        }
        switch(msg){
        case WM_TIMER:
            if(w==Host::exportTimer)host.saveFrame(win);
            else if(w==CloudClock::timer)host.clockTick(win);
            return 0;
        case WM_INITMENU:host.clock.pause(win);InvalidateRect(win,nullptr,FALSE);break;
        case WM_GETMINMAXINFO:reinterpret_cast<MINMAXINFO*>(l)->ptMinTrackSize={880,596};return 0;
        case WM_ERASEBKGND:return 1;
        case WM_SIZE:InvalidateRect(win,nullptr,FALSE);return 0;
        case WM_PAINT:{
            RECT r{};GetClientRect(win,&r);
            PAINTSTRUCT paint{};auto dc=BeginPaint(win,&paint);
            if(host.labOpen)FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
            else if(r.right>=160&&r.bottom>=120){
                try{
                    auto img=host.frame(r.right,r.bottom);
                    BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
                    bi.bmiHeader.biWidth=img.width;bi.bmiHeader.biHeight=-img.height;
                    bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=32;bi.bmiHeader.biCompression=BI_RGB;
                    SetDIBitsToDevice(dc,0,0,img.width,img.height,0,0,0,img.height,img.pixels.data(),&bi,DIB_RGB_COLORS);
                    paintText(dc,host);
                }catch(...){EndPaint(win,&paint);throw;}
            }
            EndPaint(win,&paint);return 0;
        }
        case WM_MOUSEMOVE:{
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,win,0};TrackMouseEvent(&track);
            host.motion(win,x,y);return 0;
        }
        case WM_MOUSELEAVE:if(host.drag==Drag::None)host.hover(win,-1,-1);return 0;
        case WM_MOUSEWHEEL:{
            POINT p{x,y};ScreenToClient(win,&p);
            if(host.drag==Drag::None){host.zoom(std::pow(1.2,GET_WHEEL_DELTA_WPARAM(w)/120.),p.x,p.y);InvalidateRect(win,nullptr,FALSE);}return 0;
        }
        case WM_LBUTTONDOWN:case WM_RBUTTONDOWN:case WM_MBUTTONDOWN:host.down(win,x,y,msg);return 0;
        case WM_LBUTTONUP:case WM_RBUTTONUP:case WM_MBUTTONUP:host.end(win,x,y,true);return 0;
        case WM_CAPTURECHANGED:case WM_CANCELMODE:host.end(win,0,0,false);return 0;
        case WM_COMMAND:host.change(win,LOWORD(w));return 0;
        case WM_KEYDOWN:
            if((l&(1LL<<30))&&(w==VK_SPACE||w=='V'))return 0;
            host.key(win,int(w));return 0;
        case WM_CLOSE:
            host.clock.pause(win);
            host.end(win,0,0,false);
            if(!host.unsaved||confirmLoss(win))DestroyWindow(win);
            return 0;
        case WM_DESTROY:PostQuitMessage(0);return 0;
        }
    }catch(const std::exception& ex){host.clock.pause(win);host.finishExport(win);MessageBoxA(win,ex.what(),"8ryce",MB_ICONERROR);return 0;}
    return DefWindowProcW(win,msg,w,l);
}
int interactive(const fs::path& data,const fs::path& scene,bool windowed){

    Host host(data);
    if(!scene.empty())host.load(scene);
    WNDCLASSW c{};c.lpfnWndProc=dispatch;c.hInstance=GetModuleHandleW(nullptr);
    c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.lpszClassName=L"EightRyceNativeViewport";
    if(!RegisterClassW(&c))throw std::runtime_error("Could not register viewport window");
    auto win=CreateWindowW(c.lpszClassName,L"8ryce x64",WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT,CW_USEDEFAULT,1230,864,nullptr,menus(),c.hInstance,&host);
    if(!win)throw std::runtime_error("Could not open viewport window");
    // Load the user's icon from the private installation at runtime.
    HICON iconLarge=nullptr,iconSmall=nullptr;
    auto original=data.parent_path()/"Bryce.exe";
    if(fs::is_regular_file(original)&&ExtractIconExW(original.c_str(),0,&iconLarge,&iconSmall,1)>0){
        if(iconLarge)SendMessageW(win,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(iconLarge));
        if(iconSmall)SendMessageW(win,WM_SETICON,ICON_SMALL,reinterpret_cast<LPARAM>(iconSmall));
    }
    host.caption(win);ShowWindow(win,windowed?SW_SHOWNORMAL:SW_SHOWMAXIMIZED);UpdateWindow(win);
    MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
    if(iconLarge)DestroyIcon(iconLarge);
    if(iconSmall)DestroyIcon(iconSmall);
    return 0;
}
int workflow(const fs::path& data,const fs::path& dest){
    Host host(data);host.load(examples()/"Default.br7");
    auto& s=*host.scene;
    auto ensure=[](bool ok,const char* message){if(!ok)throw std::runtime_error(message);};
    ensure(s.flat()&&s.shapes().size()==1,"Default scene layout");
    s.select(0);
    ensure(s.erase()&&s.shapes().empty()&&s.step(false)&&!s.dirty(),"Delete or restore plane");
    int j=0;
    std::uint16_t hill=0;
    for(auto& t:createTools){
        auto& p=*host.palettes[0];
        auto it=std::find_if(p.items().begin(),p.items().end(),[&](auto& k){return k.id==Id(t.id);});
        ensure(it!=p.items().end(),"Missing primitive control");
        int x=(it->bounds.left+it->bounds.right)/2,y=(it->bounds.top+it->bounds.bottom)/2;
        Action a;
        ensure(p.press(x,y)&&p.release(x,y,a)&&a.id==Id(t.id),"Unexpected Create palette hit");
        host.create(a.id);
        ensure(s.selection&&s.active().kind==t.kind,"Wrong object");
        std::cout<<s.active().name<<" ";
        if(t.id==20){
            auto volume=s.findMaterial(s.active().material);
            ensure(volume&&volume->surface.volume&&s.textures.contains(volume->surface.source[Surface::Density]),"Cloud volume");continue;
        }
        if(t.id==10){
            auto surface=s.findMaterial(s.active().material);
            ensure(surface&&surface->surface.level[Surface::Transparent]>0&&
                s.textures.contains(surface->surface.source[Surface::Bump]),"Water surface and wave link");
            continue;
        }
        if(t.id==30){ensure(s.erase(),"Remove plane");continue;}
        auto pose=s.active().pose;
        if(t.id==40){
            TerrainPanel panel(s,data);
            ensure(panel.actions.size()>=24,"Missing elevation actions");
            panel.fractal(true);
            panel.dab(267,236,1);panel.accept();
            auto mid=s.active().side/2*(s.active().side+1);
            hill=s.active().heights->at(mid);
            ensure(s.step(false)&&s.active().heights->at(mid)!=hill&&s.step(true),"Terrain history");
            pose[9]=4;pose[11]=4;pose[4]=1.85;pose[10]=1.85;}
        else{
            double x1=(j%4-1.5)*2.45,z1=-1.45-2.55*(j/4);
            pose[9]=(x1+z1)*.70710678118;pose[11]=(x1-z1)*.70710678118;++j;
        }
        s.transform(pose);
        if(t.id==150){
            auto m=std::find_if(s.materials.begin(),s.materials.end(),[](auto& m){return m.name=="Glass, Standard";});
            ensure(m!=s.materials.end(),"No glass");
            s.attributes("Glass Cube",pose,m->id);
        }
    }
    ensure(s.duplicate()&&s.erase()&&s.step(false)&&s.step(true),"Duplicate and history");
    s.select(6);
    s.saveCopy(dest);
    Scene check(dest);
    ensure(check.flat()&&check.shapes().size()==std::size(createTools)&&check.active().name=="Glass Cube","Scene readback");
    auto& water=check.shapes().at(1);
    auto link=check.findMaterial(water.material);
    ensure(water.kind=="plne"&&link&&check.textures.contains(link->surface.source[Surface::Bump]),"Water readback");
    auto& terrain=check.shapes().at(2);
    ensure(terrain.heights&&terrain.heights->at(terrain.side/2*(terrain.side+1))==hill,"Height field readback");
    Attributes attr(check,data);
    std::cout<<"\nWindows x64 | "<<check.shapes().size()<<" objects | "<<check.cameras.size()<<" cameras | "<<check.active().name<<" | BR7 graph saved and reopened\n";
    return 0;
}
int captureFrame(const fs::path& data,const fs::path& path,const fs::path& dest){
    Host host(data);host.load(path);
    auto frame=host.frame(1424,1070);
    auto& s=*host.scene;
    std::cout<<"Windows x64 | "<<s.width<<" x "<<s.height<<" | view "<<s.view<<" | "<<s.cameras.size()<<" cameras | selection "<<(s.selection?s.active().name:"none")<<"\n";
    for(auto& p:host.viewport.projected){
        auto& b=p.bounds;
        std::cout<<s.shapes()[p.object].name<<" | "<<p.count<<" segments | ";
        if(p.count)std::cout<<b.left-772<<","<<b.top-556<<" .. "<<b.right-773<<","<<b.bottom-557;
        std::cout<<"\n";
    }
    writePng(dest,frame);
    return 0;
}
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int){
    int argc=0;
    wchar_t** argv=CommandLineToArgvW(GetCommandLineW(),&argc);
    if(!argv)return 1;
    struct Arguments {wchar_t** p;~Arguments(){LocalFree(p);}} release{argv};
    bool audit=false,windowed=false,forceCpu=false,document=false,smoothMaps=false;
    try{
        fs::path path,dest,scene,copy,frame,edit,previewFile,meshFile;
        CloudState clouds;
        int frames=1;
        double rate=CloudState::fps;
        auto value=[](const wchar_t* input,double lo,double hi){
            wchar_t* end=nullptr;double n=std::wcstod(input,&end);
            if(end==input||*end||!(n>=lo&&n<=hi))throw std::runtime_error("Invalid animation parameter.");
            return n;
        };
        for(int i=1;i<argc;i++){
            std::wstring arg=argv[i];
            if(arg==L"--check-editor"&&i+1<argc){audit=true;edit=argv[++i];}
            else if(arg==L"--render"&&i+1<argc){audit=true;document=true;previewFile=argv[++i];}
            else if(arg==L"--preview"&&i+1<argc){audit=true;previewFile=argv[++i];}
            else if(arg==L"--cpu")forceCpu=true;
            else if(arg==L"--bilinear")smoothMaps=true;
            else if(arg==L"--sheets")clouds.volume=false;
            else if(arg==L"--time"&&i+1<argc)clouds.seconds=value(argv[++i],0,86400);
            else if(arg==L"--frames"&&i+1<argc){
                double n=value(argv[++i],1,10000);
                if(int(n)!=n)throw std::runtime_error("Frame count must be an integer.");
                frames=int(n);
            }
            else if(arg==L"--fps"&&i+1<argc)rate=value(argv[++i],1,240);
            else if(arg==L"--wind"&&i+2<argc){
                clouds.overrideWind=true;
                for(double& angle:clouds.direction)angle=value(argv[++i],-360,360)*std::numbers::pi/180.;
            }
            else if(arg==L"--frame"&&i+1<argc){audit=true;frame=argv[++i];}
            else if(arg==L"--windowed")windowed=true;
            else if(arg==L"--check")audit=true;
            else if(arg==L"--import"&&i+1<argc)meshFile=argv[++i];
            else if(arg==L"--scene"&&i+1<argc)scene=argv[++i];
            else if(arg==L"--check-copy"&&i+1<argc){audit=true;copy=argv[++i];}
            else if(arg==L"--data"&&i+1<argc)path=argv[++i];
            else if(arg==L"--capture"&&i+1<argc){audit=true;dest=argv[++i];}
            else if(scene.empty()&&(arg.ends_with(L".br7")||arg.ends_with(L".BR7")))scene=arg;
            else throw std::runtime_error("Use --scene file.br7 [--import file.obj] [--render new.png or --preview new.png] [--cpu] [--bilinear] [--time seconds] [--frames count] [--fps rate] [--sheets] [--wind high low], --data folder, --check, --capture new-folder or --scene file.br7 --check-copy new.br7");
        }
        if(path.empty())path=findData();
        if(!edit.empty())return workflow(path,edit);
        if(!meshFile.empty()){
            if(scene.empty())scene=examples()/"Default.br7";
            if(!copy.empty()){
                Scene source(scene),lib(examples()/"Primitives.br7");
                source.importOBJ(meshFile,lib);source.saveCopy(copy);return 0;
            }
            if(previewFile.empty())throw std::runtime_error("Use --import with --preview, --render or --check-copy.");
        }
        if(!copy.empty()){
            if(scene.empty())throw std::runtime_error("--check-copy requires --scene input.br7");
            return checkCopy(path,scene,copy);
        }
        if(scene.empty()){
            auto example=examples()/"Enamel.br7";
            if(fs::is_regular_file(example))scene=example;
        }
        if(!previewFile.empty()){
            if(scene.empty())throw std::runtime_error("Supply a BR7 scene.");
            Host host(path);host.load(scene);host.viewport.hardware=!forceCpu;host.viewport.smoothMaps=smoothMaps;
            if(!meshFile.empty())host.scene->importOBJ(meshFile,*host.library);
            host.viewport.clouds=clouds;
            if(frames>1){
                host.sequence(previewFile,frames,rate,clouds.seconds,document);
                std::cout<<(forceCpu?"CPU":preview::info())<<"\n"<<frames<<" frames at "<<rate<<" fps\n";
                return 0;
            }
            auto previewImage=document?host.viewport.renderDocument(*host.scene,host.weather?&*host.weather:nullptr):host.renderPreview();
            writePng(previewFile,previewImage);
            std::cout<<(forceCpu?"CPU":preview::info())<<"\n";
            return 0;
        }
        if(!frame.empty())return captureFrame(path,scene,frame);
        return audit?check(path,dest):interactive(path,scene,windowed);
    }catch(const std::exception& ex){
        std::cerr<<ex.what()<<"\n";
        if(!audit)MessageBoxA(nullptr,ex.what(),"8ryce native viewport",MB_OK|MB_ICONERROR);
        return 1;
    }
}
