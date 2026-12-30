#pragma once
#include "resource.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numbers>

namespace bryce {
// Normalized working record. Offsets are file offsets, never native pointers.
// Preserve opaque fields, including mapping and animation metadata.
struct Texture {
    std::array<Byte,1588> raw{};
    bool operator==(const Texture&)const=default;
    Id word(size_t i)const{Id n;std::memcpy(&n,raw.data()+i,4);return n;}
    void set(size_t i,Id n){std::memcpy(raw.data()+i,&n,4);}
    float real(size_t i)const{float f;std::memcpy(&f,raw.data()+i,4);return std::isfinite(f)?f:0;}
    void number(size_t i,float f){std::memcpy(raw.data()+i,&f,4);}
    void wide(size_t i,double v){std::memcpy(raw.data()+i,&v,8);}
    std::string name()const{
        auto start=raw.begin()+8;
        return std::string(start,std::find(start,start+256,Byte(0)));
    }
    int count()const{return int(std::clamp(word(504),1u,3u));}
    static constexpr int part(int n){return 584+272*n;}
    static constexpr int palette(int n){return n<0?572:part(n)+84;}
    static constexpr int filter(int n){return n<0?548:part(n)+60;}
    static constexpr int noise(int n,bool phase){return n<0?520:part(n)+(phase?32:8);}
    // Low two bits hold dimension minus one, six bits hold the type.
    // The upper byte stores modulation*10 + the octave index.
    struct Noise {
        int type,mode,octaves,dimension;
        float xy,yz,x,y,z;
    };
    Noise read(int n,bool phase)const{
        int k=noise(n,phase);
        Id p=word(k);
        // Standard noise has five floats. Phase also carries a leading intensity.
        if(!phase&&n>=0)k-=4;
        return {int((p>>2)&63),int((p>>8)/10),int((p>>8)%10)+1,int(p&3)+1,
            real(k+8),real(k+12),real(k+16),real(k+20),real(k+24)};
    }
    void write(int n,bool phase,const Noise& v){
        if(n<0||n>2||v.type<0||v.type>=50||v.mode<0||v.mode>=13||
           v.octaves<1||v.octaves>10||v.dimension<1||v.dimension>3)
            throw std::runtime_error("Unsupported noise parameters");
        int k=noise(n,phase);
        set(k,Id((v.mode*10+v.octaves-1)*256+v.type*4+v.dimension-1));
        if(!phase)k-=4;
        number(k+8,v.xy);number(k+12,v.yz);number(k+16,v.x);number(k+20,v.y);number(k+24,v.z);
        // Keep the on-disk transform and octave/dimension cache synchronized.
        int matrix=part(n)+(phase?184:96);
        double a=(v.xy+(phase?90.:0.))*std::numbers::pi/180.;
        double b=v.yz*std::numbers::pi/180.,ca=std::cos(a),sa=std::sin(a),cb=std::cos(b),sb=std::sin(b);
        double c=phase?1./360:1.;
        double data[]={ca*v.x,sa*cb*v.x,-sa*sb*v.x,-sa*v.y,ca*cb*v.y,ca*sb*v.y,0,sb*v.z,cb*v.z};
        for(int i=0;i<9;++i)wide(matrix+8*i,c*data[i]);
        set(matrix+80,Id(v.octaves-1));set(matrix+84,Id(v.dimension-1));
    }
    bool valid()const{return word(4)==1&&word(500)==2&&word(504)>=1&&word(504)<=3;}
    static Texture fromPreset(Bytes data){
        Texture out;
        if(data.size()!=out.raw.size())return out;
        std::copy(data.begin(),data.end(),out.raw.begin());
        if(out.word(4)==0x01000000){
            auto reverse=[&](int a,int b,int stride){
                for(;a<b;a+=stride)std::reverse(out.raw.begin()+a,out.raw.begin()+a+stride);
            };
            reverse(0,8,4);reverse(264,276,4);reverse(276,500,8);
            reverse(500,584,4);
            for(int i=0;i<3;i++){
                int k=part(i);reverse(k,k+96,4);reverse(k+96,k+168,8);
                reverse(k+168,k+184,4);reverse(k+184,k+256,8);reverse(k+256,k+272,4);
            }
            reverse(1400,1404,4);reverse(1404,1508,8);reverse(1508,1588,4);
        }
        if(out.valid())return out;
        if(out.word(4)!=1||out.word(500)!=1)return {};
        // Older BRT entries store integer directions and frequencies.
        out.set(0,1);out.set(500,2);
        for(int i=-1;i<3;i++){
            for(bool phase:{false,true}){
                if(i<0&&phase)continue;
                int k=noise(i,phase);
                for(int j=4;j<=(phase||i<0?24:20);j+=4)out.number(k+j,float(int(out.word(k+j))));
            }
        }
        return out;
    }
};
}
