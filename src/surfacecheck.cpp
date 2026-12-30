#include "scene.hpp"
#include <iostream>
using namespace bryce;
namespace fs=std::filesystem;
int wmain(int argc,wchar_t**argv){
  if(argc!=3)return 2;
  try{
    fs::path dir=argv[1];
    Scene scene(dir/"Default.br7"),lib(dir/"Primitives.br7"),sample(dir/"Glasswater-native-X.br7");
    scene.importMaterials(lib);
    scene.importMaterials(sample);
    scene.create(lib,"sphr");
    auto base=scene.active().material;
    auto b=scene.active().pose;b[9]=1.7;b[11]=1.7;scene.transform(b);
    scene.duplicate();
    b[9]=-1.7;b[11]=-1.7;b[10]=2.6;
    for(int i:{0,4,8})b[i]=1.6;
    scene.transform(b);
    auto finish=scene.findMaterial(base)->surface;
    finish.color={Surface::Color{.95f,.27f,.084f},{.57f,.14f,.03f},{1,.9f,.76f},{.84f,.66f,.42f},{.18f,.79f,.64f},{.32f,.43f,.87f}};
    finish.level={.83f,.13f,.61f,.07f,.23f,.16f,.41f,.65f,.18f,1.46f};
    scene.setSurface(base,finish,"Copper Light");
    if(!scene.step(false)||scene.active().material!=base||!scene.step(true))throw std::runtime_error("Material history");
    scene.saveCopy(argv[2]);
    Scene again(argv[2]);
    auto edited=again.findMaterial(again.active().material);
    if(!edited||edited->surface!=finish||again.shapes().at(1).material!=base)throw std::runtime_error("Material was shared or lost");
    std::cout<<edited->name<<" | "<<again.shapes().size()<<" objects | isolated surface, undo, redo, reopen\n";
    return 0;
  }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}