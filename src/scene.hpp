#pragma once
#include "resource.hpp"
#include "sky.hpp"
#include "light.hpp"
#include <memory>
#include <optional>
#include <deque>

namespace bryce {
using Basis=std::array<double,12>;
struct Surface {
    using Color=std::array<float,3>;
    std::array<Color,6> color{};
    enum Channel {Diffuse,Ambient,Specular,Transparent,Reflect,Bump,Displacement,Metal,Anisotropy,Refract,Density,Edge,Fuzzy,Quality,Count};
    bool volume=false;
    std::array<float,Count> level{};
    std::array<Id,6> colorSource{};
    std::array<Id,Count> source{};
    bool operator==(const Surface&)const=default;
    Id rgb(size_t index)const;
};
struct PictureMap {
    std::string name;
    int width=0,height=0;
    std::vector<Id> pixels; // Top-down ARGB
};
struct MeshData {
    using Vec=std::array<double,3>;
    using Face=std::array<Id,3>;
    std::vector<Vec> points,normals;
    using UV=std::array<float,2>;
    std::vector<UV> coords;
    std::vector<Face> triangles,normalIndices,uvIndices;
    Vec low{},high{};
};
struct SceneObject {
    using Children=std::vector<SceneObject>;
    std::shared_ptr<const Children> children;
    std::shared_ptr<const MeshData> mesh;
    Id role=0; // native Boolean bits 8 positive, 16 negative, 32 intersect
    Id id{},source{},material{};
    std::string name,kind;
    Basis original,pose,local;
    std::optional<Light> lamp;
    Id gel{},gradient{};
    Id family=0;
    double tube=1,ring=3;
    int side=0;
    using Field=std::vector<std::uint16_t>;
    std::shared_ptr<const Field> heights;
    std::shared_ptr<const std::vector<Byte>> prototype;
    bool fieldChanged=false;
    bool operator==(const SceneObject&)const=default;
};
inline Basis composePose(const Basis& outer,const Basis& inner){
    Basis r{};
    for(int j=0;j<12;j+=3)for(int k=0;k<3;++k)
        r[j+k]=outer[k]*inner[j]+outer[3+k]*inner[j+1]+outer[6+k]*inner[j+2]+(j==9?outer[9+k]:0.);
    return r;
}
struct Camera {
    std::string name;
    Basis local,pose;
    double fov=0, scale=1;
    Id id=0;
    bool edited=false;
    bool operator==(const Camera&)const=default;
};
class Scene {
    struct Storage;
    std::unique_ptr<Storage> disk;
    std::vector<SceneObject> objects;
    using State=std::optional<SceneObject>;
    using SkyLayer=std::shared_ptr<const Texture>;
    struct Cloud { Id id{}; SkyLayer original,active; };
    std::array<Cloud,2> clouds{};
    using SkyState=std::shared_ptr<const Sky>;
    SkyState originalSky,currentSky;
    Id skyKey{},sunKey{};
    struct Change {
        size_t index,prior;
        bool hadSelection;
        State before,after;
        std::uint64_t from,to;
        struct Capture { Camera before,after;int from,to; };
        std::optional<Capture> camera;
        SkyLayer priorCloud{},newCloud{};
        SkyState priorSky{},newSky{};
        std::shared_ptr<const SceneObject::Children> oldList{},newList{};
    };
    std::uint64_t version=0,sequence=0;
    void restore(const Change&,bool forward);
    bool commit(size_t index,State before,State after);
    Id freshId();
    std::string uniqueName(std::string name)const;
    std::deque<Change> old,next;
    size_t selected=0;
public:
    std::vector<Camera> cameras;
    struct Material {Id id;std::string name;Surface surface;};
    const Material* findMaterial(Id id)const;
    using TextureEdits=std::unordered_map<Id,Texture>;
    TextureEdits textures;
    std::unordered_map<Id,PictureMap> pictures;
    Id addPicture(const std::filesystem::path& file);
    std::unordered_map<Id,std::string> libraries;
    void loadVolumes(const std::filesystem::path& folder);
    bool atmosphereLoaded=false;
    void loadPresets(const std::filesystem::path& installed);
    void readLinks(const Surface&);
    bool setSurface(Id base,const Surface&,std::string name,const TextureEdits& changes={});
    std::vector<Material> materials;
    bool flat()const;
    std::uint64_t revision()const{return version;}
    const Texture& cloud(size_t layer);
    Sky weather();
    bool setWeather(const Sky& value);
    bool setCloud(size_t layer,const Texture& texture);
    bool capture(int number,Basis pose,double fov);
    bool create(const Scene& library,const std::string& kind,bool waterPlane=false);
    std::vector<Id> marked;
    bool markedAt(size_t i)const;
    void toggle(size_t index);
    bool replaceList(SceneObject::Children list,size_t choice);
    bool group();
    bool ungroup();
    bool booleanRole(Id role);
    bool importOBJ(const std::filesystem::path& path,const Scene& library);
    bool duplicate();
    bool erase();
    bool attributes(std::string name,Basis pose,Id material,int role=-1);
    bool setLight(const Light&);
    bool terrain(std::shared_ptr<const SceneObject::Field> heights);
    void importMaterials(const Scene& library);
    int width=640,height=480,view=7;
    bool selection=false;
    void select(size_t i){marked.clear();if(i<objects.size()){selected=i;selection=true;}else selection=false;}
    bool transform(Basis pose);
    bool preview(Basis pose);
    explicit Scene(const std::filesystem::path& path);
    ~Scene();
    Scene(const Scene&)=delete;
    Scene& operator=(const Scene&)=delete;
    const auto& shapes()const{return objects;}
    const SceneObject& active()const{return objects.at(selected);}
    size_t index()const{return selected;}
    void cycle(bool reverse);
    bool dirty()const;
    bool step(bool redo);
    bool evaluate(const std::string& handle,int displacement,Basis& output)const;
    bool apply(const std::string& handle,int displacement);
    void saveCopy(const std::filesystem::path& path)const;
};
}
