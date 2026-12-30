#pragma once
#include "scene.hpp"
#include <algorithm>
#include <cmath>

namespace bryce {
struct V3 {
    double x{},y{},z{};
    V3 operator+(V3 v)const{return {x+v.x,y+v.y,z+v.z};}
    V3 operator-(V3 v)const{return {x-v.x,y-v.y,z-v.z};}
    V3 operator*(double s)const{return {x*s,y*s,z*s};}
    double dot(V3 v)const{return x*v.x+y*v.y+z*v.z;}
    V3 unit()const;
};
struct View {
    V3 eye,right,up,forward;
    double focal=1,zoom=1,offsetX=0,offsetY=0,pivot=1;
    int number=7;
    bool ortho=false;
    void reset(const Scene&,int view);
    bool record(Scene&)const;
    bool operator==(const View&)const=default;
    void rotate(double horizontal,double vertical,double roll=0);
    void pan(int dx,int dy){offsetX+=dx;offsetY+=dy;}
    V3 cam(V3 point)const;
    V3 drag(V3 origin,int dx,int dy)const;
};
struct Hit {
    int object=-1;
    Rect bounds{};
    int count=0;
};
// The animation clock is shared by Sky Lab, the navigator, playback and
// document output. BR7 speed/turbulence remain properties of the two layers.
struct CloudState {
    static constexpr int fps=24, last=10*fps;
    double seconds=0;
    std::array<double,2> direction{};
    bool overrideWind=false;
    bool volume=true;
    int frame()const{return int(std::round(seconds*fps));}
    void seek(int n){seconds=std::clamp(n,0,last)/double(fps);}
};
class Viewport {
    std::unordered_map<Id,Image> doc;
    Rect imageArea{};
    int stride=0;
    std::vector<int> hits;
    Image band(const Scene&,const Sky*,bool,const Light*,bool,int width,int rows,int fullHeight,int firstRow)const;
public:
    View view;
    CloudState clouds;
    std::vector<Hit> projected;
    std::vector<Rect> grips;
    std::vector<Rect> buttons;
    std::vector<Id> buttonIds;
    static Image volumeBall(const Surface&,const Texture*,const Texture*,bool);
    static double baseY(const SceneObject&);
    static V3 dimensions(const SceneObject&);
    int density=2,paper=0;
    bool shadows=true,dark=false,hardware=true,smoothMaps=false;
    explicit Viewport(const std::filesystem::path&);
    void draw(Image& target,Rect area,const Scene* scene);
    // Small shaded scene view in the control palette, independent of file thumbnails.
    Image nano(const Scene& scene,const Sky* sky=nullptr,bool full=false,const Light* draft=nullptr,int resolution=1,bool isolated=false)const;
    Image renderDocument(const Scene&,const Sky*)const;
    int pick(int x,int y)const;
    bool inside(int x,int y)const{return imageArea.contains(x,y);}
};
}

