#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "preview.hpp"
#include <cmath>
#include <array>
#include <cstring>
#include <algorithm>
#include <numeric>
#include <execution>

namespace bryce::preview {
namespace cpu {
using std::asin;using std::atan2;using std::cos;using std::exp;using std::round;using std::sin;using std::floor;using std::pow;using std::fmax;using std::fmin;using std::fabs;using std::sqrt;
#define GLOBAL
#define LIGHT_PROGRAM(...) __VA_ARGS__
#include "lighting.inl"
#include "atmosphere.inl"
#include "optics.inl"
#undef LIGHT_PROGRAM
#undef GLOBAL
}
namespace {
constexpr char source[] =
"#define GLOBAL __global\ntypedef struct { float x,y,z,w; } F;\n"
#define LIGHT_PROGRAM(...) #__VA_ARGS__
#include "lighting.inl"
#include "atmosphere.inl"
#include "optics.inl"
#undef LIGHT_PROGRAM
R"cl(
__kernel void primary(__global const F* camera,__global const F* shapes,int count,int width,int height,__global F* hits,
                      __global const F* fields,int terrainCount,__global const Height16* heights,int stride,__global const F* optics,int objectCount){
    int i=(int)get_global_id(0);
    if(objectCount){
        traceOptics(i%width-width/2,i/width-height/2,camera,optics,objectCount,hits+stride*i,fields,terrainCount,heights);
        return;
    }
    tracePrimary(i%width-width/2,i/width-height/2,camera,shapes,count,hits+stride*i,fields,terrainCount,heights);
}
__kernel void localLights(__global const F* pixels,__global const F* lamps,int n,
                           __global const F* blockers,int m,__global uint* rgb,
                           __global const F* fields,int terrainCount,__global const Height16* heights,__global const F* sun,
                           __global const F* hits,__global const uint* colors,int optical,
                           __global const F* sky,__global const float* ranges,int hasSky,__global const uint* base){
    unsigned i=(unsigned)get_global_id(0);
    unsigned c=base[i];
    if(!hasSky||ranges[i]<1.e29f){
        if(optical)c=combineOptics(c,hits+18*i,colors+4*i,sun[2].w,sky);
        if(n||terrainCount)c=illuminate(pixels+4*i,lamps,n,blockers,m,c,fields,terrainCount,heights,sun);
    }
    rgb[i]=hasSky?skyPrimary(c,sky,ranges[i],i):c;
}
)cl";

// Each array is immutable for the life of a terrain edit. Reuse both
// the CPU hierarchy and the device buffer when only the view changes.
struct GridCache {
    std::vector<std::weak_ptr<const Packets::Grid>> keys;
    std::vector<std::uint16_t> heights;
    size_t samples=0,revision=0;
    void prepare(const Packets& p){
        if(p.fields.size()!=p.maps.size()*4)throw std::runtime_error("Missing terrain transform");
        bool same=keys.size()==p.maps.size();
        for(size_t i=0;same&&i<keys.size();i++)same=keys[i].lock()==p.maps[i];
        if(same)return;
        GridCache next;
        next.revision=revision+1;
        size_t count=0;
        for(size_t i=0;i<p.maps.size();i++){
            const int n=int(p.fields[4*i].w);
            if(n<2||n>32767||!p.maps[i]||p.maps[i]->size()!=size_t(n)*n)
                throw std::runtime_error("Invalid terrain grid");
            count+=size_t(cpu::fieldSize(n));
        }
        next.heights.reserve(count);
        for(size_t i=0;i<p.maps.size();i++){
            auto& data=*p.maps[i];
            int n=int(p.fields[4*i].w);
            next.keys.emplace_back(p.maps[i]);
            next.samples+=data.size();
            next.heights.insert(next.heights.end(),data.begin(),data.end());
            for(int z=0;z<n-1;z+=8)for(int x=0;x<n-1;x+=8){
                std::uint16_t low=65535,high=0;
                for(int v=z;v<=std::min(z+8,n-1);v++){
                    auto row=data.data()+size_t(v)*n;
                    for(int u=x;u<=std::min(x+8,n-1);u++){
                        low=std::min(low,row[u]);high=std::max(high,row[u]);
                    }
                }
                next.heights.push_back(low);next.heights.push_back(high);
            }
        }
        *this=std::move(next);
    }
};
GridCache& cache(const Packets& scene){
    static thread_local GridCache grids;
    grids.prepare(scene);
    return grids;
}
template<class Work> void parallelRows(int rows,Work work){
    std::vector<int> order(rows);
    std::iota(order.begin(),order.end(),0);
    if(rows<150)std::for_each(order.begin(),order.end(),work);
    else std::for_each(std::execution::par,order.begin(),order.end(),work);
}
// OpenCL 1.2, loaded only from Windows' system directory on demand.
// The CPU and GPU consume identical packets. No CPU OpenCL devices are selected.
class Compute {
    using H=void*;
    using U=unsigned;
    using Bits=unsigned long long;
    using Notify=void (WINAPI*)(const char*,const void*,size_t,void*);
    using Callback=void (WINAPI*)(H,void*);
    HMODULE dll{};
    H context{},queue{},program{},kernel{},primary{};
    std::array<H,13> buffer{};
    std::array<size_t,13> capacity{};
    template<class T> void bind(T& fn,const char* name){
        auto p=GetProcAddress(dll,name);
        if(!p)throw std::runtime_error(name);
        static_assert(sizeof(p)==sizeof(fn));std::memcpy(&fn,&p,sizeof(p));
    }
#define API(ret,name,...) ret (WINAPI* name)(__VA_ARGS__)={}
    API(int,clGetPlatformIDs,U,H*,U*);
    API(int,clGetDeviceIDs,H,Bits,U,H*,U*);
    API(int,clGetDeviceInfo,H,U,size_t,void*,size_t*);
    API(H,clCreateContext,const intptr_t*,U,const H*,Notify,void*,int*);
    API(H,clCreateCommandQueue,H,H,Bits,int*);
    API(H,clCreateProgramWithSource,H,U,const char**,const size_t*,int*);
    API(int,clBuildProgram,H,U,const H*,const char*,Callback,void*);
    API(int,clGetProgramBuildInfo,H,H,U,size_t,void*,size_t*);
    API(H,clCreateKernel,H,const char*,int*);
    API(H,clCreateBuffer,H,Bits,size_t,void*,int*);
    API(int,clEnqueueWriteBuffer,H,H,U,size_t,size_t,const void*,U,const H*,H*);
    API(int,clEnqueueReadBuffer,H,H,U,size_t,size_t,void*,U,const H*,H*);
    API(int,clSetKernelArg,H,U,size_t,const void*);
    API(int,clEnqueueNDRangeKernel,H,H,U,const size_t*,const size_t*,const size_t*,U,const H*,H*);
    API(int,clReleaseMemObject,H);
    API(int,clReleaseKernel,H);
    API(int,clReleaseProgram,H);
    API(int,clReleaseCommandQueue,H);
    API(int,clReleaseContext,H);
#undef API
    static void check(int result,const char* where){
        if(result)throw std::runtime_error(std::string(where)+" ("+std::to_string(result)+")");
    }
    void initialize(){
        dll=LoadLibraryExW(L"OpenCL.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!dll)throw std::runtime_error("The OpenCL driver is unavailable");
#define LOAD(name) bind(name,#name)
        LOAD(clGetPlatformIDs);LOAD(clGetDeviceIDs);LOAD(clGetDeviceInfo);
        LOAD(clCreateContext);LOAD(clCreateCommandQueue);LOAD(clCreateProgramWithSource);
        LOAD(clBuildProgram);LOAD(clGetProgramBuildInfo);LOAD(clCreateKernel);LOAD(clCreateBuffer);
        LOAD(clEnqueueWriteBuffer);LOAD(clEnqueueReadBuffer);LOAD(clSetKernelArg);LOAD(clEnqueueNDRangeKernel);
        LOAD(clReleaseMemObject);LOAD(clReleaseKernel);LOAD(clReleaseProgram);LOAD(clReleaseCommandQueue);LOAD(clReleaseContext);
#undef LOAD
        H platforms[32]{},device{};U count=0;
        check(clGetPlatformIDs(32,platforms,&count),"Platforms");
        for(U i=0;i<std::min(32u,count);i++){
            H d{};
            if(!clGetDeviceIDs(platforms[i],4,1,&d,nullptr)&&d){device=d;break;}
        }
        if(!device)throw std::runtime_error("No OpenCL GPU found");
        char name[512]{};
        check(clGetDeviceInfo(device,0x102b,sizeof(name),name,nullptr),"GPU name");
        int err=0;
        context=clCreateContext(nullptr,1,&device,nullptr,nullptr,&err);check(err,"Context");
        queue=clCreateCommandQueue(context,device,0,&err);check(err,"Queue");
        const char* code=source;
        program=clCreateProgramWithSource(context,1,&code,nullptr,&err);check(err,"Program");
        if(clBuildProgram(program,1,&device,"-cl-std=CL1.2",nullptr,nullptr)){
            char log[8192]{};
            clGetProgramBuildInfo(program,device,0x1183,sizeof(log)-1,log,nullptr);
            throw std::runtime_error(std::string("OpenCL build failed. ")+log);
        }
        kernel=clCreateKernel(program,"localLights",&err);check(err,"Kernel");
        primary=clCreateKernel(program,"primary",&err);check(err,"Primary kernel");
        deviceName=name;
    }
    void upload(int slot,const void* data,size_t n){
        if(!capacity[slot]||n>capacity[slot]){
            if(buffer[slot])clReleaseMemObject(buffer[slot]);
            int err=0;capacity[slot]=std::max(size_t(16),n);
            buffer[slot]=clCreateBuffer(context,(slot==3||slot==9)?1:4,capacity[slot],nullptr,&err);
            check(err,"Allocation");
        }
        if(n&&data)check(clEnqueueWriteBuffer(queue,buffer[slot],1,0,n,data,0,nullptr,nullptr),"Upload");
    }
    size_t uploaded=SIZE_MAX;
    void uploadFields(const Packets& scene,const GridCache& grid){
        upload(4,scene.fields.data(),scene.fields.size()*sizeof(F));
        if(uploaded!=grid.revision){
            upload(5,grid.heights.data(),grid.heights.size()*sizeof(std::uint16_t));
            uploaded=grid.revision;
        }
    }
    size_t primaryRays=0,litSamples=0;
    bool failed=false;
    std::string deviceName;
public:
    std::string status="No GPU pass yet.",geometry;
    std::uint64_t generation=0;
    size_t pixels=0;
    std::vector<F> lastSky;
    std::string lastStatus;
    std::uint64_t handle()const{return failed||!pixels?0:generation;}
    void invalidate(){++generation;pixels=0;}
    void cloudStatus(double t,bool cached){
        status=lastStatus;
        if(!lastSky[13].x&&!lastSky[53].x)return;
        status+=lastSky[27].z>0?"\nGPU volumetric clouds":"\nGPU cloud sheets";
        status+=" at "+std::to_string(t).substr(0,std::to_string(t).find('.')+4)+" s";
        if(cached)status+="   (reused geometry)";
    }
    bool replay(std::uint64_t id,double t,std::span<Id> frame){
        if(!id||id!=handle()||pixels!=frame.size())return false;
        try{
            // During playback only the time in the sky packet changes.
            // The kernel always starts from the original surface colors.
            lastSky[7].w=float(t);
            upload(10,lastSky.data(),lastSky.size()*sizeof(F));
            check(clEnqueueNDRangeKernel(queue,kernel,1,nullptr,&pixels,nullptr,0,nullptr,nullptr),"Cloud animation");
            check(clEnqueueReadBuffer(queue,buffer[9],1,0,frame.size_bytes(),frame.data(),0,nullptr,nullptr),"Frame readback");
            cloudStatus(t,true);
            return true;
        }catch(const std::exception& e){failed=true;status=std::string("CPU fallback. ")+e.what();return false;}
    }
    ~Compute(){
        for(auto b:buffer)if(b)clReleaseMemObject(b);
        if(primary)clReleaseKernel(primary);
        if(kernel)clReleaseKernel(kernel);
        if(program)clReleaseProgram(program);
        if(queue)clReleaseCommandQueue(queue);
        if(context)clReleaseContext(context);
        if(dll)FreeLibrary(dll);
    }
    bool trace(const Packets& scene,const std::array<F,6>& camera,int w,int h,std::span<F> result){
        if(failed)return false;
        try{
            if(!primary)initialize();
            auto& grid=cache(scene);
            uploadFields(scene,grid);
            int fields=int(scene.maps.size());
            upload(0,camera.data(),sizeof(camera));
            upload(2,scene.blocks.data(),scene.blocks.size()*sizeof(F));
            upload(3,nullptr,result.size_bytes());
            int n=int(scene.blocks.size()/4);
            auto arg=[&](U k,auto& value){check(clSetKernelArg(primary,k,sizeof(value),&value),"Ray argument");};
            arg(0,buffer[0]);arg(1,buffer[2]);arg(2,n);arg(3,w);arg(4,h);arg(5,buffer[3]);
            arg(6,buffer[4]);arg(7,fields);arg(8,buffer[5]);arg(9,scene.hitStride);
            upload(7,scene.optics.data(),scene.optics.size()*sizeof(F));
            int objects=scene.objectCount;
            arg(10,buffer[7]);arg(11,objects);
            size_t total=size_t(w)*h;
            check(clEnqueueNDRangeKernel(queue,primary,1,nullptr,&total,nullptr,0,nullptr,nullptr),"Primary rays");
            check(clEnqueueReadBuffer(queue,buffer[3],1,0,result.size_bytes(),result.data(),0,nullptr,nullptr),"Ray readback");
            primaryRays=(scene.firstBand?0:primaryRays)+total;
            geometry="\nPrimary rays   "+std::to_string(primaryRays);
            if(fields){
                geometry+="\nTerrain   "+std::to_string(fields)+" grid"+(fields==1?"":"s")+", "+
                    std::to_string(grid.samples)+" height samples";
                if(fields==1)geometry+=" ("+std::to_string(int(scene.fields[0].w))+" x "+std::to_string(int(scene.fields[0].w))+")";
            }
            if(scene.meshes)geometry+="\nGPU meshes   "+std::to_string(scene.meshes)+"    Triangles   "+std::to_string(scene.triangles);
            if(scene.pictures)geometry+="\nGPU bitmaps   "+std::to_string(scene.pictures)+"    UV triangles   "+std::to_string(scene.uvFaces)+(scene.smoothMaps?"    Bilinear":"    Point");
            if(scene.groups)geometry+="\nGroups   "+std::to_string(scene.groups)+"    GPU Boolean expressions   "+std::to_string(scene.booleans);
            if(objects&&(scene.reflectivePlanes||scene.mirrors)){
                geometry+="\nReflective or refractive planes   "+std::to_string(scene.reflectivePlanes)
                    +"\nOther optical surfaces   "+std::to_string(scene.mirrors)
                    +"\nReflection and refraction pass complete";
            }
            status="OpenCL GPU   "+deviceName+geometry;
            return true;
        }catch(const std::exception& e){failed=true;status=std::string("CPU fallback. ")+e.what();return false;}
    }
    bool run(const Packets& scene,std::span<Id> rgb){
        invalidate();
        if(failed)return false;
        try{
            if(!kernel)initialize();
            uploadFields(scene,cache(scene));
            upload(6,scene.daylight.data(),sizeof(scene.daylight));
            int fields=int(scene.maps.size());
            upload(0,scene.samples.data(),scene.samples.size()*sizeof(F));
            upload(1,scene.lights.data(),scene.lights.size()*sizeof(F));
            upload(2,scene.blocks.data(),scene.blocks.size()*sizeof(F));
            upload(3,nullptr,16); // existing geometry buffer, or an unused binding for a light-only pass
            upload(8,scene.pathColors.data(),scene.pathColors.size()*sizeof(Id));
            upload(9,nullptr,rgb.size_bytes());
            upload(12,rgb.data(),rgb.size_bytes());
            upload(10,scene.sky.data(),scene.sky.size()*sizeof(F));
            upload(11,scene.ranges.data(),scene.ranges.size()*sizeof(float));
            int hasSky=scene.sky.empty()?0:1;
            int optical=scene.pathColors.empty()?0:1;
            int n=int(scene.lights.size()/8),m=int(scene.blocks.size()/4);
            auto arg=[&](U k,auto& value){check(clSetKernelArg(kernel,k,sizeof(value),&value),"Argument");};
            arg(0,buffer[0]);arg(1,buffer[1]);arg(2,n);arg(3,buffer[2]);arg(4,m);arg(5,buffer[9]);
            arg(6,buffer[4]);arg(7,fields);arg(8,buffer[5]);arg(9,buffer[6]);
            arg(10,buffer[3]);arg(11,buffer[8]);arg(12,optical);
            arg(13,buffer[10]);arg(14,buffer[11]);arg(15,hasSky);arg(16,buffer[12]);
            size_t total=rgb.size();
            check(clEnqueueNDRangeKernel(queue,kernel,1,nullptr,&total,nullptr,0,nullptr,nullptr),"Dispatch");
            std::vector<Id> result(total);
            check(clEnqueueReadBuffer(queue,buffer[9],1,0,rgb.size_bytes(),result.data(),0,nullptr,nullptr),"Readback");
            std::copy(result.begin(),result.end(),rgb.begin());
            litSamples=(scene.firstBand?0:litSamples)+total;
            status="OpenCL GPU   "+deviceName+geometry;
            if(hasSky){
                status+="\nGPU sky and atmosphere   "+std::to_string(litSamples)+" camera samples";
                status+=scene.sky[13].x>0?"\nStratus on":"\nStratus off";
                status+=scene.sky[53].x>0?"    Cumulus on":"    Cumulus off";
                int volumes=int(scene.sky[92].x),slabs=0;
                for(int i=0;i<volumes;++i)if(scene.sky[93+i*mediumStride].w==1.f)++slabs;
                if(volumes)status+="\nGPU material volumes   "+std::to_string(volumes)+"    Cloud slabs   "+std::to_string(slabs);
            }
            if(n||fields)status+="\nDirect lighting   "+std::to_string(litSamples)+" samples, "+std::to_string(n)+(n==1?" local light":" local lights");
            if(optical)status+="\nGPU reflection compositing complete";
            if(fields&&scene.daylight[1].w>0)status+="\nTerrain sunlight and shadow pass complete";
            if(hasSky){
                lastSky=scene.sky;lastStatus=status;
                if(scene.firstBand)pixels=total;
                cloudStatus(lastSky[7].w,false);
            }
            return true;
        }catch(const std::exception& e){failed=true;status=std::string("CPU fallback. ")+e.what();return false;}
    }
};
Compute& gpu(){static thread_local Compute cl;return cl;}
}
std::string info(){return gpu().status;}
std::uint64_t playbackHandle(){return gpu().handle();}
bool playback(std::uint64_t handle,double seconds,std::span<Id> frame){
    return gpu().replay(handle,seconds,frame);
}
std::vector<F> Packets::trace(const std::array<F,6>& camera,int w,int h,bool hardware)const{
    if(hardware){gpu().invalidate();gpu().geometry.clear();}
    int n=int(blocks.size()/4);
    auto& grid=cache(*this);
    bool any=!fields.empty()||!optics.empty();
    for(int i=0;i<n;i++)if(blocks[4*i].w==1){any=true;break;}
    if(!any)return {};
    std::vector<F> result(size_t(w)*h*hitStride);
    if(hardware&&gpu().trace(*this,camera,w,h,result))return result;
    parallelRows(h,[&](int y){
        if(!optics.empty()){
            for(int x=0;x<w;x++)cpu::traceOptics(x-w/2,y-h/2,camera.data(),optics.data(),objectCount,
                result.data()+hitStride*(y*w+x),fields.data(),int(maps.size()),grid.heights.data());
            return;
        }
        for(int x=0;x<w;x++)cpu::tracePrimary(x-w/2,y-h/2,camera.data(),blocks.data(),n,
            result.data()+hitStride*(y*w+x),fields.data(),int(maps.size()),grid.heights.data());
    });
    return result;
}
void Packets::apply(std::span<Id> rgb,bool hardware,std::span<const F> hits)const{
    if(!pathColors.empty()&&(pathColors.size()!=rgb.size()*4||hits.size()!=rgb.size()*18))
        throw std::runtime_error("Incomplete optical render pass");
    bool lit=!lights.empty()||!fields.empty();
    if(rgb.empty()||(!lit&&sky.empty()&&pathColors.empty()))return;
    if((lit&&samples.size()!=rgb.size()*4)||(!pathColors.empty()&&sky.empty())||
       (!sky.empty()&&(sky.size()<93||sky[92].x<0||sky[92].y<0||
          93+mediumStride*size_t(sky[92].x)+8*size_t(sky[92].y)!=sky.size()||ranges.size()!=rgb.size())))
        throw std::runtime_error("Incomplete lighting or atmosphere pass");
    if(hardware&&gpu().run(*this,rgb))return;
    auto& grid=cache(*this);
    parallelRows(int((rgb.size()+511)/512),[&](int row){
        auto start=size_t(row)*512;
        for(size_t i=start;i<std::min(start+512,rgb.size());i++){
            Id c=rgb[i];
            if(sky.empty()||ranges[i]<1.e29f){
                if(!pathColors.empty())c=cpu::combineOptics(c,hits.data()+18*i,pathColors.data()+4*i,daylight[2].w,sky.data());
                if(lit)c=cpu::illuminate(samples.data()+i*4,lights.data(),int(lights.size()/8),
                    blocks.data(),int(blocks.size()/4),c,fields.data(),int(maps.size()),grid.heights.data(),daylight.data());
            }
            rgb[i]=sky.empty()?c:cpu::skyPrimary(c,sky.data(),ranges[i],unsigned(i));
        }
    });
}
}
