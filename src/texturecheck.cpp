#include "scene.hpp"
#include <iostream>
using namespace bryce;
namespace fs=std::filesystem;
int wmain(int argc,wchar_t** argv){
 if(argc!=4)return 2;
 try{
    Scene s(fs::path(argv[1])/"Copper.br7");
    s.loadPresets(argv[2]);
    Id wave=0;
    for(auto& [id,t]:s.textures)if(s.libraries.contains(id)&&t.name()=="Waves2"&&s.libraries.at(id)=="Basic")wave=id;
    if(!wave)throw std::runtime_error("No Waves2 preset");
    auto f=*s.findMaterial(s.active().material);
    auto& a=f.surface;
    a.colorSource[0]=a.source[Surface::Bump]=wave;
    a.level[Surface::Reflect]=.17f;a.level[Surface::Transparent]=0;
    s.setSurface(f.id,a,"Wave copper");
    auto first=s.active().material;
    auto assigned=*s.findMaterial(first);
    auto src=assigned.surface.colorSource[0];
    auto t=s.textures.at(src);
    if(t.read(0,false).x!=137||t.read(0,false).z!=156)throw std::runtime_error("Preset conversion");
    s.select(1);
    s.attributes(s.active().name,s.active().pose,first);
    s.select(2);
    t.set(Texture::palette(0),0x193377);t.set(Texture::palette(0)+4,0x689622);t.set(Texture::palette(0)+8,0xc8ea8a);
    auto v=t.read(0,false);v.x=72;v.y=95;v.z=80;v.xy=15;t.write(0,false,v);
    s.setSurface(first,assigned.surface,"Patina",{{src,t}});
    if(!s.step(false)||s.active().material!=first||!s.step(true))throw std::runtime_error("Texture history");
    s.saveCopy(argv[3]);
    Scene r(argv[3]);auto& m=r.findMaterial(r.active().material)->surface;
    if(m.colorSource[0]==src||m.colorSource[0]!=m.source[Surface::Bump]||
       r.textures.at(m.colorSource[0])!=t||r.textures.at(src)!=s.textures.at(src))
        throw std::runtime_error("Shared texture or lost data");
    std::cout<<s.libraries.size()<<" presets | "<<t.name()<<" | two materials | links, undo, redo, readback OK\n";
    return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
