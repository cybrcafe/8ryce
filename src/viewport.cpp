#include "viewport.hpp"
#include "preview.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <limits>
#include <execution>
#include <numeric>

namespace bryce {
namespace {
constexpr double pi=std::numbers::pi,nearZ=.001;
V3 row(const Basis& b,int i){return {b[i],b[i+1],b[i+2]};}
V3 point(const Basis& b,V3 v){return row(b,9)+row(b,0)*v.x+row(b,3)*v.y+row(b,6)*v.z;}
V3 world(const SceneObject& o,V3 v){return point(o.pose,point(o.local,v));}
SceneObject inWorld(const SceneObject& parent,SceneObject child){
    child.pose=composePose(composePose(parent.pose,parent.local),child.pose);return child;
}
V3 extents(const SceneObject& o){
    if(o.mesh){
        auto& a=o.mesh->low;auto& b=o.mesh->high;
        return {(b[0]-a[0])*.5,(b[1]-a[1])*.5,(b[2]-a[2])*.5};
    }
    if(o.kind=="toru")return {o.ring+o.tube,o.tube,o.ring+o.tube};
    if(o.kind=="hfld")return {o.side*.5,32768,o.side*.5};
    if(o.kind=="plne")return {10,0,10};
    if(o.kind=="slab")return {10,1,10};
    if(o.kind=="cube"||o.kind=="pyra"||o.kind=="lcube"||o.kind=="lpyrm")return {.5,.5,.5};
    if(o.kind=="circ"||o.kind=="sqre")return {1,0,1};
    return {1,1,1};
}
V3 heightPoint(const SceneObject& o,int i,int j,int n){
    const int x=std::min(o.side-1,o.side*i/n),z=std::min(o.side-1,o.side*j/n);
    return world(o,{double(x)-.5*o.side,double((*o.heights)[size_t(z)*o.side+x])-32768,double(z)-.5*o.side});
}
void turn(V3& a,V3& b,double t){
    const auto v=a;
    a=v*std::cos(t)+b*std::sin(t);
    b=b*std::cos(t)-v*std::sin(t);
}
Rect intersect(Rect a,Rect b){
    return {std::max(a.left,b.left),std::max(a.top,b.top),std::min(a.right,b.right),std::min(a.bottom,b.bottom)};
}
void blend(Id& dst,Id src,int a){
    if(a<1)return;
    if(a>=255){dst=src|0xff000000;return;}
    constexpr Id rb=0xff00ff, g=0xff00;
    dst=0xff000000|((((src&rb)*a+(dst&rb)*(256-a))>>8)&rb)|((((src&g)*a+(dst&g)*(256-a))>>8)&g);
}
#include "skyview.inl"
struct Screen {double x,y;};
struct Canvas {
    Image& frame;
    Rect clip;
    const View& v;
    double cx,cy;
    int stride;
    int* hits;
    int object=-1;
    Hit* stats=nullptr;
    Id color=0;
    int alpha=255;
    bool stipple=false;
    Screen project(V3 c)const{
        double factor=v.focal*v.zoom/(v.ortho?1:c.z);
        return {cx+factor*c.x,cy-factor*c.y};
    }
    void plot(int x,int y,double weight){
        if(!clip.contains(x,y))return;
        blend(frame.pixels[size_t(y)*frame.width+x],color,int(alpha*weight+.5));
        if(object>=0 && weight>=.45)hits[size_t(y-clip.top)*stride+x-clip.left]=object;
    }
    void line(Screen a,Screen b){
        if(!std::isfinite(a.x+a.y+b.x+b.y))return;
        double dx=b.x-a.x,dy=b.y-a.y,t0=0,t1=1;
        auto edge=[&](double p,double q){
            if(p==0)return q>=0;
            if(p<0)t0=std::max(t0,q/p);
            else t1=std::min(t1,q/p);
            return t0<=t1;
        };
        if(!edge(-dx,a.x-clip.left)||!edge(dx,clip.right-1-a.x)||
           !edge(-dy,a.y-clip.top)||!edge(dy,clip.bottom-1-a.y))return;
        b={a.x+dx*t1,a.y+dy*t1};
        a={a.x+dx*t0,a.y+dy*t0};
        auto bound=[](double x){return int(std::clamp(std::round(x),-1000000.,1000000.));};
        if(stats){
            auto& r=stats->bounds;
            r.left=std::min(r.left,bound(std::min(a.x,b.x)));
            r.top=std::min(r.top,bound(std::min(a.y,b.y)));
            r.right=std::max(r.right,bound(std::max(a.x,b.x))+1);
            r.bottom=std::max(r.bottom,bound(std::max(a.y,b.y))+1);
            stats->count++;
        }
        bool steep=std::abs(dy)>std::abs(dx);
        if(steep){std::swap(a.x,a.y);std::swap(b.x,b.y);}
        if(b.x<a.x)std::swap(a,b);
        double slope=b.x>a.x?(b.y-a.y)/(b.x-a.x):0;
        int end=bound(b.x),start=bound(a.x);
        double y=a.y+(start-a.x)*slope;
        for(int x=start;x<=end;++x,y+=slope){
            if(stipple && (x%3))continue;
            int j=int(std::floor(std::clamp(y,-1000000.,1000000.)));
            double f=y-j;
            // A small symmetric footprint keeps the two sets of lines on the
            // front and back of a curved surface from forming hard black bands.
            double fringe=std::min(.14,.14*std::abs(1-2*f));
            if(steep){
                plot(j,x,(1-f)*(1-fringe));plot(j+1,x,f*(1-fringe));
                if(fringe>.01)plot(f<.5?j-1:j+2,x,fringe);
            }else{
                plot(x,j,(1-f)*(1-fringe));plot(x,j+1,f*(1-fringe));
                if(fringe>.01)plot(x,f<.5?j-1:j+2,fringe);
            }
        }
    }
    void edge(V3 a,V3 b){
        a=v.cam(a);b=v.cam(b);
        if(a.z<nearZ && b.z<nearZ)return;
        if(a.z<nearZ)a=a+(b-a)*((nearZ-a.z)/(b.z-a.z));
        if(b.z<nearZ)b=b+(a-b)*((nearZ-b.z)/(a.z-b.z));
        line(project(a),project(b));
    }
};
template<class F> void grid(Canvas& c,int columns,int rows,F sample){
    // Two consecutive rows suffice even for a large height field.
    std::vector<V3> prev(columns+1);
    for(int j=0;j<=rows;++j){
        V3 left{};
        for(int i=0;i<=columns;++i){
            V3 current=sample(i,j);
            if(i)c.edge(left,current);
            if(j)c.edge(prev[i],current);
            left=prev[i]=current;
        }
    }
}
void geometry(Canvas& c,const SceneObject& o,int detail){
    if(o.children){
        for(auto& child:*o.children)geometry(c,inWorld(o,child),detail);
        return;
    }
    if(o.mesh){
        auto& m=*o.mesh;
        auto vertex=[&](Id index){auto& v=m.points[index];return world(o,{v[0],v[1],v[2]});};
        // The wireframe detail setting never reduces rendered triangles.
        size_t step=1+m.triangles.size()/(size_t(3000)<<std::min(6,detail*2));
        for(size_t j=0;j<m.triangles.size();j+=step){
            auto f=m.triangles[j];auto a=vertex(f[0]),b=vertex(f[1]),d=vertex(f[2]);
            c.edge(a,b);c.edge(b,d);c.edge(d,a);
        }
        return;
    }
    if(o.lamp){
        // Draw only the light envelope. A lamp has no opaque preview mesh.
        auto line=[&](V3 a,V3 b){c.edge(world(o,a),world(o,b));};
        int n=24<<detail;
        if(o.kind=="lsphr"){
            for(int k=0;k<3;k++)for(int i=0;i<n;i++){
                auto ring=[&](int j){
                    double angle=2*pi*j/n,x=std::cos(angle),y=std::sin(angle);
                    return k==0?V3{x,y,0}:k==1?V3{x,0,y}:V3{0,x,y};
                };
                line(ring(i),ring(i+1));
                if(i%(n/8)==0)line(ring(i)*.45,ring(i));
            }
        }else{
            bool square=o.kind=="lpyrm"||o.kind=="lcube";
            bool spot=o.kind=="lpyrm"||o.kind=="lcone";
            if(square)n=4;
            auto rim=[&](int i,bool top){
                double t=2*pi*i/n+(square?pi/4:0.);
                double r=top&&spot?0:square?std::sqrt(.5):1.;
                return V3{r*std::cos(t),(top?1:-1)*(square?.5:1.),r*std::sin(t)};
            };
            for(int i=0;i<n;i++){
                line(rim(i,false),rim(i+1,false));
                if(!spot)line(rim(i,true),rim(i+1,true));
                if(square||i%(n/8)==0)line(rim(i,false),rim(i,true));
            }
            line({0,square?.5:1.,0},{0,square?-.5:-1.,0});
        }
        return;
    }
    if(o.kind=="slab"){
        for(double h:{-1.,1.})for(int i=-10;i<=10;i+=2){
            c.edge(world(o,{double(i),h,-10}),world(o,{double(i),h,10}));
            c.edge(world(o,{-10,h,double(i)}),world(o,{10,h,double(i)}));
        }
        for(double x:{-10.,10.})for(double z:{-10.,10.})c.edge(world(o,{x,-1,z}),world(o,{x,1,z}));
    }else if(o.kind=="plne"){
        int n=10;
        for(int i=-n;i<=n;i+=2){
            c.edge(world(o,{double(i),0,-10}),world(o,{double(i),0,10}));
            c.edge(world(o,{-10,0,double(i)}),world(o,{10,0,double(i)}));
        }
    }else if(o.kind=="cube"){
        for(int i=0;i<8;++i)for(int k:{1,2,4})if(!(i&k)){
            auto corner=[&](int n){return world(o,{n&1?.5:-.5,n&2?.5:-.5,n&4?.5:-.5});};
            c.edge(corner(i),corner(i+k));
        }
    }else if(o.kind=="pyra"||o.kind=="sqre"){
        bool flat=o.kind=="sqre";
        auto corner=[&](int n){
            double r=flat?1:.5;
            return world(o,{(n&1)?r:-r,flat?0.:-.5,(n&2)?r:-r});
        };
        for(int i=0;i<4;i++){
            c.edge(corner(i),corner(i^(i==0||i==3?1:2)));
            if(!flat)c.edge(corner(i),world(o,{0,.5,0}));
        }
    }else if(o.kind=="cylr"||o.kind=="cone"||o.kind=="circ"){
        const int n=24<<detail;
        bool disk=o.kind=="circ",cone=o.kind=="cone";
        auto pt=[&](int i,bool top){
            auto a=i*2*pi/n;
            auto r=(cone&&top)?0.:1.;
            return world(o,{r*std::cos(a),disk?0.:top?1.:-1.,r*std::sin(a)});
        };
        for(int i=0;i<n;i++){
            c.edge(pt(i,false),pt(i+1,false));
            if(!disk){
                if(!cone)c.edge(pt(i,true),pt(i+1,true));
                if(i%2==0)c.edge(pt(i,false),pt(i,true));
            }
        }
    }else if(o.kind=="hfld"){
        int n=std::min(o.side-1,16<<detail);
        grid(c,n,n,[&](int i,int j){return heightPoint(o,i,j,n);});
    }else if(o.kind=="sphr"){
        const int n=24<<detail;
        grid(c,n,n/2,[&](int i,int j){
            double a=i*(2*pi/n),t=j*(2*pi/n)-pi/2,r=std::cos(t);
            return world(o,{r*std::cos(a),std::sin(t),r*std::sin(a)});
        });
    }else if(o.kind=="toru"){
        const int n=24<<detail;
        grid(c,n,n/2,[&](int i,int j){
            double a=i*(2*pi/n),t=j*(4*pi/n),r=o.ring+o.tube*std::cos(t);
            return world(o,{r*std::cos(a),o.tube*std::sin(t),r*std::sin(a)});
        });
    }
}
// The edit handles follow world bounds. In particular a tilted torus is
// a transformed circle swept by a transformed ball, not a transformed box.
double support(const SceneObject& o,V3 dir){
    auto origin=world(o,{});
    if(o.children){
        double value=-1.e30;
        for(auto& child:*o.children){
            auto v=inWorld(o,child);
            value=std::max(value,dir.dot(world(v,{})-origin)+support(v,dir));
        }
        return value;
    }
    double x=dir.dot(world(o,{1,0,0})-origin), y=dir.dot(world(o,{0,1,0})-origin), z=dir.dot(world(o,{0,0,1})-origin);
    if(o.mesh){
        auto& lo=o.mesh->low;auto& hi=o.mesh->high;
        return x*(x<0?lo[0]:hi[0])+y*(y<0?lo[1]:hi[1])+z*(z<0?lo[2]:hi[2]);
    }
    if(o.kind=="sphr"||o.kind=="lsphr")return std::hypot(x,y,z);
    if(o.kind=="cylr"||o.kind=="lcyln")return std::hypot(x,z)+std::abs(y);
    if(o.kind=="circ")return std::hypot(x,z);
    if(o.kind=="cone"||o.kind=="lcone")return std::max(std::hypot(x,z)-y,y);
    if(o.kind=="pyra"||o.kind=="lpyrm")return .5*std::max(std::abs(x)+std::abs(z)-y,y);
    if(o.kind=="toru")return o.ring*std::hypot(x,z)+o.tube*std::hypot(x,y,z);
    auto d=extents(o);
    return std::abs(d.x*x)+std::abs(d.y*y)+std::abs(d.z*z);
}
void shadow(Canvas& c,const SceneObject& o,bool selected){
    // Orthogonal projection of the body's footprint onto the ground.
    if(o.children){for(auto& child:*o.children)shadow(c,inWorld(o,child),selected);return;}
    if(o.lamp||o.kind=="plne"||o.kind=="hfld")return;
    auto center=row(o.pose,9);center.y=0;
    std::array<Screen,64> ring{};
    double y0=c.clip.bottom,y1=c.clip.top;
    for(int k=0;k<64;++k){
        double angle=k*pi/32;
        V3 axis{std::cos(angle),0,std::sin(angle)};
        // Finite derivative of the support function gives the matching contact point.
        constexpr double da=.00001;
        V3 tangent{-axis.z,0,axis.x};
        double derivative=(support(o,axis+tangent*da)-support(o,axis-tangent*da))/(2*da);
        auto p=c.v.cam(center+axis*support(o,axis)+tangent*derivative);
        if(p.z<nearZ)return;
        ring[k]=c.project(p);
        y0=std::min(y0,ring[k].y);y1=std::max(y1,ring[k].y);
    }
    c.color=selected?0xf77373:0x666666;c.alpha=selected?72:30;
    for(int y=c.clip.top;y<c.clip.bottom;y++){
        if(y<y0||y>y1)continue;
        double lo=c.clip.right,hi=c.clip.left;
        for(int k=0;k<64;++k){
            auto a=ring[k],b=ring[(k+1)%64];
            if((a.y>y)==(b.y>y))continue;
            double x=a.x+(b.x-a.x)*(y-a.y)/(b.y-a.y);
            lo=std::min(lo,x);hi=std::max(hi,x);
        }
        if(lo<hi)c.line({lo,double(y)},{hi,double(y)});
    }
}
}
V3 V3::unit()const{double n=std::sqrt(dot(*this));return n>1e-10?*this*(1/n):V3{};}
void View::reset(const Scene& scene,int index){
    static const std::array<const char*,8> names{"perspective","top","right","front","left","back","bottom","director"};
    number=std::clamp(index,0,7);
    auto it=std::find_if(scene.cameras.begin(),scene.cameras.end(),[&](const Camera& c){return c.name==names[number];});
    if(it==scene.cameras.end())throw std::runtime_error("Missing camera in this document");
    right=row(it->pose,0).unit();up=row(it->pose,3).unit();forward=row(it->pose,6).unit();
    eye=point(it->pose,row(it->local,9));
    ortho=number>0 && number<7;
    // Calibrated to the saved 60 degree Director view. Other lenses and
    // orthographic scale are still estimates until more documents are matched.
    focal=ortho ? scene.height*it->scale/8 : scene.height*std::sqrt(.75)/std::tan(it->fov*.5);
    pivot=std::max(.5,-eye.dot(forward));
    offsetX=offsetY=0;zoom=1;
}
bool View::record(Scene& scene)const{
    if(ortho)throw std::runtime_error("Switch to Director or Camera first.");
    Basis b{right.x,right.y,right.z,up.x,up.y,up.z,forward.x,forward.y,forward.z,eye.x,eye.y,eye.z};
    return scene.capture(number,b,2*std::atan(scene.height*std::sqrt(.75)/focal));
}
V3 View::cam(V3 p)const{
    auto d=p-eye;
    return {right.dot(d),up.dot(d),forward.dot(d)};
}
void View::rotate(double x,double y,double z){
    auto focus=eye+forward*pivot;
    turn(forward,right,x);turn(forward,up,y);turn(right,up,z);
    eye=focus-forward*pivot;
}
V3 View::drag(V3 origin,int dx,int dy)const{
    return (right*dx-up*dy)*((ortho?1:std::max(.001,cam(origin).z))/(zoom*focal));
}
Viewport::Viewport(const std::filesystem::path& dir){
    Composite c(dir/"docwindow.dat");
    for(auto& r:c.records("ImageIV32ARGB"))if(r.id<10||r.id==14||(r.id>=100&&r.id<=105))
        doc.emplace(r.id,Image::decode(r));
}
void Viewport::draw(Image& target,Rect area,const Scene* scene){
    projected.clear();grips.clear();buttons.clear();buttonIds.clear();hits.clear();imageArea={};
    area=intersect(area,{0,0,target.width,target.height});
    if(area.width()<=0||area.height()<=0)return;
    const auto& tex=doc.at(100+paper);
    for(int y=area.top;y<area.bottom;++y){
        auto dst=target.pixels.data()+size_t(y)*target.width+area.left;
        auto src=tex.pixels.data()+size_t((y-area.top)%tex.height)*tex.width;
        for(int x=0;x<area.width();++x)dst[x]=src[x%tex.width]|0xff000000;
    }
    if(!scene)return;
    int w=std::max(1,int(scene->width*view.zoom)),h=std::max(1,int(scene->height*view.zoom));
    int left=area.left+(area.width()-w)/2+int(view.offsetX),top=area.top+(area.height()-h)/2+int(view.offsetY);
    Rect crop{left,top,left+w,top+h};
    auto clip=intersect(crop,area);
    if(clip.width()<=0||clip.height()<=0)return;
    imageArea=clip;stride=clip.width();
    hits.assign(size_t(stride)*clip.height(),-1);
    Canvas c{target,area,view,left+w*.5,top+h*.5,stride,hits.data()};
    double x0=left-1.,y0=top-1.,x1=left+double(w),y1=top+double(h);
    c.alpha=140;c.color=0x555555;
    c.line({x0,y0},{x1,y0});c.line({x1,y0},{x1,y1});c.line({x1,y1},{x0,y1});c.line({x0,y1},{x0,y0});
    c.clip=clip;c.stipple=true;c.alpha=65;
    c.line({x0,y0},{x1,y1});c.line({x1,y0},{x0,y1});c.stipple=false;
    if(!view.ortho && std::abs(view.up.y)>.0001){
        auto horizon=[&](double x){return c.cy+(view.forward.y*view.focal*view.zoom+view.right.y*(x-c.cx))/view.up.y;};
        c.color=0x078364;c.alpha=131;c.line({x0,horizon(x0)},{x1,horizon(x1)});
    }
    auto& objects=scene->shapes();
    if(shadows)for(size_t i=0;i<objects.size();i++)shadow(c,objects[i],scene->selection&&i==scene->index());
    projected.resize(objects.size());
    auto drawOne=[&](size_t i,bool selected){
        auto& o=objects[i];
        selected|=scene->markedAt(i);
        c.object=int(i);
        auto& hit=projected[i];
        hit={int(i),{clip.right,clip.bottom,clip.left,clip.top},0};
        c.stats=&hit;
        c.color=selected?0xf63d3d:o.lamp?0x946700:o.family==2?0xb937c4:0x555555;
        c.alpha=dark?175:selected?65:o.kind=="plne"?85:o.kind=="hfld"?65:64;
        geometry(c,o,density);
    };
    for(size_t i=0;i<objects.size();i++)if(!scene->selection||i!=scene->index())drawOne(i,false);
    if(!scene->selection)return;
    drawOne(scene->index(),true);
    const auto& o=scene->active();
    const auto& hit=projected[scene->index()];
    if(!hit.count)return;
    c.stats=nullptr;c.object=-1;
    const V3 hi{support(o,{1,0,0}),support(o,{0,1,0}),support(o,{0,0,1})};
    const V3 neg{support(o,{-1,0,0}),support(o,{0,-1,0}),support(o,{0,0,-1})};
    const auto center=world(o,{})+(hi-neg)*.5,d=(hi+neg)*.5;
    auto corner=[&](int n){return center+V3{n&1?d.x:-d.x,n&2?d.y:-d.y,n&4?d.z:-d.z};};
    c.color=0x9a4444;c.alpha=24;
    for(int n=0;n<8;++n)for(int k:{1,2,4})if(!(n&k))c.edge(corner(n),corner(n+k));
    auto grip=[&](V3 p,bool face){
        auto pos=view.cam(p);
        if(pos.z<=nearZ)return;
        auto pt=c.project(pos);
        if(pt.x<clip.left||pt.y<clip.top||pt.x>=clip.right||pt.y>=clip.bottom)return;
        int x=int(std::round(pt.x)),y=int(std::round(pt.y));
        grips.push_back({x-3,y-3,x+4,y+4});
        c.color=face?0x484848:0;c.alpha=255;
        for(int j=-1;j<=1;j++)for(int i=-1;i<=1;i++)c.plot(x+i,y+j,1);
    };
    for(int i=0;i<8;++i)grip(corner(i),false);
    for(double sign:{-1.,1.}){
        grip(center+V3{sign*d.x,0,0},true);grip(center+V3{0,sign*d.y,0},true);grip(center+V3{0,0,sign*d.z},true);
    }
    int x=std::clamp(hit.bounds.right+13,area.left,std::max(area.left,area.right-18));
    int y=std::clamp(hit.bounds.top-1,area.top,std::max(area.top,area.bottom-120));
    for(Id key:{1,7,9,8,3,4,0,2,14,6}){
        if(key==3&&scene->marked.empty())continue;
        if(key==4&&(!scene->marked.empty()||!o.children))continue;
        if((key==0||key==2)&&o.children)continue;
        if(key==0&&o.lamp)continue;
        if(key==2 && (o.kind=="plne"||o.kind=="sphr"||o.kind=="cube"))continue;
        target.draw(doc.at(key),x,y);
        buttonIds.push_back(key);buttons.push_back({x,y,x+17,y+13});
        y+=13;
    }
}
double Viewport::baseY(const SceneObject& o){
    return world(o,{}).y-support(o,{0,-1,0});
}
V3 Viewport::dimensions(const SceneObject& o){
    if(o.children){
        auto g=o;for(int j=0;j<9;++j)g.pose[j]=j%4==0?1.:0.;
        auto span=[&](V3 a,int k){return (support(g,a)+support(g,a*(-1)))*std::sqrt(row(o.pose,k).dot(row(o.pose,k)));};
        return {span({1,0,0},0),span({0,1,0},3),span({0,0,1},6)};
    }
    auto e=extents(o);
    auto axis=[&](int j){
        return 2*std::hypot(e.x*o.local[j],e.y*o.local[3+j],e.z*o.local[6+j])*std::sqrt(row(o.pose,3*j).dot(row(o.pose,3*j)));
    };
    return {axis(0),axis(1),axis(2)};
}
int Viewport::pick(int x,int y)const{
    if(!imageArea.contains(x,y))return -1;
    for(int r=0;r<=4;r++)for(int j=-r;j<=r;j++)for(int i=-r;i<=r;i++){
        if(std::max(std::abs(i),std::abs(j))!=r || !imageArea.contains(x+i,y+j))continue;
        auto id=hits[size_t(y+j-imageArea.top)*stride+x+i-imageArea.left];
        if(id>=0)return id;
    }
    return -1;
}

Image Viewport::nano(const Scene& s,const Sky* sky,bool full,const Light* draft,int resolution,bool isolated)const{
    const int factor=std::clamp(resolution,1,8);
    if(factor==8&&!full){
        Image result{640,480,std::vector<Id>(640*480)};
        for(int y=0;y<480;y+=160){
            auto strip=band(s,sky,false,draft,isolated,1280,320,960,2*y);
            std::copy(strip.pixels.begin(),strip.pixels.end(),result.pixels.begin()+size_t(y)*640);
        }
        return result;
    }
    return band(s,sky,full,draft,isolated,160*factor,120*factor,120*factor,0);
}
Image Viewport::renderDocument(const Scene& s,const Sky* sky)const{
    const int w=s.width,h=s.height;
    if(w<1||h<1||size_t(w)*h>SIZE_MAX/sizeof(Id))throw std::runtime_error("Invalid document dimensions");
    Image result{w,h,std::vector<Id>(size_t(w)*h)};
    // Keep the working set independent of document height. Each output pixel
    // covers a 2x2 group, and no group crosses a strip boundary.
    const int rows=std::max(1,115200/w);
    for(int y=0;y<h;y+=rows){
        auto strip=band(s,sky,false,nullptr,false,w*2,2*std::min(rows,h-y),h*2,y*2);
        std::copy(strip.pixels.begin(),strip.pixels.end(),result.pixels.begin()+size_t(y)*w);
    }
    return result;
}
// The Materials Lab and the camera use the same DTE packet and transfer function.
static void encodeMedium(std::vector<preview::F>& media,const Surface& m,const Texture* densityTex,
    const Texture* colorTex,const SceneObject& o,int kind,V3 center,V3 dx,V3 dy,V3 dz,bool full){
    using F=preview::F;
    auto pack=[](V3 a,float w=0.f){return F{float(a.x),float(a.y),float(a.z),w};};
    auto readScalar=[](const Texture& texture,int k,double def){
        double v;std::memcpy(&v,texture.raw.data()+276+8*k,8);
        return std::isfinite(v)&&std::abs(v)<1.e6?v:def;
    };
    const auto start=media.size();media.resize(start+preview::mediumStride);
    F* v=media.data()+start;
    v[0]=pack(center,float(kind));v[1]=pack(dx,float(o.ring));v[2]=pack(dy,float(o.tube));v[3]=pack(dz);
    auto level=[&](int i){return std::clamp(m.level[i],0.f,i==Surface::Fuzzy?3.f:1.f);};
    v[4]={level(Surface::Density),level(Surface::Edge),level(Surface::Fuzzy),level(Surface::Quality)};
    auto tint=[&](int i,float w){const auto& c=m.color[i];return F{c[0],c[1],c[2],w};};
    v[5]=tint(0,level(Surface::Diffuse));v[6]=tint(1,level(Surface::Ambient));
    v[7]=tint(5,level(Surface::Transparent));v[8]=tint(4,level(Surface::Specular));
    auto link=[&](Id id,int index){
        const auto* tex=index==10?densityTex:colorTex;
        if(!id||!tex)return 0.f;
        const auto& t=*tex;
        auto get=[&](int i){return float(std::clamp(readScalar(t,i,i<3?1.:0.),-10000.,10000.));};
        v[index]={get(0),get(1),get(2),0};
        v[index+1]={get(3),get(4),get(5),0};
        v[index+2]={get(6),get(7),get(8),0};
        auto layer=v+16+(index==10?0:40);
        layer[1]={float(t.count()),t.word(564)?1.f:0.f,.5f,0};
        Daylight::encodeTexture(layer,sample::Shader(t),.067);
        return 1.f;
    };
    Id density=m.source[Surface::Density],color=m.colorSource[0];
    v[9].x=link(density,10);
    v[9].y=color&&density==color?v[9].x:2.f*link(color,13);
    v[9].z=float(m.source[Surface::Transparent]&&m.source[Surface::Transparent]==density);
    v[9].w=full?1.f:0.f;
}
Image Viewport::volumeBall(const Surface& m,const Texture* densityTex,const Texture* colorTex,bool useGpu){
    preview::Packets packets;
    auto& s=packets.sky;
    s.resize(93);
    // Sample a five-unit diameter ball in an orthographic preview.
    s[0]={2.5f/39,0,0,96};s[1]={0,-2.5f/39,0,47.5f};s[2]={0,0,1,47.5f};
    s[3]={-.48f,.64f,-.6f,0};s[4]={1,1,1,0};s[5]={1,1,1,1};
    s[10].x=1;s[11]={0,0,-5,1};s[92]={1,0,0,0};
    encodeMedium(s,m,densityTex,colorTex,SceneObject{},2,{},{.4,0,0},{0,.4,0},{0,0,.4},false);
    // Show a representative patch of a broad cloud texture in the small ball.
    if(s[93+9].z>0.f){
        for(int i:{10,13}){
            auto& map=s[93+i];
            map.x*=1.9f;map.y*=1.9f;map.z*=1.9f;
        }
    }
    Image tile{96,96,std::vector<Id>(96*96,0xff747474u)};
    std::fill_n(tile.pixels.begin(),96*49,0xff0b29b8u);
    packets.ranges.assign(96*96,10.f);
    packets.apply(tile.pixels,useGpu,{});
    return tile;
}
#include "packgeometry.inl"
Image Viewport::band(const Scene& s,const Sky* sky,bool full,const Light* draft,bool isolated,
                     int W,int H,int frameHeight,int top)const{
    const double cx=.5*W-.5,cy=.5*frameHeight-top-.5;
    std::optional<Daylight> lightRig;
    if(sky&&!isolated)lightRig.emplace(*sky);
    // Material sampling and the sky are independent for each scanline.
    std::vector<int> lines(H);
    std::iota(lines.begin(),lines.end(),0);
    auto rows=[&](auto work){
        if(H<150)std::for_each(lines.begin(),lines.end(),work);
        else std::for_each(std::execution::par,lines.begin(),lines.end(),work);
    };
    Image out{W/2,H/2,std::vector<Id>(W*H/4)};
    std::vector<Id> rgb(W*H);
    std::vector<Byte> ground(W*H);
    std::optional<double> floorY;
    std::vector<double> depth(W*H,1e30);
    preview::Packets packets;
    packets.firstBand=top==0;
    using F=preview::F;
    auto pack=[](V3 v,float w=0.f){return F{float(v.x),float(v.y),float(v.z),w};};
    auto cross=[](V3 a,V3 b){return V3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};};
    // Carry scene indices unchanged across the hit buffer so every bounce
    // can resolve the same BR7 material and texture table as the primary hit.
    auto volumeKind=[&](const SceneObject& o){
        if(!lightRig||o.lamp)return 0;
        const auto* m=s.findMaterial(o.material);
        if(!m||!m->surface.volume)return 0;
        return o.kind=="slab"?1:o.kind=="sphr"?2:o.kind=="cube"?3:o.kind=="cylr"?4:
               o.kind=="cone"?5:o.kind=="pyra"?6:o.kind=="toru"?7:0;
    };
    std::vector<F> media;
    auto readScalar=[](const Texture& texture,int k,double def){
        double v;std::memcpy(&v,texture.raw.data()+276+8*k,8);
        return std::isfinite(v)&&std::abs(v)<1.e6?v:def;
    };
    GeometryBatch batch(s);
    if(batch.complex&&!lightRig&&!isolated)
        throw std::runtime_error("This scene's sky could not be decoded. Mesh and group rendering needs a supported sky.");
    auto& leaves=batch.shapes;
    bool optical=lightRig&&(batch.complex||std::any_of(leaves.begin(),leaves.end(),[&](const auto& o){
        auto m=s.findMaterial(o.material);
        return !volumeKind(o)&&!o.lamp&&o.kind!="hfld"&&m&&(m->surface.level[Surface::Reflect]>0.f||
            m->surface.level[Surface::Transparent]>0.f);
    }));
    if(optical)packets.hitStride=18;
    for(auto& o:leaves){
        const int medium=volumeKind(o);
        if(!medium&&!optical&&!o.lamp&&o.kind!="sphr"&&o.kind!="cube"&&o.kind!="hfld")continue;
        V3 center=world(o,{}),x=world(o,{1,0,0})-center,y=world(o,{0,1,0})-center,z=world(o,{0,0,1})-center;
        double det=x.dot(cross(y,z));if(std::abs(det)<1e-12)continue;
        V3 dx=cross(y,z)*(1/det),dy=cross(z,x)*(1/det),dz=cross(x,y)*(1/det);
        if(medium){
            const auto& m=s.findMaterial(o.material)->surface;
            auto lookup=[&](Id id)->const Texture*{return s.textures.contains(id)?&s.textures.at(id):nullptr;};
            encodeMedium(media,m,lookup(m.source[Surface::Density]),lookup(m.colorSource[0]),o,medium,center,dx,dy,dz,full);
            continue;
        }
        if(optical&&!o.lamp&&o.kind!="hfld"){
            int kind=o.mesh?10:o.kind=="sphr"?1:o.kind=="cube"?2:(o.kind=="plne"||o.kind=="slab")?3:o.kind=="toru"?4:
                     o.kind=="cylr"?5:o.kind=="cone"?6:o.kind=="sqre"?7:o.kind=="circ"?8:o.kind=="pyra"?9:0;
            if(!kind)continue;
            F surface{0,0,1,0},waves{},low{},filter{1,1,1,0},base{.5f,.5f,.5f,1},axis{1,0,0,0};
            if(auto material=s.findMaterial(o.material)){
                auto& surf=material->surface;
                auto amount=[&](int i){return std::clamp(surf.level[i],0.f,1.f);};
                surface={amount(Surface::Reflect),amount(Surface::Transparent),
                    std::clamp(surf.level[Surface::Refract],1.f,4.f),amount(Surface::Specular)};
                auto c=surf.color[0];
                base={c[0],c[1],c[2],amount(Surface::Diffuse)};
                if(surface.x+surface.y>0){
                    if(kind==3)packets.reflectivePlanes++;
                    else packets.mirrors++;
                }
                auto f=surf.color[4];
                filter={f[0],f[1],f[2],0};
                if(kind==3){
                    auto volume=surf.color[5];
                    // Approximate the transmitted color of a water column.
                    // Longer wavelengths are extinguished first.
                    float red=float(sample::sat(volume[0])),green=float(sample::sat(volume[1]));
                    filter=F{f[0]*red,f[1]*std::sqrt(green*red),f[2]*(.5f+.5f*volume[2]),0};
                    auto it=s.textures.find(surf.source[Surface::Bump]);
                    if(it!=s.textures.end()){
                        const auto& tex=it->second;
                        auto a=tex.read(0,false);
                        auto b=tex.read(1,false);
                        float sx=float(readScalar(tex,0,1)),sz=float(readScalar(tex,2,1));
                        auto freq=[](float v){return std::clamp(.29f*v,-4096.f,4096.f);};
                        waves={a.type?std::clamp(surf.level[Surface::Bump],-1.f,1.f):0.f,
                               freq(a.x*sx),freq(a.y*sz),float(a.octaves)};
                        if(tex.count()>1&&b.type){low.x=freq(b.x*sx);low.y=freq(b.y*sz);}
                        low.z=float(readScalar(tex,3,0));low.w=float(readScalar(tex,5,0));
                        auto angle=a.xy*pi/180.;
                        axis={float(std::cos(angle)),float(std::sin(angle)),0,0};
                    }
                }
            }
            batch.address[size_t(&o-leaves.data())]=int(packets.optics.size()/10);
            packets.optics.insert(packets.optics.end(),{pack(center,float(kind)),pack(dx,float(o.ring)),
                pack(dy,float(&o-leaves.data()+1)),pack(dz,float(o.tube)),surface,waves,low,filter,base,axis});
        }
        if(o.kind=="hfld"){
            if(!o.heights||o.side<2)continue;
            float opacity=1;
            if(auto m=s.findMaterial(o.material))opacity-=std::clamp(m->surface.level[Surface::Transparent],0.f,1.f);
            float bias=float(std::max(1.e-6,.022*std::sqrt(std::min(x.dot(x),z.dot(z)))));
            packets.maps.push_back(o.heights);
            packets.fields.insert(packets.fields.end(),{pack(center,float(o.side)),pack(dx,opacity),
                pack(dy,float(&o-leaves.data()+1)),pack(dz,bias)});
        }else if(o.lamp){
            bool selected=draft&&s.selection&&o.id==s.active().id;
            if(isolated&&!selected)continue;
            auto& lamp=selected?*draft:*o.lamp;
            int mode=o.kind=="lsphr"?0:o.kind=="lcone"?1:o.kind=="lpyrm"?2:o.kind=="lcyln"?3:4;
            if(mode==1||mode==2)center=center+y*(mode==2?.5:1.);
            if(mode==4){dx=dx*2;dz=dz*2;}
            auto& c=lamp.color;auto& a=lamp.ambient;
            packets.lights.insert(packets.lights.end(),{
                pack(center,float(mode)),pack(dx),pack(dy),pack(dz),F{c[0],c[1],c[2],0},
                F{float(lamp.native[0]),float(lamp.native[1]),float(lamp.falloff()),float(lamp.native[5])},
                F{lamp.casts()?float(1.-lamp.native[4]):0.f,float(lamp.native[2]),float(lamp.native[3]),0},
                F{a[0],a[1],a[2],0}});
        }else if((o.kind=="sphr"||o.kind=="cube")&&!batch.complex){
            float opacity=1;
            if(auto m=s.findMaterial(o.material))opacity-=std::clamp(m->surface.level[Surface::Transparent],0.f,1.f);
            packets.blocks.insert(packets.blocks.end(),{pack(center,o.kind=="sphr"?1.f:2.f),pack(dx,opacity),
                pack(dy,float(&o-leaves.data()+1)),pack(dz)});
        }
    }
    packets.smoothMaps=smoothMaps;
    batch.finish(packets,s);
    if(optical&&packets.optics.empty()){optical=false;packets.hitStride=2;}
    if(optical)packets.pathColors.resize(4*W*H);
    if(optical||!packets.lights.empty()||!packets.maps.empty())packets.samples.resize(4*W*H);
    auto sampleSurface=[&](int i,V3 pos,V3 normal,Id base,const Surface* surf,float object){
        if(packets.samples.empty())return;
        auto dst=packets.samples.data()+i*4;
        dst[0]=pack(pos,object);
        dst[1]=pack(normal,surf?std::clamp(surf->level[Surface::Diffuse],0.f,1.f):1.f);
        dst[2]=pack(view.ortho?view.forward*(-1):(view.eye-pos).unit(),surf?std::clamp(surf->level[Surface::Specular],0.f,1.f):.1f);
        dst[3]={float((base>>16)&255)/255,float((base>>8)&255)/255,float(base&255)/255,0};
    };
    auto tint=[](Id color,double brightness){
        Id dst=0xff000000;
        for(int k:{0,8,16})dst|=Id(std::clamp(((color>>k)&255)*brightness,0.,255.))<<k;
        return dst;
    };
    for(int y=0;y<H;++y)for(int x=0;x<W;++x){
        double t=(top+y+.5)/frameHeight;
        double haze=std::clamp(t*2.,0.,1.);
        auto col=tint(0x525c94,.84+haze*.41);
        blend(col,0xd1dfff,int(228*haze*haze));
        rgb[y*W+x]=col;
    }
    // Intersect the scene's planes first. The depth surface then clips the
    // shaded terrain at the correct world height, including tilted planes.
    if(!optical)for(auto& o:leaves)if(o.kind=="plne"||(o.kind=="slab"&&!volumeKind(o))){
        V3 origin=world(o,{}),a=world(o,{1,0,0})-origin,b=world(o,{0,0,1})-origin;
        auto normal=V3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}.unit();
        bool horizontal=std::abs(normal.y)>.99999;
        if(horizontal&&!floorY)floorY=origin.y;
        auto groundMat=s.findMaterial(o.material);
        Id floorColor=0x454955;
        if(auto mat=s.findMaterial(o.material);mat&&!mat->surface.colorSource[0]){
            floorColor=tint(mat->surface.rgb(0),.53);
            blend(floorColor,0x506898,45);
        }
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            V3 offset=(view.right*(x-cx)-view.up*(y-cy))*(s.height/(view.focal*frameHeight));
            V3 eye=view.ortho?view.eye+offset:view.eye;
            V3 ray=view.ortho?view.forward:view.forward+offset;
            auto denom=ray.dot(normal);
            if(std::abs(denom)<1e-7)continue;
            auto distance=(origin-eye).dot(normal)/denom;
            if(distance<nearZ||distance>=depth[y*W+x])continue;
            depth[y*W+x]=distance;
            ground[y*W+x]=horizontal&&floorY&&*floorY==origin.y;
            auto pixel=tint(floorColor,.73+.32*distance/(distance+8));
            if(lightRig){
                if(groundMat&&!groundMat->surface.colorSource[0]){
                    auto& finish=groundMat->surface;
                    double d=sample::sat(finish.level[Surface::Diffuse]);
                    double fill=sample::sat(finish.level[Surface::Ambient]);
                    pixel=lightRig->shade(finish.rgb(0),fill,d*std::abs(normal.dot(lightRig->sun)),1.);
                }else pixel=lightRig->shade(pixel,.43,.82*std::abs(normal.dot(lightRig->sun)),1.);
            }
            else blend(pixel,0x9aafe3,int(205*distance/(distance+95)));
            rgb[y*W+x]=pixel;
            if(!packets.samples.empty())sampleSurface(y*W+x,eye+ray*distance,denom<0?normal:normal*(-1),
                floorColor,groundMat?&groundMat->surface:nullptr,float(&o-leaves.data()+1));
        }
    }
    struct Vertex{double x,y,z;V3 point;};
    auto vertex=[&](V3 p){
        auto v=view.cam(p);
        double k=view.focal*frameHeight/s.height/(view.ortho?1:std::max(nearZ,v.z));
        return Vertex{cx+k*v.x,cy-k*v.y,v.z,p};
    };
    // Project the same primitive geometry onto the horizontal ground.
    // Shadows never write depth, so they cannot hide another object.
    V3 sun=lightRig?lightRig->sun:(view.right*.48+view.up*.66-view.forward*.63).unit();
    packets.daylight[0]=pack(sun,float(lightRig?lightRig->shadow:.85));
    packets.daylight[1]={1,1,1,isolated?-1.f:1.f};
    packets.daylight[2]={.055f,.055f,.06f,1};
    if(lightRig){
        auto& c=lightRig->lamp;auto& a=lightRig->ambient;
        packets.daylight[1]={c[0],c[1],c[2],float(lightRig->diffuse)};
        packets.daylight[2]={a[0]*.06f,a[1]*.09f,a[2]*.14f,float(lightRig->specular)};
    }
    auto shadowPoint=[&](Vertex v){
        return vertex(v.point-sun*((v.point.y-*floorY)/sun.y));
    };
    auto dayShade=[&](V3 n,V3 viewer,Id base,const Surface* surf){
        if(isolated)return Id(0xff000000);
        Id col;
        double light=std::max(0.,n.dot(sun));
        auto amount=[&](int i,double fallback){return surf?std::clamp(double(surf->level[i]),0.,1.):fallback;};
        double transmission=amount(Surface::Transparent,0);
        double d=amount(Surface::Diffuse,1),a0=amount(Surface::Ambient,0);
        double spec=amount(Surface::Specular,.2),metal=amount(Surface::Metal,0);
        double reflection=amount(Surface::Reflect,0);
        // Imported surface colors use their recorded ambience, including zero.
        double indirect=(surf&&s.pictures.contains(surf->colorSource[0])?0.:.16)+.24*transmission,direct=(d+.42*reflection+.55*transmission)*light;
        col=lightRig?lightRig->shade(base,indirect,direct,n.y):tint(base,indirect+direct);
        if(surf){
            blend(col,surf->rgb(1),int(a0*110));
            Id highlight=surf->rgb(2);blend(highlight,base,int(metal*200));
            double glint=std::max(0.,n.dot((sun+viewer).unit()));
            if(lightRig){highlight=lightRig->glint(highlight);spec*=lightRig->specular;}
            blend(col,highlight,int(255*spec*std::pow(glint,64)));
        }
        return col;
    };
    struct RayFinish {
        bool terrain=false,picture=false;
        V3 scale{1,1,1},shift{};
        const Surface* surf{};
        std::optional<sample::Shader> shader;
        Id color{};
    };
    std::unordered_map<int,RayFinish> finishes;
    float objectId=0;
    auto triangle=[&](Vertex a,Vertex b,Vertex c,Id base,const Surface* surf,bool shade){
        if(std::min({a.z,b.z,c.z})<=nearZ)return;
        V3 e{b.x-a.x,b.y-a.y,(b.z-a.z)*10},f{c.x-a.x,c.y-a.y,(c.z-a.z)*10};
        V3 normal{e.y*f.z-e.z*f.y,e.z*f.x-e.x*f.z,e.x*f.y-e.y*f.x};
        if(std::abs(normal.z)<1e-7)return;
        Id col=base;
        V3 normalWorld{};
        if(!shade){
            auto u=b.point-a.point,v=c.point-a.point;
            V3 n=V3{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x}.unit();
            V3 viewer=view.ortho?view.forward*(-1):(view.eye-a.point).unit();
            if(n.dot(viewer)<0)n=n*(-1);
            normalWorld=n;
            col=dayShade(n,viewer,base,surf);
        }
        int x0=int(std::clamp(std::min({a.x,b.x,c.x}),0.,double(W))),x1=int(std::clamp(std::max({a.x,b.x,c.x}),0.,double(W-1)));
        int y0=int(std::clamp(std::min({a.y,b.y,c.y}),0.,double(H))),y1=int(std::clamp(std::max({a.y,b.y,c.y}),0.,double(H-1)));
        for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
            double u=((x-a.x)*f.y-(y-a.y)*f.x)/normal.z,v=((y-a.y)*e.x-(x-a.x)*e.y)/normal.z;
            if(u<0||v<0||u+v>1)continue;
            double z=view.ortho?a.z+(b.z-a.z)*u+(c.z-a.z)*v:1./((1.-u-v)/a.z+u/b.z+v/c.z);
            int index=y*W+x;
            if(shade){
                if(ground[index]){
                    auto opacity=surf?1.-std::clamp(double(surf->level[Surface::Transparent]),0.,1.):1.;
                    rgb[index]=tint(rgb[index],1.-(lightRig?lightRig->shadow:.85)*opacity);
                    ground[index]=0;
                }
            }else if(z<depth[index]){
                rgb[index]=col;depth[index]=z;ground[index]=0;
                if(!packets.samples.empty()){
                    V3 pos=view.ortho?a.point*(1.-u-v)+b.point*u+c.point*v:
                        a.point*((1.-u-v)*z/a.z)+b.point*(u*z/b.z)+c.point*(v*z/c.z);
                    sampleSurface(index,pos,normalWorld,base,surf,objectId);
                }
            }
        }
    };
    for(auto& o:leaves){
        if((!optical&&(o.kind=="plne"||o.kind=="slab"))||o.lamp||volumeKind(o))continue;
        objectId=float(&o-leaves.data()+1);
        const auto* material=s.findMaterial(o.material);
        Id color=o.kind=="hfld"?0x56823b:0xbac3e3;
        if(material&&!material->surface.colorSource[0]){
            auto& finish=material->surface;
            color=finish.rgb(0);
            if(!optical)blend(color,finish.rgb(4),int(175*std::clamp(finish.level[Surface::Transparent],0.f,1.f)));
            if(!optical)blend(color,0xa1bbe5,int(190*std::clamp(finish.level[Surface::Reflect],0.f,1.f)));
        }
        auto surface=material?&material->surface:nullptr;
        bool casts=!isolated&&(!lightRig||lightRig->shadow>0)&&floorY&&sun.y>.05&&o.kind!="hfld"&&o.pose[10]>=*floorY;
        if(optical||o.kind=="sphr"||o.kind=="hfld"){
            auto& item=finishes[int(objectId)];item.terrain=o.kind=="hfld";
            item.surf=surface;item.color=color;
            item.picture=optical&&!item.terrain&&surface&&s.pictures.contains(surface->colorSource[0]);
            if(surface){
                auto tex=s.textures.find(surface->colorSource[0]);
                if(tex!=s.textures.end()){
                    item.shader.emplace(tex->second);
                    if(item.terrain){
                        auto scalar=[&](size_t i,double def){
                            double value;
                            std::memcpy(&value,tex->second.raw.data()+276+i*8,8);
                            return std::isfinite(value)&&std::abs(value)<1.e6?value:def;
                        };
                        item.scale={scalar(0,1),scalar(1,1),scalar(2,1)};
                        item.shift={scalar(3,0),scalar(4,0),scalar(5,0)};
                    }
                }
            }
            if(!casts)continue;
        }
        auto paint=[&](Vertex a,Vertex b,Vertex c){
            if(casts)triangle(shadowPoint(a),shadowPoint(b),shadowPoint(c),color,surface,true);
            if(o.kind!="sphr")triangle(a,b,c,color,surface,false);
        };
        constexpr int n=32;
        std::array<Vertex,65> prev{};
        for(int j=0;j<=n;j++){
            Vertex left{},above{};
            for(int i=0;i<=n;i++){
                double a=i*2*pi/n,b=(double(j)/n-.5)*pi;
                V3 p;
                if(o.kind=="toru"){
                    double r=o.ring+o.tube*std::cos(2*b);
                    p=world(o,{r*std::cos(a),o.tube*std::sin(2*b),r*std::sin(a)});
                }else if(o.kind=="cube"||o.kind=="pyra"||o.kind=="sqre"||o.kind=="circ"||o.kind=="cone"||o.kind=="cylr"){
                    const bool square=o.kind=="cube"||o.kind=="pyra"||o.kind=="sqre";
                    double x=std::cos(a),z=std::sin(a);
                    if(square){double size=std::max(std::abs(x),std::abs(z));x/=size;z/=size;}
                    bool sheet=o.kind=="sqre"||o.kind=="circ";
                    bool apex=o.kind=="pyra"||o.kind=="cone";
                    double h=std::clamp((j-1.)/(n-2),0.,1.);
                    double r=sheet?double(j)/n:(j==0||j==n)?0.:apex?1.-h:1.;
                    double scale=square&&!sheet?.5:1.;
                    p=world(o,{scale*x*r,sheet?0.:scale*(h*2-1),scale*z*r});
                }else{
                    V3 v{std::cos(a)*std::cos(b),std::sin(b),std::sin(a)*std::cos(b)};
                    p=world(o,v);
                }
                auto now=vertex(p);
                if(i&&j){
                    paint(left,now,above);paint(above,now,prev[i]);
                }
                above=prev[i];left=prev[i]=now;
            }
        }
    }
    // Sphere and full-resolution height hits share a depth buffer with
    // planes and other primitives. Use the terrain's stored texture mapping.
    double rayStep=s.height/(view.focal*frameHeight);
    V3 shift=(view.right*(W/2-cx)-view.up*(H/2-cy))*rayStep;
    auto hits3d=packets.trace({pack(view.ortho?view.eye+shift:view.eye,view.ortho?1.f:0.f),pack(view.right*rayStep),
                               pack(view.up*(-rayStep)),pack(view.ortho?view.forward:view.forward+shift),pack(sun,float(rayStep)),pack(batch.complex?V3{2,0,0}:sun,packets.daylight[0].w)},W,H,hardware);
    auto pigmentAt=[&](const RayFinish& mat,V3 pos,F uv,V3& normal){
        if(mat.picture){
            auto channel=[](float v){return Id(std::clamp(v,0.f,1.f)*255+.5f);};
            return 0xff000000u|(channel(uv.x)<<16)|(channel(uv.y)<<8)|channel(uv.z);
        }
        auto albedo=mat.color;
        if(mat.shader){
            if(mat.terrain){
                auto& shader=*mat.shader;
                V3 point{pos.x*mat.scale.x,pos.y*mat.scale.y,pos.z*mat.scale.z};
                point=(point+mat.shift)*14.;
                sample::TerrainSample context{std::acos(sample::sat(std::abs(normal.y)))*(2./pi),uv.y+.5};
                auto evaluate=[&](V3 q){
                    if(shader.t.count()==1&&shader.noise[0].v.dimension==1){
                        double density=shader.component(0,q.x,q.y,q.z,&context);
                        density=sample::curve(shader.t,-1,density,&context);
                        // Use the midpoint color for the broad veins, retaining
                        // variation from the outer two palette colors.
                        double tone=shader.t.word(564)==4?.48+(density-.5)*.43:density;
                        return sample::Pixel{density,sample::ramp(shader.t,shader.t.word(564)?-1:0,tone)};
                    }
                    return shader.get(-1,q.x,q.y,q.z,&context);
                };
                auto pigment=evaluate(point);
                albedo=Daylight::rgb(pigment.color);
                if(mat.surf->source[Surface::Bump]==mat.surf->colorSource[0]){
                    double bump=std::clamp(double(mat.surf->level[Surface::Bump]),-1.,1.);
                    if(bump!=0){
                        // Differentiate the height signal in texture space. Normalize
                        // the step to one cycle of the base noise so that a
                        // frequency edit doesn't also change bump strength.
                        auto noise=mat.shader->noise[0].v;
                        double freq=.04*std::max({1.,std::abs(double(noise.x)),
                            noise.dimension>=2?std::abs(double(noise.y)):0.,
                            noise.dimension>=3?std::abs(double(noise.z)):0.});
                        double e=.05/freq;
                        auto derivative=[&](V3 d){
                            return (evaluate(point+d).level-evaluate(point-d).level)/(.1);
                        };
                        V3 slope{derivative({e,0,0}),derivative({0,e,0}),derivative({0,0,e})};
                        // Suppress aliasing of subpixel discontinuities in cellular textures.
                        V3 tangent=slope-normal*normal.dot(slope);
                        double footprint=std::abs(rayStep)*(view.ortho?1.:std::abs((pos-view.eye).dot(view.forward)));
                        double cycles=footprint*14.*freq*std::max({std::abs(mat.scale.x),std::abs(mat.scale.y),std::abs(mat.scale.z)});
                        double filter=1./std::sqrt(1.+4.*cycles*cycles+tangent.dot(tangent)*.5);
                        normal=(normal-tangent*(bump*filter)).unit();
                    }
                }
            }else albedo=Daylight::rgb(mat.shader->get(-1,uv.x*.5,uv.y*.5,uv.z*.5).color);
            blend(albedo,mat.surf->rgb(4),int(175*sample::sat(mat.surf->level[Surface::Transparent])));
        }
        return albedo;
    };
    // The device returns world-space paths and RGB weights. Resolve any
    // procedural BR7 pigments at the secondary hit, never by reusing a
    // screen pixel. Sky lookup is shared with the navigator and Sky Lab.
    auto pathColor=[&](F hit,F uv){
        Id col=0xff000000u;
        if(uv.w>0&&uv.w<=float(leaves.size())){
            const auto& obj=leaves[size_t(uv.w)-1];
            auto lookup=finishes.find(int(uv.w));
            if(lookup==finishes.end())return col;
            const auto& mat=lookup->second;
            V3 n{hit.x,hit.y,hit.z};
            V3 pos=mat.terrain?world(obj,{uv.x*obj.side,uv.y*65536.,uv.z*obj.side}):world(obj,{uv.x,uv.y,uv.z});
            auto pigment=pigmentAt(mat,pos,uv,n);
            double ambient=mat.surf?sample::sat(mat.surf->level[Surface::Ambient]):0.;
            double diffuse=mat.surf?sample::sat(mat.surf->level[Surface::Diffuse]):1.;
            col=lightRig->shade(pigment,mat.terrain?.055:ambient,diffuse*std::max(0.,n.dot(sun)),n.y);
        }
        return col;
    };
    auto opticalColors=[&](int index,const F* records,Id albedo,const Surface* surf,V3 n){
        double diffuse=surf?sample::sat(surf->level[Surface::Diffuse]):1.;
        double ambient=surf?sample::sat(surf->level[Surface::Ambient]):0.;
        auto colors=packets.pathColors.data()+4*index;
        colors[3]=lightRig->glint(surf?surf->rgb(2):0xffffffu);
        for(int i=0;i<3;i++){
            const auto* path=records+3+4*i;
            auto w=path[3];
            if(w.x+w.y+w.z>0&&path[2].w>0)colors[i]=pathColor(path[1],path[2]);
        }
        return lightRig->shade(albedo,ambient*records[2].w,
            diffuse*std::max(0.,n.dot(sun))*records[2].w,n.y);
    };
    if(!hits3d.empty())rows([&](int y){for(int x=0;x<W;x++){
        int index=y*W+x;
        auto hitsForPixel=hits3d.data()+index*packets.hitStride;
        auto h=hitsForPixel[0],uv=hitsForPixel[1];
        if(!(h.w>nearZ&&h.w<depth[index]&&uv.w>=1&&uv.w<=float(leaves.size())))continue;
        auto lookup=finishes.find(int(uv.w));
        if(lookup==finishes.end())continue;
        const auto& mat=lookup->second;
        V3 offset=(view.right*(x-cx)-view.up*(y-cy))*rayStep;
        V3 ray=view.ortho?view.forward:view.forward+offset;
        V3 pos=(view.ortho?view.eye+offset:view.eye)+ray*h.w;
        V3 normal{h.x,h.y,h.z};
        auto albedo=pigmentAt(mat,pos,uv,normal);
        depth[index]=h.w;
        rgb[index]=mat.terrain?0xff000000u:dayShade(normal,ray.unit()*(-1),albedo,mat.surf);
        if(optical&&hitsForPixel[2].w>=0.f)rgb[index]=opticalColors(index,hitsForPixel,albedo,mat.surf,normal);
        if(optical&&batch.complex&&hitsForPixel[15].w>0.f)
            rgb[index]=tint(rgb[index],1.-.91*sample::sat(hitsForPixel[15].w));
        sampleSurface(index,pos,normal,albedo,mat.surf,uv.w);
        if(mat.terrain)packets.samples[index*4+3].w=1;
    }});
    if(isolated)std::fill(rgb.begin(),rgb.end(),0xff000000u);
    if(lightRig){
        lightRig->bind(packets,view.right*rayStep,view.up*(-rayStep),view.forward,view.eye,view.ortho,W,cx,cy,clouds,full);
        if(!media.empty()){
            packets.sky[92]={float(media.size()/preview::mediumStride),float(packets.lights.size()/8),
                float(lightRig->shadow),0};
            packets.sky.insert(packets.sky.end(),media.begin(),media.end());
            packets.sky.insert(packets.sky.end(),packets.lights.begin(),packets.lights.end());
        }
        packets.ranges.resize(depth.size());
        std::transform(depth.begin(),depth.end(),packets.ranges.begin(),[](double z){return float(z);});
    }
    packets.apply(rgb,hardware,hits3d);
    if(full)return Image{W,H,std::move(rgb)};
    for(int y=0;y<H;y+=2)for(int x=0;x<W;x+=2){
        Id v=0xff000000;
        for(int k:{0,8,16}){
            Id total=0;
            for(int i:{0,1,W,W+1})total+=(rgb[y*W+x+i]>>k)&255;
            v|=(total/4)<<k;
        }
        out.pixels[y/2*(W/2)+x/2]=v;
    }
    return out;
}
}


