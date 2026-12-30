#include "viewport.hpp"
#include <iostream>
#include <algorithm>
#include <cmath>
using namespace bryce;
namespace fs=std::filesystem;
int wmain(int argc,wchar_t** argv){
    if(argc!=4)return 2;
    try{
        fs::path dir=argv[1],data=argv[2];
        Scene s(dir/"Default.br7"),lib(dir/"Primitives.br7"),gallery(dir/"Glasswater-native-X.br7");
        s.importMaterials(lib);s.importMaterials(gallery);
        auto ensure=[](bool ok,const char* why){if(!ok)throw std::runtime_error(why);};
        ensure(s.flat()&&lib.flat()&&gallery.flat(),"Partial starter scene");
        s.select(0);ensure(s.erase()&&s.shapes().empty()&&s.step(false)&&!s.dirty(),"Undo");
        Palette palette(data/"createpalette.dat");
        std::array<Id,10> ids{30,70,100,120,150,180,210,250,280,40};
        size_t i=0;
        for(auto& o:lib.shapes()){
            auto id=ids.at(i);
            auto it=std::find_if(palette.items().begin(),palette.items().end(),[&](auto& k){return k.id==id;});
            ensure(it!=palette.items().end(),"Missing primitive control");
            auto r=it->bounds;int hitX=(r.left+r.right)/2,hitY=(r.top+r.bottom)/2;
            Action a;ensure(palette.press(hitX,hitY)&&palette.release(hitX,hitY,a)&&a.id==id,"Palette action");
            ensure(s.create(lib,o.kind),"Create");
            std::cout<<o.name<<" ";
            i++;
            if(id==30){ensure(s.erase(),"Delete");continue;}
            auto b=s.active().pose;
            if(o.side){
                b[9]=4;b[11]=4;b[4]=1.85;b[10]=1.85;
                auto field=std::make_shared<SceneObject::Field>(*o.heights);
                auto m=o.side/2;
                for(int z=-12;z<=12;z++)for(int x=-12;x<=12;x++){
                    double falloff=std::max(0.,1-std::hypot(x,z)/12.);
                    auto& h=(*field)[(m+z)*o.side+m+x];h=uint16_t(std::min(65535.,h+falloff*5000));
                }
                ensure(s.terrain(field)&&s.step(false)&&s.step(true),"Height edit");
            }else{
                double x1=((i-2)%4-1.5)*2.45,z1=-1.45-2.55*((i-2)/4);
                b[9]=(x1+z1)*.70710678118;b[11]=(x1-z1)*.70710678118;
            }
            if(id==150){
                auto glass=std::find_if(s.materials.begin(),s.materials.end(),[](auto& m){return m.name=="Glass, Standard";});
                ensure(glass!=s.materials.end(),"Missing material");
                s.attributes("Glass Cube",b,glass->id);
            }else s.transform(b);
        }
        ensure(s.duplicate()&&s.erase()&&s.step(false)&&s.step(true),"Duplicate history");
        s.select(4);
        View director;director.reset(s,7);
        director.rotate(.14,-.09);director.focal*=.97;
        auto saved=s.cameras;
        ensure(director.record(s)&&s.step(false)&&s.cameras==saved&&s.step(true),"Camera undo");

        s.saveCopy(argv[3]);Scene check(argv[3]);
        ensure(check.flat()&&check.shapes().size()==10&&check.active().name=="Glass Cube"&&
            *check.shapes().back().heights==*s.shapes().back().heights,"Reopened scene");
        View restored;restored.reset(check,7);
        auto shift=restored.eye-director.eye;
        ensure(shift.dot(shift)<1.e-16 && std::abs(restored.focal-director.focal)<1.e-8 &&
               restored.forward.dot(director.forward)>.999999,"Stored camera");
        std::cout<<"\nCamera and lens read back. "<<sizeof(void*)*8<<"-bit core: "<<check.shapes().size()<<" objects, "<<check.cameras.size()<<" cameras, "
                 <<check.active().name<<", "<<s.shapes().back().heights->size()<<" terrain samples preserved\n";
        return 0;
    }catch(const std::exception& ex){std::cerr<<ex.what()<<"\n";return 1;}
}
