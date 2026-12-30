#pragma once
#include "texture.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace bryce {
// BR7 stores sky v10 and sunlight v2 separately, with unaligned little-endian
// scalars. Keep their opaque tails, links and all unedited channels verbatim.
class Sky {
    friend class Scene;
    std::array<Byte,20364> sky{};
    std::array<Byte,1644> sun{};
    template<class T> T read(int key)const{
        T value{};
        auto bytes=key<0?Bytes(sun):Bytes(sky);
        if(size_t(std::abs(key))+sizeof(T)>bytes.size())throw std::out_of_range("Sky field");
        std::memcpy(&value,bytes.data()+std::abs(key),sizeof(T));return value;
    }
    template<class T> void write(int key,T value){
        (void)read<T>(key);
        std::memcpy((key<0?sun.data():sky.data())+std::abs(key),&value,sizeof(T));
    }
    static constexpr double rad=std::numbers::pi/180.;
public:
    enum Field {Disk,Glow,Shadows,Softness,Diffuse,Specular,
        HighCover,HighHeight,HighFrequency,HighAmplitude,HighSpeed,HighTurbulence,
        LowCover,LowHeight,LowFrequency,LowAmplitude,LowSpeed,LowTurbulence,
        FogDensity,FogThickness,FogBase,HazeDensity,HazeThickness,HazeBase,Azimuth,Altitude,Count};
    enum Toggle {Mist=1,GroundFog=0x10,Stratus=0x20,Cumulus=0x40,CastShadow=0x80,SunLight=0x100};
    bool on(Toggle t)const{return (read<Id>(t==SunLight?-272:268)&Id(t))!=0;}
    void enable(Toggle t,bool active){
        int key=t==SunLight?-272:268;
        auto bits=read<Id>(key);
        write(key,active?(bits|Id(t)):(bits&~Id(t)));
    }
    enum Swatch {Ambient=472,Dome=440,Fog=548,Haze=492,Day=-1496,Night=-1508};
    struct Range {int offset;double factor,bias,lo,hi;};
    // Values in Sky Lab units. Negative addresses refer to the sun record.
    inline static constexpr Range ranges[Count]={
        {20156,100,0,0,100},{20140,100,0,0,100},{464,-100,100,0,100},
        {-1320,100,0,0,100},{-1304,100,0,0,1000},{-1312,100,0,0,1000},
        {352,40,0,0,100},{280,.64,-3.125,0,100},{376,100,0,0,200},{368,100,0,0,500},
        {1120,100,0,0,100},{1136,100,0,0,100},
        {344,40,0,0,100},{272,.64,-3.125,0,100},{384,100,0,0,200},{360,100,0,0,500},
        {1128,100,0,0,100},{1144,100,0,0,100},
        {568,100,0,0,100},{560,1,0,0,100},{576,100,0,0,100},
        {504,20,0,0,100},{540,100,0,0,100},{524,200,-100,-100,100},
        {0,1,0,0,360},{0,1,0,-90,90}
    };
    using RGBValue=std::array<float,3>;
    std::array<Texture,2> layers{};
    bool operator==(const Sky&)const=default;
    double value(Field field)const{
        if(field==FogThickness)return 100*std::sqrt(read<double>(560)/5.);
        if(field==Azimuth)return std::fmod(360.+std::atan2(read<double>(-1520),read<double>(-1536))/rad,360.);
        if(field==Altitude)return std::asin(std::clamp(read<double>(-1528),-1.,1.))/rad;
        auto r=ranges[field];return read<double>(r.offset)*r.factor+r.bias;
    }
    // The Cloud Motion dials use degrees in the ground plane, +X toward +Z.
    double wind(int layer)const{
        if(layer<0||layer>1)throw std::out_of_range("Cloud direction");
        double d=read<double>(1104+8*layer);
        return std::isfinite(d)?std::fmod(d,360.)*rad:0.;
    }
    void wind(int layer,double angle){
        if(layer<0||layer>1||!std::isfinite(angle))throw std::out_of_range("Cloud direction");
        write(1104+8*layer,std::fmod(360.+std::fmod(angle,2*std::numbers::pi)/rad,360.));
    }
    void aim(double az,double alt){
        if(!(az>=0&&az<=360&&alt>=-90&&alt<=90))throw std::runtime_error("Invalid sun angles");
        write(-1520,std::sin(az*rad)*std::cos(alt*rad));
        write(-1528,std::sin(alt*rad));
        write(-1536,std::cos(az*rad)*std::cos(alt*rad));
    }
    void set(Field field,double v){
        auto r=ranges[field];
        if(!(v>=r.lo&&v<=r.hi))throw std::runtime_error("Value outside the Sky Lab range");
        if(field==Azimuth){aim(v,value(Altitude));return;}
        if(field==Altitude){aim(value(Azimuth),v);return;}
        double d=(v-r.bias)/r.factor;
        if(field==FogThickness)d=5.*v*v/10000.;
        write(r.offset,d);
        // Bryce changes both members of the linked glow and disk pairs.
        if(field==Disk||field==Glow)write(r.offset+8,d);
    }
    RGBValue color(Swatch k)const{return read<RGBValue>(k);}
    void color(Swatch k,RGBValue c){
        for(float v:c)if(!(v>=0&&v<=1))throw std::runtime_error("Invalid sky color");
        write(k,c);
    }
    bool valid()const{
        for(int i=0;i<Count;i++)if(!(std::abs(value(Field(i)))<1e6))return false;
        for(auto k:{Ambient,Dome,Fog,Haze,Day,Night})
            for(float c:color(k))if(!(std::abs(c)<1e5f))return false;
        return std::abs(std::hypot(read<double>(-1520),read<double>(-1528),read<double>(-1536))-1)<1e-4;
    }
};
}
