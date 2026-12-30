#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#pragma comment(lib,"gdiplus.lib")
#include "scene.hpp"
#include <cmath>
#include <cstring>
#include <algorithm>
#include <bit>
#include <numbers>
#include <unordered_set>
#include <limits>
#include <fstream>
#include <sstream>
#include <charconv>
#include <functional>
#include <numeric>

namespace bryce {
namespace {
namespace fs=std::filesystem;
using Buffer=std::vector<Byte>;
using Wide=std::uint64_t;
constexpr size_t transformOffset=0x17c;
static_assert(std::endian::native==std::endian::little && sizeof(Basis)==96);
void demand(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
Id le(const Byte* p){Id out;std::memcpy(&out,p,4);return out;}
void storeLE(Byte* p,Id n){std::memcpy(p,&n,4);}
Id be(const Byte* p){return _byteswap_ulong(le(p));}
void put(Byte* p,Wide value){
    demand(value<=UINT32_MAX,"The original BR7 directory only stores 32-bit file offsets");
    Id out=_byteswap_ulong(static_cast<Id>(value));
    std::memcpy(p,&out,4);
}
bool valid(const Basis& pose){
    for(double value:pose)if(!(std::abs(value)<1e10))return false;
    for(int i=0;i<9;i+=3)if(std::hypot(pose[i],pose[i+1],pose[i+2])<1e-11)return false;
    return true;
}
struct HandleOwner {
    HANDLE value=nullptr;
    explicit HandleOwner(HANDLE h=nullptr):value(h){}
    HandleOwner(const HandleOwner&)=delete;
    void close(){if(value && value!=INVALID_HANDLE_VALUE)CloseHandle(value);value=nullptr;}
    ~HandleOwner(){close();}
};
struct Mapping {
    HandleOwner file,view;
    Bytes data;
    explicit Mapping(const fs::path& path):
        file(CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)){
        LARGE_INTEGER size{};
        demand(file.value!=INVALID_HANDLE_VALUE && GetFileSizeEx(file.value,&size),"Cannot open BR7 input read-only");
        demand(size.QuadPart>=74 && Wide(size.QuadPart)<=Wide(UINT32_MAX)+32,"Unsupported BR7 file size");
        view.value=CreateFileMappingW(file.value,nullptr,PAGE_READONLY,0,0,nullptr);
        demand(view.value!=nullptr,"Cannot map BR7 input");
        auto address=static_cast<const Byte*>(MapViewOfFile(view.value,FILE_MAP_READ,0,0,0));
        demand(address!=nullptr,"Cannot view BR7 input");
        data=Bytes(address,size_t(size.QuadPart));
    }
    ~Mapping(){if(!data.empty())UnmapViewOfFile(data.data());}
};
// Use an existing 64-bit zlib from Git for Windows. No broad DLL search.
struct Codec {
    using L=unsigned long;
    static_assert(sizeof(L)==4);
    HMODULE module=nullptr;
    int (*expand)(Byte*,L*,const Byte*,L*)=nullptr;
    int (*pack)(Byte*,L*,const Byte*,L,int)=nullptr;
    L (*bound)(L)=nullptr;
    template<class T> void symbol(T& target,const char* name){
        auto proc=GetProcAddress(module,name);
        static_assert(sizeof(proc)==sizeof(target));
        std::memcpy(&target,&proc,sizeof(target));
        demand(target!=nullptr,"Missing required zlib export");
    }
    Codec(){
        module=LoadLibraryExW(LR"(C:\Program Files\Git\mingw64\bin\zlib1.dll)",nullptr,
                              LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
        demand(module!=nullptr,"This build needs the x64 Git for Windows zlib1.dll for BR7 files");
        try{symbol(expand,"uncompress2");symbol(pack,"compress2");symbol(bound,"compressBound");}
        catch(...){FreeLibrary(module);throw;}
    }
    ~Codec(){FreeLibrary(module);}
    Buffer compress(Bytes src)const{
        auto input=L(src.size()),n=bound(input);
        demand(n>=input,"Packed record could overflow");
        Buffer result(n);
        demand(pack(result.data(),&n,src.data(),input,6)==0,"BR7 compression failed");
        result.resize(n);
        return result;
    }
};
const Codec& codec(){static Codec z;return z;}
struct Block {
    Id id,raw,at,packed;
    Bytes bytes(Bytes data)const{return data.subspan(at,packed);}
    Buffer unpack(Bytes data)const{
        demand(raw>0 && packed>=6,"Bad BR7 compression header");
        MEMORYSTATUSEX mem{};mem.dwLength=sizeof(mem);
        demand(GlobalMemoryStatusEx(&mem) && Wide(raw)<mem.ullAvailPageFile/2,"Insufficient commit space for object");
        Buffer output(raw);
        unsigned long in=packed,out=raw;
        demand(codec().expand(output.data(),&out,data.data()+at,&in)==0 && out==raw && in==packed,
               "Damaged BR7 compressed block or wrong length");
        return output;
    }
};
struct Destination {
    HandleOwner file;
    fs::path temp;
    Wide pos=0;
    bool committed=false;
    explicit Destination(const fs::path& target){
        demand(target.extension()==L".br7"||target.extension()==L".BR7","Choose a new .br7 file");
        demand(!fs::exists(target),"File exists. Choose a new name");
        temp=target;temp+=L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetTickCount64())+L".tmp";
        file.value=CreateFileW(temp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        demand(file.value!=INVALID_HANDLE_VALUE,"Could not create temporary scene copy");
    }
    void write(Bytes bytes){
        while(!bytes.empty()){
            auto n=DWORD(std::min<size_t>(bytes.size(),1048576));
            DWORD actual=0;
            demand(WriteFile(file.value,bytes.data(),n,&actual,nullptr) && actual==n,"Short write to BR7 copy");
            pos+=n;
            bytes=bytes.subspan(n);
        }
    }
    void finish(Bytes header){
        LARGE_INTEGER begin{};
        demand(SetFilePointerEx(file.value,begin,nullptr,FILE_BEGIN)!=FALSE,"Could not seek to BR7 header");
        write(header);
        demand(FlushFileBuffers(file.value)!=FALSE,"Could not flush new scene copy");
        file.close();
    }
    void commit(const fs::path& to){
        demand(MoveFileExW(temp.c_str(),to.c_str(),MOVEFILE_WRITE_THROUGH)!=FALSE,"Could not publish new copy. Check the new filename");
        committed=true;
    }
    ~Destination(){file.close();if(!committed)DeleteFileW(temp.c_str());}
};
bool same(Bytes a,Bytes b){return a.size()==b.size()&&std::equal(a.begin(),a.end(),b.begin());}
}
struct Scene::Storage {
    Mapping source;
    Bytes header,table,footer;
    std::vector<Block> rows;
    std::unordered_map<Id,size_t> byId;
    struct Extra { Id id,owner; Buffer raw; Buffer persistence{}; };
    std::vector<Extra> extras;
    std::unordered_set<Id> original;
    Id nextId=0x40000000;
    bool complete=false;
    size_t settings=SIZE_MAX;
    int initialView=7;
    explicit Storage(const fs::path& path):source(path){
        Bytes data=source.data;
        header=data.first(42);
        auto p=data.data();
        demand(std::memcmp(p,"Bryce_6.0_File",14)==0 && be(p+22)==32,"Unrecognized BR7 header");
        Wide length=be(p+14),dir=be(p+18),end=be(p+26);
        demand(dir>=42 && dir+length==end && end+32==data.size() && length<=128ULL*1024*1024,
               "Unexpected BR7 directory location or size");
        table=data.subspan(dir,length);
        footer=data.last(32);
        auto f=footer.data();
        size_t count=be(f+12);
        demand(be(f)==68 && Wide(be(f+4))*68==length && be(f+8)==32 && count && count<=length/68,
               "Unknown BR7 directory layout");
        Wide pos=42;
        for(size_t i=0;i<count;i++){
            auto r=table.data()+68*i;
            Block b{be(r),be(r+44),be(r+48),be(r+52)};
            // Bryce can retain stale offsets in empty directory slots.
            if(!b.raw&&!b.packed)b.at=0;
            demand(be(r+4)==i && (b.at==pos||(!b.at&&!b.packed)) && (!b.raw==!b.packed) && pos+b.packed<=dir,
                   "Unsupported BR7 object layout");
            if(b.id!=UINT32_MAX)demand(byId.emplace(b.id,i).second,"Duplicate BR7 reference");
            rows.push_back(b);
            pos+=b.packed;
        }
        demand(pos==dir,"Gap before scene index");
    }
    const Block& block(Id id)const{return rows.at(byId.at(id));}
};
// BR7 material records store RGB triples and scalar slots as little-endian
// floats. Keep track of linked channels separately, preserving their texture.
namespace {
constexpr size_t colors[]={300,356,412,468,524,912};
constexpr size_t values[]={580,620,660,700,740,780,820,860,996,924,900,928,932,936};
static_assert(std::size(values)==Surface::Count);
Surface readSurface(const Buffer& raw){
    demand(raw.size()==1288&&le(raw.data()+264)==3,"Unsupported material layout");
    Surface result;
    result.volume=(le(raw.data()+268)&0x100u)!=0;
    auto source=[&](size_t offset){
        auto p=raw.data()+offset-28;
        return (!std::memcmp(p,"xtrb",4)||(offset==300&&!std::memcmp(p,"xtcp",4)))?le(p+4):0u;
    };
    auto number=[&](size_t offset){
        float value;std::memcpy(&value,raw.data()+offset,4);
        return std::isfinite(value)?value:0.f;
    };
    for(size_t i=0;i<std::size(colors);i++){
        for(int c=0;c<3;c++)result.color[i][c]=number(colors[i]+4*c);
        if(i<5)result.colorSource[i]=source(colors[i]);
    }
    for(size_t i=0;i<Surface::Count;i++){
        result.level[i]=number(values[i]);
        if(i<=Surface::Metal||i==Surface::Density)result.source[i]=source(values[i]);
    }
    return result;
}
}
Id Surface::rgb(size_t index)const{
    Id packed=0;
    for(auto c:color.at(index))packed=(packed<<8)|Id(std::clamp(c,0.f,1.f)*255+.5f);
    return packed;
}
const Scene::Material* Scene::findMaterial(Id id)const{
    for(auto& m:materials)if(m.id==id)return &m;
    return nullptr;
}
#include "picture.inl"
void Scene::readLinks(const Surface& s){
    auto load=[&](Id id){
        if(!id||textures.contains(id)||pictures.contains(id))return;
        if(id==s.colorSource[0]&&disk->byId.contains(id)&&disk->block(id).raw==636){
            auto pic=disk->block(id).unpack(disk->source.data);
            Id image=le(pic.data()+504);
            if(!disk->byId.contains(image))return;
            auto row=disk->byId.at(image);
            if(row+1>=disk->rows.size()||disk->rows[row+1].id!=UINT32_MAX||disk->rows[row+1].raw!=80||
               disk->rows[row].raw>320u*1024*1024)return;
            auto meta=disk->rows[row+1].unpack(disk->source.data);
            if(std::memcmp(meta.data(),"imgeiv32",8))return;
            auto bytes=disk->rows[row].unpack(disk->source.data);
            if(auto decoded=decodePicture(pic,bytes,meta))pictures.emplace(id,std::move(*decoded));
            return;
        }
        Buffer raw;
        if(disk->byId.contains(id)){
            if(disk->block(id).raw!=1588)return;
            raw=disk->block(id).unpack(disk->source.data);
        }else for(auto& e:disk->extras)if(e.id==id){raw=e.raw;break;}
        Texture t;
        if(raw.size()!=t.raw.size())return;
        std::copy(raw.begin(),raw.end(),t.raw.begin());
        if(t.valid())textures.emplace(id,t);
    };
    for(Id id:s.colorSource)load(id);
    for(Id id:s.source)load(id);
}
#include "volumepresets.inl"
void Scene::loadPresets(const fs::path& installed){
    if(!libraries.empty())return;
    for(auto group:{"Basic","Bump","Clouds","Psychedelic","Rocks","Sand"}){
        const auto file=installed/(std::string(group)+".brt");
        if(!fs::is_regular_file(file))continue;
        Composite library(file);
        for(const auto& r:library.records("C3dTexture")){
            auto t=Texture::fromPreset(r.payload);
            if(!t.valid()||t.name().empty())continue;
            auto id=freshId();
            textures.emplace(id,t);
            libraries.emplace(id,group);
        }
    }
}
bool Scene::setSurface(Id base,const Surface& nextSurface,std::string name,const TextureEdits& changes){
    if(!selection)return false;
    demand(flat(),"Materials require a fully decoded BR7.");
    auto m=findMaterial(base);
    demand(m!=nullptr,"Unknown material");
    demand(!name.empty()&&name.size()<256,"Choose a material name of 1 to 255 bytes");
    bool edited=false;
    auto check=[&](Id id){
        if(id&&changes.contains(id)&&textures.contains(id)&&textures.at(id)!=changes.at(id))edited=true;
    };
    for(Id id:nextSurface.colorSource)check(id);
    for(Id id:nextSurface.source)check(id);
    if(!edited&&nextSurface==m->surface && name==m->name)return attributes(active().name,active().pose,base);
    auto& original=m->surface;
    Buffer bytes;
    if(disk->byId.contains(base))bytes=disk->block(base).unpack(disk->source.data);
    else for(auto& extra:disk->extras)if(extra.id==base){bytes=extra.raw;break;}
    demand(bytes.size()==1288&&le(bytes.data()+264)==3,"Unsupported surface");
    if(name==m->name){
        auto label=active().name.substr(0,210)+" - "+name.substr(0,30);
        name=label;
        for(int suffix=2;std::any_of(materials.begin(),materials.end(),[&](auto& other){return other.name==name;});++suffix)
            name=label+" "+std::to_string(suffix);
    }
    std::fill(bytes.begin()+8,bytes.begin()+264,Byte(0));
    std::memcpy(bytes.data()+8,name.data(),name.size());
    auto write=[&](size_t offset,float v,float low,float high){
        demand(std::isfinite(v)&&v>=low&&v<=high,"Material value out of range");
        std::memcpy(bytes.data()+offset,&v,sizeof(v));
    };
    for(size_t i=0;i<std::size(colors);i++)if(original.color[i]!=nextSurface.color[i]){
        if(nextSurface.colorSource[i])continue; // linked rows retain their original fallback color
        for(int c=0;c<3;c++)write(colors[i]+4*c,nextSurface.color[i][c],0,1);
    }
    if(original.volume!=nextSurface.volume){
        auto flags=le(bytes.data()+268);
        storeLE(bytes.data()+268,nextSurface.volume?flags|0x100u:flags&~0x100u);
    }
    for(size_t i=0;i<Surface::Count;i++)if(original.level[i]!=nextSurface.level[i]){
        bool optical=i==Surface::Refract;
        write(values[i],nextSurface.level[i],optical?.01f:(i==Surface::Bump||i==Surface::Displacement)?-1.f:0.f,(optical||i==Surface::Fuzzy)?3.f:1.f);
    }
    // Allocate a distinct material. Existing shapes, presets and undo records
    // continue to refer to their previous version, even across Save Copy.
    auto id=freshId();
    std::unordered_map<Id,Id> clones;
    std::vector<Storage::Extra> additions;
    auto resolve=[&](Id key){
        if(!key)return key;
        if(auto it=clones.find(key);it!=clones.end())return it->second;
        if(!changes.contains(key)&&!libraries.contains(key))return key;
        demand(textures.contains(key),"Missing source texture");
        auto& src=textures.at(key);
        auto& t=changes.contains(key)?changes.at(key):src;
        demand(t.valid(),"Invalid procedural texture");
        if(!libraries.contains(key)&&src==t)return key;
        Id clone=freshId();
        additions.push_back({clone,id,Buffer(t.raw.begin(),t.raw.end())});
        clones.emplace(key,clone);
        return clone;
    };
    auto link=[&](size_t offset,Id before,Id after){
        Byte* p=bytes.data()+offset-28;
        Id nextId=resolve(after);
        if(before==nextId)return;
        if(before==after){
            storeLE(p+4,nextId);
            return;
        }
        // Editing is restricted to empty or single-source rows. Never flatten
        // a compound texture, a picture, or a channel with hidden links.
        demand(std::all_of(p+8,p+24,[](Byte b){return !b;})&&
            ((before&&le(p+24)==0x10000000)||(!before&&!le(p)&&!le(p+4)&&!le(p+24))),
            "This channel has complex mapping data. Its links were preserved.");
        if(after){
            bool pic=pictures.contains(after);
            demand(!pic||offset==300,"A picture map must use Diffuse color.");
            demand(pic||textures.contains(after),"Unknown texture");
            std::memcpy(p,pic?"xtcp":"xtrb",4);storeLE(p+4,nextId);storeLE(p+24,0x10000000);
            bytes[268]|=0x40;
        }else std::fill(p,p+28,Byte(0));
    };
    for(int i=0;i<5;++i)link(colors[i],original.colorSource[i],nextSurface.colorSource[i]);
    for(int i=0;i<=Surface::Metal;++i)link(values[i],original.source[i],nextSurface.source[i]);
    link(values[Surface::Density],original.source[Surface::Density],nextSurface.source[Surface::Density]);
    // Secondary references to a modified shared texture must follow its clone.
    for(size_t k=272;k+8<=bytes.size();k+=4)if(!std::memcmp(bytes.data()+k,"xtrb",4)){
        auto it=clones.find(le(bytes.data()+k+4));
        if(it!=clones.end())storeLE(bytes.data()+k+4,it->second);
    }
    auto decoded=readSurface(bytes);
    for(auto& extra:additions)disk->extras.push_back(std::move(extra));
    disk->extras.push_back({id,id,std::move(bytes)});
    materials.push_back({id,std::move(name),decoded});
    readLinks(decoded);
    return attributes(active().name,active().pose,id);
}
#include "meshio.inl"
Scene::Scene(const fs::path& path):disk(std::make_unique<Storage>(path)){
    const auto& root=disk->block(100);
    demand(root.raw<=16*1024*1024,"Unsupported BR7 object graph size");
    auto graph=root.unpack(disk->source.data);
    const auto* g=graph.data();
    demand(graph.size()>=12 && le(g)==1 && le(g+4)==1 && graph.size()==12+Wide(le(g+8))*16,
           "Unknown BR7 graph version");
    // A group occupies a pair of separately indexed records. The fourth
    // word of the root entry is the base key of its child list (base+1).
    const Id roots=le(g+8);
    std::unordered_map<Id,std::vector<Id>> kids;
    std::unordered_map<Id,int> depth;
    for(size_t i=12;i<graph.size();i+=16){
        if(std::memcmp(graph.data()+i,"bod3uorg",8))continue;
        Id key=le(graph.data()+i+8),link=le(graph.data()+i+12);
        demand(key==link && key<UINT32_MAX-1 && !kids.contains(key) && depth[key]<32,"Invalid or circular BR7 group");
        auto& r=disk->block(link+1);
        demand(r.raw>=12 && r.raw<=16*1024*1024,"Invalid BR7 child list size");
        auto child=r.unpack(disk->source.data);auto q=child.data();
        demand(le(q)==1&&le(q+4)==1&&child.size()==12+16*Wide(le(q+8))&&
            child.size()+graph.size()<=32*1024*1024,"Invalid group layout");
        auto& list=kids[key];
        for(size_t j=12;j<child.size();j+=16){
            Id id=le(q+j+8);
            demand(id!=key&&!depth.contains(id)&&id!=100&&id!=200,"Repeated or circular BR7 group member");
            depth[id]=depth[key]+1;
            list.push_back(id);
        }
        disk->original.insert(link+1);
        graph.insert(graph.end(),child.begin()+12,child.end());
    }
    g=graph.data();
    // Document settings follow the empty directory entry 200. Camera and shape
    // blocks are little-endian, these settings and directory offsets are big-endian.
    if(auto it=disk->byId.find(200);it!=disk->byId.end() && it->second+1<disk->rows.size()){
        const auto& block=disk->rows[it->second+1];
        if(block.id==UINT32_MAX && block.raw==416){
            auto settings=block.unpack(disk->source.data);
            auto w=be(settings.data()),h=be(settings.data()+4);
            if(w && h && w<100000 && h<100000){width=int(w);height=int(h);}
            auto v=be(settings.data()+212);
            if(v<=7){disk->settings=it->second+1;disk->initialView=view=int(v);}
        }
    }
    auto number=[](const Byte* p){double d;std::memcpy(&d,p,8);return d;};
    std::unordered_set<Id> seen;
    for(size_t i=12;i<graph.size();i+=16){
        const auto* entry=g+i;
        const bool camera=!std::memcmp(entry,"rmacesab",8);
        const bool lamp=!std::memcmp(entry,"thgl",4);
        if(!camera && !lamp && std::memcmp(entry,"bod3",4))continue;
        auto id=le(entry+8);
        if(!disk->byId.contains(id)||!seen.insert(id).second)continue;
        const auto& row=disk->block(id);
        std::string kind(reinterpret_cast<const char*>(entry+4),4);
        std::reverse(kind.begin(),kind.end());
        if(lamp){
            size_t expected=kind=="sphr"?1492:(kind=="cone"||kind=="cyln")?1508:
                            (kind=="pyrm"||kind=="cube")?1512:0;
            if(!expected||expected!=row.raw)continue;
            kind="l"+kind;
        }
        const bool simple=kind=="slab"||kind=="plne"||kind=="sphr"||kind=="cube"||kind=="cylr"||
            kind=="pyra"||kind=="cone"||kind=="circ"||kind=="sqre";
        if(!( lamp || (camera && row.raw==1456) || (simple && row.raw==1288) || (kind=="grou"&&row.raw==1292) ||
              (kind=="tmsh"&&row.raw>=1508&&row.raw<=2147483647) || (kind=="toru" && row.raw==1316) ||
              (kind=="hfld" && row.raw>=1548 && row.raw<=2147483647) ))continue;
        auto bytes=row.unpack(disk->source.data);
        const auto* p=bytes.data();
        if(le(p)!=1||le(p+4)!=1||le(p+264)!=2 || (!camera && le(p+0x40c)!=UINT32_MAX && le(p+0x40c)!=0))continue;
        if(kind=="hfld"){
            Wide side=le(p+0x568);
            if(side<2||side>32767||1548+2*side*side!=row.raw)continue;
        }
        const auto* end=std::find(p+8,p+264,Byte(0));
        if(end==p+264)continue;
        Basis pose{};
        std::memcpy(pose.data(),p+transformOffset,sizeof(pose));
        Basis local{};
        std::memcpy(local.data(),p+0x11c,sizeof(local));
        if(!valid(pose)||!valid(local))continue;
        if(camera){
            double fov=number(p+0x55c),scale=number(p+0x584);
            if(fov>0.00001 && fov<3.141593 && scale>0.00001 && scale<1e6)
                cameras.push_back({std::string(p+8,end),local,pose,fov,scale,id,false});
            continue;
        }
        SceneObject shape{};
        shape.id=shape.source=id;
        shape.name.assign(p+8,end);shape.kind=kind;
        shape.pose=shape.original=pose;shape.local=local;
        if(!std::memcmp(p+276,"esab",4))shape.material=le(p+280);
        shape.family=le(p+0x1dc);
        shape.role=le(p+272)&56u;
        if(kind=="tmsh"){
            shape.mesh=readMesh(bytes);
            if(!shape.mesh)continue;
        }
        if(lamp){
            if(le(p+1288)!=4||std::memcmp(p+1408,"esab",4))continue;
            shape.gel=le(p+1412);shape.gradient=le(p+1424);
            auto linked=[&](Id k,Id length){return k&&disk->byId.contains(k)&&disk->block(k).raw==length;};
            if(!linked(shape.material,1288)||!linked(shape.gel,1288)||!linked(shape.gradient,80))continue;
            shape.lamp=Light::decode(p);
            if(!shape.lamp->valid())continue;
        }
        if(kind=="toru"){
            shape.tube=number(p+0x50c);
            shape.ring=number(p+0x514);
            if(!(shape.tube>0 && shape.tube<1e8 && shape.ring>0 && shape.ring<1e8))continue;
        }
        if(kind=="hfld"){
            shape.side=int(le(p+0x568));
            auto heights=std::make_shared<SceneObject::Field>(size_t(shape.side)*shape.side);
            std::memcpy(heights->data(),p+1548,heights->size()*2);
            shape.heights=std::move(heights);
        }
        if(!selection && (le(p+268)&1)){selection=true;selected=objects.size();}
        objects.push_back(std::move(shape));
    }
    demand(!objects.empty()||cameras.size()==le(g+8),"Unsupported scene graph");
    // A partial graph is safe to patch in place, but must never be rewritten.
    bool whole=cameras.size()==16 && graph.size()==12+16*(16+objects.size()) && !(disk->rows.size()%2);
    for(size_t i=0;whole && i<16;i++)whole=std::memcmp(g+12+16*i,"rmacesab",8)==0;
    for(size_t i=0;whole && i<disk->rows.size();++i){
        const auto& b=disk->rows[i];
        whole=(b.id==UINT32_MAX)==bool(i%2) && be(disk->table.data()+68*i+8)==(i|1);
    }
    std::unordered_set<Id> known;
    for(size_t i=0;i<objects.size();++i){
        const auto& o=objects[i];
        auto j=disk->byId.at(o.id);
        if(whole){
            auto node=g+12+16*(16+i);
            whole=le(node+8)==o.id&&le(node+12)==(o.kind=="grou"?o.id:0)&&!disk->rows.at(j+1).packed&&
                  j<disk->byId.at(100)&&(disk->byId.contains(o.material)||o.kind=="grou");
        }
        disk->original.insert(o.id);
        if(o.lamp)continue;
        if(!known.insert(o.material).second||!disk->byId.contains(o.material)||disk->block(o.material).raw!=1288)continue;
        auto raw=disk->block(o.material).unpack(disk->source.data);
        if(le(raw.data()+264)!=3)continue;
        auto end=std::find(raw.begin()+8,raw.begin()+264,Byte(0));
        std::string name(raw.begin()+8,end);
        while(!name.empty()&&(name.back()=='\t'||name.back()==' '))name.pop_back();
        materials.push_back({o.material,name.empty()?"Material":name,readSurface(raw)});
        readLinks(materials.back().surface);
    }
    if(!kids.empty()){
        std::unordered_map<Id,size_t> map;
        for(size_t i=0;i<objects.size();++i)map.emplace(objects[i].id,i);
        for(size_t i=objects.size();i-->0;){
            auto& o=objects[i];
            if(o.kind!="grou")continue;
            auto children=std::make_shared<SceneObject::Children>();
            for(auto id:kids.at(o.id)){
                demand(map.contains(id)&&map.at(id)>i,"The group contains an unsupported or recursive member. Original kept intact.");
                children->push_back(objects[map.at(id)]);
            }
            demand(!children->empty(),"Empty group");
            o.children=children;
        }
        demand(roots>=cameras.size(),"Bad group root count");
        SceneObject::Children top;
        for(size_t i=12;i<12+16*size_t(roots);i+=16){
            Id id=le(g+i+8);
            if(map.contains(id))top.push_back(objects[map.at(id)]);
        }
        objects=std::move(top);
        if(selected>=objects.size()){selection=false;selected=0;}
    }
    disk->complete=whole;
    auto first=std::find_if(objects.begin(),objects.end(),[](const auto& c){return c.kind!="plne";});
    if(!selection&&first!=objects.end())selected=size_t(first-objects.begin());
}
Scene::~Scene()=default;
bool Scene::flat()const{return disk->complete;}
Id Scene::freshId(){
    while(disk->byId.contains(disk->nextId))disk->nextId+=4;
    demand(disk->nextId && disk->nextId<0xfffffff0,"No more object IDs");
    auto id=disk->nextId;disk->nextId+=4;return id;
}
void Scene::cycle(bool reverse){
    marked.clear();
    if(objects.empty())return;
    selection=true;
    selected=(selected+(reverse?objects.size()-1:1))%objects.size();
}
bool Scene::dirty()const{return version!=0;}
// The current sky's cloud records are independent of object materials.
// Resolve only the supported sky layout, and only when the panel is requested.
const Texture& Scene::cloud(size_t layer){
    auto& c=clouds.at(layer);
    if(c.active)return *c.active;
    demand(flat(),"Cloud texture editing requires a fully decoded BR7.");
    Id key=0;
    for(auto& row:disk->rows){
        if(row.id==UINT32_MAX||row.raw!=20364)continue;
        auto sky=row.unpack(disk->source.data);
        auto p=sky.data();
        if(le(p)!=1||le(p+4)!=1||le(p+264)!=10||
           std::memcmp(p+8,"current sky",12)||std::memcmp(p+592,"xtrbxtrb",8))continue;
        demand(!key&&le(p+600)!=le(p+604),"Ambiguous cloud texture references.");
        key=le(p+600+4*layer);
        demand(key!=0,"Empty cloud layer.");
    }
    demand(key&&disk->byId.contains(key)&&disk->block(key).raw==1588&&!textures.contains(key),
           "Unsupported or shared cloud texture. The sky was preserved.");
    auto raw=disk->block(key).unpack(disk->source.data);
    auto t=std::make_shared<Texture>();
    std::copy(raw.begin(),raw.end(),t->raw.begin());
    demand(t->valid()&&t->name()==(layer?"low cloud texture":"high cloud texture"),
           "Unexpected cloud texture layout. The sky was preserved.");
    c={key,t,t};return *c.active;
}
bool Scene::setCloud(size_t layer,const Texture& texture){
    auto& current=cloud(layer);
    if(current==texture)return false;
    demand(texture.valid()&&texture.name()==current.name(),"Incompatible cloud texture.");
    auto& c=clouds.at(layer);
    auto after=texture==*c.original?c.original:std::make_shared<const Texture>(texture);
    old.push_back({layer,selected,selection,{},{},version,++sequence,{},c.active,after});
    restore(old.back(),true);
    if(old.size()>512)old.pop_front();
    next.clear();return true;
}
// Resolve both records by label and layout, never by their order in the file.
Sky Scene::weather(){
    if(!currentSky){
        auto s=std::make_shared<Sky>();
        s->layers={cloud(0),cloud(1)};
        Id skyId=0,sunId=0;
        for(auto& row:disk->rows){
            if(row.id==UINT32_MAX||(row.raw!=s->sky.size()&&row.raw!=s->sun.size()))continue;
            auto raw=row.unpack(disk->source.data);
            auto p=raw.data();
            if(le(p)!=1||le(p+4)!=1)continue;
            if(raw.size()==s->sky.size()&&!std::memcmp(p+8,"current sky",12)){
                demand(!skyId&&le(p+264)==10&&le(p+600)==clouds[0].id&&le(p+604)==clouds[1].id,
                    "Ambiguous or incompatible sky.");
                skyId=row.id;
                std::copy(raw.begin(),raw.end(),s->sky.begin());
            }
            if(raw.size()==s->sun.size()&&!std::memcmp(p+8,"sunlight",9)){
                demand(!sunId&&le(p+264)==2&&le(p+1288)==4&&le(p+1492)==2,
                    "Ambiguous or incompatible sunlight.");
                sunId=row.id;
                std::copy(raw.begin(),raw.end(),s->sun.begin());
            }
        }
        demand(skyId&&sunId&&s->valid(),"Sky Lab needs a supported Bryce 7.1 sky and sunlight pair.");
        skyKey=skyId;sunKey=sunId;
        originalSky=currentSky=s;
    }
    Sky result=*currentSky;
    for(size_t i=0;i<2;i++)result.layers[i]=*clouds[i].active;
    return result;
}
bool Scene::setWeather(const Sky& value){
    auto before=weather();
    if(value==before)return false;
    demand(value.valid()&&value.read<Id>(600)==clouds[0].id&&value.read<Id>(604)==clouds[1].id,
        "Invalid sky or cloud references.");
    for(size_t i=0;i<2;i++)demand(value.layers[i].valid()&&value.layers[i].name()==before.layers[i].name(),
        "Incompatible cloud texture.");
    auto prior=std::make_shared<const Sky>(before);
    auto after=std::make_shared<const Sky>(value);
    old.push_back({0,selected,selection,{},{},version,++sequence,{},{},{},prior,after});
    restore(old.back(),true);
    if(old.size()>512)old.pop_front();
    next.clear();return true;
}
void Scene::restore(const Change& c,bool forward){
    marked.clear();
    if(c.newList){
        objects=*(forward?c.newList:c.oldList);
        selected=forward?c.index:c.prior;
        selection=forward?selected<objects.size():c.hadSelection;
        version=forward?c.to:c.from;return;
    }
    if(c.newSky){
        currentSky=forward?c.newSky:c.priorSky;
        for(size_t i=0;i<2;i++){
            auto& cLayer=clouds[i];
            auto& t=currentSky->layers[i];
            cLayer.active=t==*cLayer.original?cLayer.original:SkyLayer(currentSky,&t);
        }
        version=forward?c.to:c.from;
        return;
    }
    if(c.newCloud){
        clouds.at(c.index).active=forward?c.newCloud:c.priorCloud;
        version=forward?c.to:c.from;
        return;
    }
    if(c.camera){
        cameras.at(c.index)=forward?c.camera->after:c.camera->before;
        view=forward?c.camera->to:c.camera->from;
        version=forward?c.to:c.from;
        return;
    }
    const auto& state=forward?c.after:c.before;
    const bool exists=bool(forward?c.before:c.after);
    if(!state)objects.erase(objects.begin()+c.index);
    else if(!exists)objects.insert(objects.begin()+c.index,*state);
    else objects[c.index]=*state;
    selected=forward?(state?c.index:0):c.prior;
    selection=forward?bool(state):c.hadSelection;
    version=forward?c.to:c.from;
}
bool Scene::commit(size_t i,State before,State after){
    if(before==after)return false;
    old.push_back({i,selected,selection,std::move(before),std::move(after),version,++sequence,{}});
    try{restore(old.back(),true);}catch(...){old.pop_back();throw;}
    if(old.size()>512)old.pop_front();
    next.clear();return true;
}
bool Scene::capture(int number,Basis pose,double fov){
    demand(flat()&&disk->settings!=SIZE_MAX,"This camera layout is not supported");
    demand(number==0||number==7,"Choose Camera or Director before recording the view");
    demand(valid(pose)&&fov>1.e-5&&fov<3.141592,"Camera is outside the supported range");
    auto name=number==0?"perspective":"director";
    auto it=std::find_if(cameras.begin(),cameras.end(),[&](auto& c){return c.name==name;});
    demand(it!=cameras.end(),"Missing scene camera");
    Camera after=*it;
    for(int i=0;i<3;++i)pose[9+i]-=pose[i]*it->local[9]+pose[3+i]*it->local[10]+pose[6+i]*it->local[11];
    after.pose=pose;after.fov=fov;after.edited=true;
    if(after==*it&&number==view)return false;
    old.push_back({size_t(it-cameras.begin()),selected,selection,{},{},version,++sequence,Change::Capture{*it,after,view,number}});
    restore(old.back(),true);
    if(old.size()>512)old.pop_front();
    next.clear();return true;
}
bool Scene::step(bool redo){
    auto& src=redo?next:old;
    auto& dst=redo?old:next;
    if(src.empty())return false;
    dst.push_back(src.back());
    try{restore(dst.back(),redo);}catch(...){dst.pop_back();throw;}
    src.pop_back();return true;
}
std::string Scene::uniqueName(std::string name)const{
    auto space=name.find_last_of(' ');
    if(space!=name.npos && name.find_first_not_of("0123456789",space+1)==name.npos)name.resize(space);
    if(name.size()>240)name.resize(240);
    std::unordered_set<std::string> used;
    for(auto& o:objects)used.insert(o.name);
    for(int n=1;;++n){
        auto label=name+" "+std::to_string(n);
        if(!used.contains(label))return label;
    }
}
// Only the local starter library uses this importer. Its named material
// blocks use inline parameters and 1588-byte procedural texture dependencies.
void Scene::importMaterials(const Scene& lib){
    if(!flat())return;
    for(auto& m:lib.materials){
        if(std::any_of(materials.begin(),materials.end(),[&](auto& k){return k.name==m.name;}))continue;
        auto& source=*lib.disk;
        auto bytes=source.block(m.id).unpack(source.source.data);
        auto id=freshId();
        std::unordered_map<Id,Id> remap;
        for(size_t i=272;i+8<=bytes.size();i+=4){
            if(std::memcmp(bytes.data()+i,"xtrb",4))continue;
            auto key=le(bytes.data()+i+4);
            if(!key)continue;
            demand(source.byId.contains(key)&&source.block(key).raw==1588,"Unknown library texture");
            if(!remap.contains(key)){
                remap[key]=freshId();
                disk->extras.push_back({remap[key],id,source.block(key).unpack(source.source.data)});
            }
            storeLE(bytes.data()+i+4,remap.at(key));
        }
        disk->extras.push_back({id,id,std::move(bytes)});
        materials.push_back({id,m.name,readSurface(disk->extras.back().raw)});
        readLinks(materials.back().surface);
    }
}
bool Scene::create(const Scene& lib,const std::string& kind,bool waterPlane){
    demand(flat(),"Create requires a fully decoded BR7 document.");
    if(kind=="slab"){
        auto cloud=std::find_if(materials.begin(),materials.end(),[](const Material& m){
            return m.surface.volume&&m.name.starts_with("Puffy White Slab");
        });
        demand(cloud!=materials.end(),"Cloud Slab requires the local Planes-Volume material library.");
        for(auto o:lib.objects)if(o.kind=="plne"){
            auto raw=lib.disk->block(o.id).unpack(lib.disk->source.data);
            // Slabs use the same v2 transform record as the infinite plane.
            // Only their object tag, vertical span and material differ.
            o.kind="slab";o.name=uniqueName("Slab 1");o.material=cloud->id;
            o.local={.4,0,0,0,1,0,0,0,.4,0,0,0};
            o.original=o.pose=Basis{1,0,0,0,1,0,0,0,1,0,5.0006,0};
            std::memcpy(raw.data()+284,o.local.data(),sizeof(Basis));
            o.prototype=std::make_shared<const Buffer>(std::move(raw));o.id=freshId();o.source=0;
            return commit(objects.size(),{},std::move(o));
        }
    }
    for(auto o:lib.objects)if(o.kind==kind||(kind=="cloudplane"&&o.kind=="plne"&&o.pose[10]>1.)){
        if(waterPlane){
            const auto* m=lib.findMaterial(o.material);
            if(!m||kind!="plne"||m->surface.level[Surface::Transparent]<=0.f||
                !m->surface.source[Surface::Bump])continue;
        }
        auto& src=*lib.disk;
        auto data=src.block(o.id).unpack(src.source.data);
        if(o.side)data.resize(1548);
        // A lamp owns two different materials plus a gradient. The stock
        // prototypes call both materials "Material", so never resolve by name.
        if(o.lamp){
            auto clone=[&](Id key,size_t offset,size_t length){
                auto raw=src.block(key).unpack(src.source.data);
                demand(raw.size()==length,"Invalid linked light record");
                if(length==1288)for(size_t k=272;k+8<=length;k+=4)
                    demand(std::memcmp(raw.data()+k,"xtrb",4)||!le(raw.data()+k+4),"Unsupported linked light texture");
                auto id=freshId();
                disk->extras.push_back({id,id,std::move(raw)});
                storeLE(data.data()+offset,id);
                return id;
            };
            o.gel=clone(o.gel,1412,1288);
            o.gradient=clone(o.gradient,1424,80);
            o.material=clone(o.material,280,1288);
        }
        o.prototype=std::make_shared<const Buffer>(std::move(data));
        o.source=0;
        o.id=freshId();o.name=uniqueName(o.name);
        if(o.lamp)return commit(objects.size(),{},std::move(o));
        auto ref=std::find_if(lib.materials.begin(),lib.materials.end(),[&](auto& m){return o.material==m.id;});
        demand(ref!=lib.materials.end(),"Missing prototype material");
        auto material=std::find_if(materials.begin(),materials.end(),[&](auto& m){return m.name==ref->name;});
        demand(material!=materials.end(),"Please load the local material library");
        o.material=material->id;
        return commit(objects.size(),{},std::move(o));
    }
    throw std::runtime_error("Missing shape in the local Bryce primitive library");
}
bool Scene::duplicate(){
    if(!selection)return false;
    demand(flat(),"Duplicate requires a fully decoded BR7 document.");
    auto o=active();o.name=uniqueName(o.name);
    auto clone=[&](auto&& self,SceneObject& item)->void{
        do{item.id=freshId();}while(item.children&&disk->byId.contains(item.id+1));
        if(item.children){
            auto list=std::make_shared<SceneObject::Children>(*item.children);
            for(auto& child:*list)self(self,child);
            item.children=list;
        }
    };
    clone(clone,o);
    return commit(objects.size(),{},std::move(o));
}
bool Scene::erase(){
    if(!selection)return false;
    demand(flat(),"Delete requires a fully decoded BR7 document.");
    return commit(selected,active(),{});
}
bool Scene::attributes(std::string name,Basis pose,Id material,int role){
    if(!selection)return false;
    demand(valid(pose)&&!name.empty()&&name.size()<256,"Invalid name or transform");
    auto o=active();
    demand(material==o.material||std::any_of(materials.begin(),materials.end(),[&](auto& m){return m.id==material;}),
           "Unresolved BR7 material");
    if(material!=o.material)demand(flat(),"Material assignment requires a fully decoded scene");
    o.name=std::move(name);o.pose=pose;o.material=material;
    if(role>=0)o.role=Id(role);
    return commit(selected,active(),std::move(o));
}
bool Scene::setLight(const Light& light){
    if(!selection||!active().lamp)return false;
    demand(flat()&&light.valid(),"Light editing requires a supported BR7 scene");
    auto nextObject=active();nextObject.lamp=light;
    return commit(selected,active(),std::move(nextObject));
}
bool Scene::terrain(std::shared_ptr<const SceneObject::Field> heights){
    if(!selection||!active().heights||!heights||heights->size()!=active().heights->size())return false;
    auto o=active();o.heights=std::move(heights);o.fieldChanged=true;
    return commit(selected,active(),std::move(o));
}
bool Scene::apply(const std::string& handle,int displacement){
    Basis pose{};
    return evaluate(handle,displacement,pose)&&transform(pose);
}
bool Scene::evaluate(const std::string& handle,int displacement,Basis& output)const{
    if(objects.empty())return false;
    const auto& object=objects[selected];
    Basis pose=object.pose;
    double delta=std::clamp(displacement,-2048,2048);
    if(!delta)return false;
    auto suffix=handle.find(' ');
    if(suffix==std::string::npos)return false;
    auto kind=handle.substr(0,suffix),axis=handle.substr(suffix+1);
    if(axis.empty())return false;
    int i=int(axis[0])-'x';
    if(axis=="all" && kind=="resize")i=3;
    else if(i<0||i>2)return false;
    if(axis.ends_with('-'))delta=-delta;
    if(kind=="reposition")pose[9+i]+=delta/32.0;
    else if(kind=="resize"){
        double factor=std::exp2(delta/128.0);
        for(int n=0;n<9;n++)if(i==3||n/3==i)pose[n]*=factor;
    }else if(kind=="rotate"){
        double radians=delta*std::numbers::pi/180;
        double s=std::sin(radians),c=std::cos(radians);
        for(int n=0;n<9;n+=3){
            int a=n+(i+1)%3,b=n+(i+2)%3;
            pose[a]=c*object.pose[a]-s*object.pose[b];
            pose[b]=s*object.pose[a]+c*object.pose[b];
        }
    }else return false;
    output=pose;return valid(pose);
}
bool Scene::preview(Basis pose){
    if(objects.empty()||!valid(pose))return false;
    objects[selected].pose=pose;
    return true;
}
bool Scene::transform(Basis pose){
    if(objects.empty()||!valid(pose)||pose==active().pose)return false;
    auto o=active();o.pose=pose;
    return commit(selected,active(),std::move(o));
}
#include "grouping.inl"
void Scene::saveCopy(const fs::path& path)const{
    const auto& src=*disk;
    auto bytes=src.source.data;
    std::unordered_map<Id,const SceneObject*> live;
    std::unordered_set<Id> used;
    bool structure=false;
    std::vector<const SceneObject*> order;
    std::unordered_map<Id,Buffer> lists;
    auto makeList=[](const SceneObject::Children& items){
        Buffer out(12+items.size()*16);
        storeLE(out.data(),1);storeLE(out.data()+4,1);storeLE(out.data()+8,Id(items.size()));
        size_t i=12;
        for(auto& o:items){
            auto p=out.data()+i;i+=16;
            demand(o.kind.size()==(o.lamp?5u:4u),"Unknown BR7 object tag");
            std::memcpy(p,o.lamp?"thgl":"bod3",4);
            std::reverse_copy(o.kind.end()-4,o.kind.end(),p+4);
            storeLE(p+8,o.id);storeLE(p+12,o.children?o.id:0);
        }
        return out;
    };
    auto collect=[&](auto&& self,const SceneObject& o)->void{
        order.push_back(&o);
        demand(live.emplace(o.id,&o).second,"Conflicting object identifiers");
        used.insert(o.material);
        if(o.lamp){used.insert(o.gel);used.insert(o.gradient);}
        if(!src.original.contains(o.id))structure=true;
        if(o.children){
            lists.emplace(o.id+1,makeList(*o.children));
            for(auto& child:*o.children)self(self,child);
        }
    };
    for(auto& o:objects)collect(collect,o);
    structure=structure||live.size()+lists.size()!=src.original.size();
    if(flat()&&!structure){
        auto original=src.block(100).unpack(bytes);
        auto current=makeList(objects);
        structure=original.size()!=256+current.size()||!std::equal(current.begin()+12,current.end(),original.begin()+268);
    }
    // A copy-on-write material may reference a texture from the starter
    // library after its source material has gone out of use.
    for(auto& e:src.extras)if(e.id==e.owner&&used.contains(e.id)){
        for(size_t k=272;k+8<=e.raw.size();k+=4)
            if(!std::memcmp(e.raw.data()+k,"xtrb",4)||!std::memcmp(e.raw.data()+k,"xtcp",4))
                used.insert(le(e.raw.data()+k+4));
    }
    for(auto& e:src.extras)if(used.contains(e.id)&&e.raw.size()==636)
        used.insert(le(e.raw.data()+504));
    demand(!structure||flat(),"Cannot rebuild a partial BR7 object graph");
    Buffer graph;
    if(structure){
        graph=src.block(100).unpack(bytes);
        graph.resize(12+16*16);
        storeLE(graph.data()+8,Id(16+objects.size()));
        auto nodes=makeList(objects);
        graph.insert(graph.end(),nodes.begin()+12,nodes.end());
    }
    // Preserve unrecognized records byte for byte. Remove only paired object
    // slots. A material or procedural texture can have other live consumers.
    std::unordered_map<size_t,Buffer> documentBlocks;
    bool skyRecords=false;
    if(currentSky){
        auto replace=[&](Id id,const auto& record,const auto& initial){
            if(record==initial)return;
            demand(documentBlocks.emplace(src.byId.at(id),Buffer(record.begin(),record.end())).second,
                "Conflicting sky record");
            skyRecords=true;
        };
        replace(skyKey,currentSky->sky,originalSky->sky);
        replace(sunKey,currentSky->sun,originalSky->sun);
    }
    for(auto& c:clouds)if(c.active!=c.original){
        auto& a=c.active->raw;
        documentBlocks.emplace(src.byId.at(c.id),Buffer(a.begin(),a.end()));
    }
    for(auto& cam:cameras)if(cam.edited){
        auto i=src.byId.at(cam.id);
        auto raw=src.rows[i].unpack(bytes);
        auto& b=cam.pose;
        // Also store the intrinsic XYZ angles used by Bryce's camera controls.
        double y=std::asin(std::clamp(-b[2],-1.,1.));
        double x=std::atan2(b[5],b[8]),z=std::atan2(b[1],b[0]);
        if(std::abs(std::cos(y))<1.e-8){x=std::atan2(-b[7],b[4]);z=0;}
        double angles[3]={x,y,z};
        std::memcpy(raw.data()+0x50c,angles,sizeof(angles));
        std::memcpy(raw.data()+0x55c,&cam.fov,8);
        std::memcpy(raw.data()+transformOffset,b.data(),sizeof(Basis));
        documentBlocks.emplace(i,std::move(raw));
    }
    if(view!=src.initialView){
        auto raw=src.rows.at(src.settings).unpack(bytes);
        put(raw.data()+212,view);
        documentBlocks.emplace(src.settings,std::move(raw));
    }
    constexpr size_t fresh=SIZE_MAX;
    struct Row {size_t index;Id id;const Buffer* payload;const SceneObject* edit;};
    std::vector<Row> plan;
    auto pair=[&](Id id,const Buffer* raw,const SceneObject* obj){
        plan.push_back({fresh,id,raw,obj});
        plan.push_back({fresh,UINT32_MAX,nullptr,nullptr});
    };
    for(size_t i=0;i<src.rows.size();++i){
        auto& b=src.rows[i];
        if(b.id==100){
            for(auto& e:src.extras)if(used.contains(e.id)){
                pair(e.id,&e.raw,nullptr);
                if(!e.persistence.empty())plan.back().payload=&e.persistence;
            }
            for(auto o:order)if(!src.original.contains(o->id))pair(o->id,nullptr,o);
            for(auto o:order)if(o->children&&!src.original.contains(o->id+1))
                pair(o->id+1,&lists.at(o->id+1),nullptr);
        }
        if(src.original.contains(b.id)&&!live.contains(b.id)&&!lists.contains(b.id)){++i;continue;}
        auto object=live.contains(b.id)?live.at(b.id):nullptr;
        const Buffer* custom=(b.id==100&&structure)?&graph:nullptr;
        if(lists.contains(b.id)&&structure)custom=&lists.at(b.id);
        if(documentBlocks.contains(i))custom=&documentBlocks.at(i);
        plan.push_back({i,b.id,custom,object});
    }
    auto rawFor=[&](const Row& r)->Buffer{
        if(r.payload)return *r.payload;
        auto& o=*r.edit;
        auto raw=o.prototype?*o.prototype:src.block(o.source).unpack(bytes);
        if(o.side && (o.fieldChanged||o.prototype)){
            demand(o.heights&&o.heights->size()==size_t(o.side)*o.side,"Invalid terrain");
            raw.resize(1548+2*o.heights->size());
            std::memcpy(raw.data()+1548,o.heights->data(),raw.size()-1548);
        }
        auto p=raw.data();
        if(o.name!=reinterpret_cast<const char*>(p+8)){
            std::memset(p+8,0,256);
            std::memcpy(p+8,o.name.data(),o.name.size());
        }
        if(flat())p[268]=Byte((p[268]&0xfe)|(selection&&o.id==active().id));
        if(!o.lamp){
            Id flags=le(p+272);
            flags=(flags&~0x38u)|o.role;
            if(flat()){
                bool grouped=std::none_of(objects.begin(),objects.end(),[&](const auto& root){return root.id==o.id;});
                flags=(flags&~0x10000000u)|(grouped?0x10000000u:0u);
                if(o.children)flags=(flags&~0x04000000u)|(grouped?0:0x04000000u);
                if(grouped&&o.role)flags|=64u;
            }
            storeLE(p+272,flags);
        }
        if(o.material){std::memcpy(p+276,"esab",4);storeLE(p+280,o.material);}
        if(o.lamp)o.lamp->encode(p);
        std::memcpy(p+transformOffset,o.pose.data(),sizeof(Basis));
        return raw;
    };
    Buffer head(src.header.begin(),src.header.end()),footer(src.footer.begin(),src.footer.end());
    auto capacity=std::max(src.table.size()/68,(plan.size()+31)/32*32);
    demand(capacity<=128ULL*1024*1024/68,"Too many BR7 records");
    Buffer index(capacity*68);
    if(!structure&&plan.size()==src.rows.size())std::copy(src.table.begin(),src.table.end(),index.begin());
    Destination out(path);
    out.write(head);
    for(size_t i=0;i<plan.size();++i){
        auto& r=plan[i];
        auto row=index.data()+68*i;
        if(r.index!=fresh)std::memcpy(row,src.table.data()+68*r.index,68);
        put(row,r.id);put(row+4,i);
        if(flat())put(row+8,i|1);
        if(r.index==fresh&&r.id==UINT32_MAX)std::memcpy(row+12,"Persistency",11);
        if(r.edit||r.payload){
            auto raw=rawFor(r);
            auto packed=codec().compress(raw);
            put(row+44,raw.size());put(row+48,out.pos);put(row+52,packed.size());
            out.write(packed);
        }else if(r.index!=fresh){
            auto& b=src.rows[r.index];
            if(b.at){put(row+48,out.pos);out.write(b.bytes(bytes));}
            else put(row+48,0);
        }
    }
    put(footer.data()+4,capacity);put(footer.data()+12,plan.size());
    put(head.data()+14,index.size());put(head.data()+18,out.pos);out.write(index);
    put(head.data()+26,out.pos);out.write(footer);
    out.finish(head);
    {
        Storage check(out.temp);
        demand(same(head,check.header)&&same(index,check.table)&&same(footer,check.footer)&&
               check.rows.size()==plan.size(),"BR7 index verification failed");
        for(size_t i=0;i<plan.size();++i){
            auto& r=plan[i];
            auto& b=check.rows[i];
            if(r.payload||r.edit){
                auto edited=b.unpack(check.source.data);
                demand(same(rawFor(r),edited),"BR7 record verification failed");
            }else if(r.index!=fresh)demand(same(src.rows[r.index].bytes(bytes),b.bytes(check.source.data)),
                                            "Unmodified BR7 record changed");
        }
    }
    bool skyChanged=std::any_of(clouds.begin(),clouds.end(),[](auto& c){return c.active!=c.original;});
    if(structure||plan.size()!=src.rows.size()||skyChanged||skyRecords||
       (flat()&&std::any_of(objects.begin(),objects.end(),[](auto& o){return bool(o.lamp);} ))){
        Scene reopened(out.temp);
        if(skyRecords){
            auto check=reopened.weather();
            demand(check.sky==currentSky->sky&&check.sun==currentSky->sun,"Sky or sunlight failed readback");
        }
        if(skyChanged)for(size_t n=0;n<clouds.size();++n)if(clouds[n].active)
            demand(reopened.cloud(n)==*clouds[n].active,"Cloud texture failed readback");
        demand(reopened.flat()&&reopened.shapes().size()==objects.size(),"Changed BR7 graph could not be reopened");
        auto verifyTree=[&](auto&& self,const SceneObject& a,const SceneObject& b)->void{
            demand(a.role==b.role&&bool(a.mesh)==bool(b.mesh)&&bool(a.children)==bool(b.children),
                   "Changed group or mesh failed readback");
            if(a.children){
                demand(a.children->size()==b.children->size(),"Group count failed readback");
                for(size_t k=0;k<a.children->size();++k)self(self,a.children->at(k),b.children->at(k));
            }
            demand(a.id==b.id&&a.kind==b.kind&&a.name==b.name&&a.material==b.material&&a.pose==b.pose&&
                   a.lamp==b.lamp&&a.gel==b.gel&&a.gradient==b.gradient,
                   "Changed BR7 object failed readback");
            if(auto m=findMaterial(a.material)){
                auto read=reopened.findMaterial(b.material);
                demand(read&&read->surface==m->surface,"BR7 material failed readback");
                auto verify=[&](Id key){
                    if(key&&textures.contains(key))demand(reopened.textures.contains(key)&&
                        reopened.textures.at(key)==textures.at(key),"BR7 texture failed readback");
                };
                for(auto key:m->surface.colorSource){
                    verify(key);
                    if(pictures.contains(key)){
                        auto& priorMap=pictures.at(key);
                        demand(reopened.pictures.contains(key),"Missing saved picture");
                        auto& newMap=reopened.pictures.at(key);
                        demand(priorMap.width==newMap.width&&priorMap.height==newMap.height&&priorMap.pixels==newMap.pixels,"BR7 picture failed readback");
                    }
                }
                if(a.mesh)demand(a.mesh->coords==b.mesh->coords&&a.mesh->uvIndices==b.mesh->uvIndices,"BR7 UV readback failed");
                for(auto key:m->surface.source)verify(key);
            }
        };
        for(size_t i=0;i<objects.size();++i)verifyTree(verifyTree,objects[i],reopened.shapes()[i]);
    }
    out.commit(path);
}
}
