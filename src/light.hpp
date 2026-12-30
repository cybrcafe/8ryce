#pragma once
#include "resource.hpp"
#include <array>
#include <cmath>
#include <cstring>

namespace bryce {
// Only edit the validated part of a version 4 light. Keep its native units so
// merely opening the lab never quantizes a color or changes an untouched field.
struct Light {
    enum Field { Diffuse, Specular, Softness, Ambience, Intensity, Range, Count };
    enum Falloff { None, Linear, Squared, Ranged };
    using Color=std::array<float,3>;
    Color color{},ambient{};
    std::array<double,Count> native{};
    Id flags{};
    static constexpr Id noShadow=0x800u;
    static constexpr Id modes[]={0x400u,0,0x80000000u,0x20000000u};
    static constexpr Id mask=0xa0000400u;
    static constexpr double units[]={5,5,100,100,-100,10};
    static constexpr int limits[]={1000,1000,100,100,100,9999};
    bool operator==(const Light&)const=default;
    bool casts()const{return !(flags&noShadow);}
    Falloff falloff()const{
        for(int i=0;i<4;i++)if((flags&mask)==modes[i])return Falloff(i);
        return Linear;
    }
    void falloff(Falloff f){flags=(flags&~mask)|modes[f];}
    double value(int i)const{return (i==Intensity?100:0)+native.at(i)*units[i];}
    void set(int i,double v){native.at(i)=(v-(i==Intensity?100:0))/units[i];}
    bool valid()const{
        for(auto v:native)if(!std::isfinite(v)||std::abs(v)>1e7)return false;
        for(auto c:{color,ambient})for(auto v:c)if(!std::isfinite(v)||std::abs(v)>1e4)return false;
        return true;
    }
    static Light decode(const Byte* p){
        Light v;
        std::memcpy(&v.flags,p+272,4);
        std::memcpy(v.color.data(),p+1292,12);
        std::memcpy(v.native.data(),p+1304,48);
        std::memcpy(v.ambient.data(),p+1368,12);
        return v;
    }
    void encode(Byte* p)const{
        std::memcpy(p+272,&flags,4);
        std::memcpy(p+1292,color.data(),12);
        std::memcpy(p+1304,native.data(),48);
        std::memcpy(p+1368,ambient.data(),12);
    }
};
}
