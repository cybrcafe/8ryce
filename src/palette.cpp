#include "resource.hpp"
#include <algorithm>
#include <utility>

namespace bryce {
Palette::Palette(const std::filesystem::path& path){
    Composite source(path);
    auto background=source.find("ImageIV32ARGB",0);
    if(!background)throw std::runtime_error("Palette has no image zero");
    auto original=Image::decode(*background);
    int w=original.width,h=original.height;
    auto elements=source.elements();
    for(const auto& e:elements){
        if(e.bounds.right<4096 && e.bounds.bottom<4096 && e.name!="multiplex text container"){
            w=std::max(w,e.bounds.right);
            h=std::max(h,e.bounds.bottom);
        }
    }
    // A complete backing image can be smaller than the last menu's hit box.
    // Edit has only a header for its background and needs the full drawing area.
    if(background->name=="sky&fog background"){w=original.width;h=original.height;}
    if(w>4096||h>4096||elements.empty())throw std::runtime_error("Unsupported palette size or group");
    base={w,h,std::vector<Id>(size_t(w)*h,0xff888b7b)};
    base.draw(original,0,0);
    const auto& resources=source.records("ImageIV32ARGB");
    auto resolve=[&](const std::string& key){
        if(key.empty())return false;
        if(images.contains(key))return true;
        for(auto& r:resources)if(r.name==key){images.emplace(key,Image::decode(r));return true;}
        return false;
    };
    auto add=[&](const Element& e){
        if(e.bounds.height()<=0||e.bounds.width()<=0)return;
        if(e.name.starts_with("new light pro hider"))return;
        Control ctl{};
        ctl.id=e.id;ctl.name=e.name;ctl.bounds=e.bounds;
        if(!e.images.empty() && resolve(e.images.front())){
            ctl.normal=e.images.front();
            for(auto& ref:e.images){
                if((ref.ends_with(" hilited")||ref.ends_with(" hilite")||ref.ends_with(" highlighted")) && resolve(ref))
                    ctl.highlight=ref;
                if((ref.ends_with(" selected")||ref.ends_with(" pressed")) && resolve(ref))
                    ctl.pressed=ref;
            }
        }
        if(ctl.normal.empty()){
            if(e.name.ends_with(" plopup") && resolve("plopup menu"))ctl.normal="plopup menu";
            else if(e.name.ends_with(" options")&&resolve("option menu normal")){
                ctl.normal="option menu normal";
                if(resolve("option menu selected"))ctl.pressed="option menu selected";
            }
            else if(e.name.starts_with("view ") && e.name.ends_with(" dot") && resolve("view dot normal"))ctl.normal="view dot normal";
            else if(e.name!=background->name && resolve(e.name))ctl.normal=e.name;
        }
        // Three Edit tools encode the ixim slot under the pointer in the
        // nominal alpha channel. Never trust arbitrary bytes as indices.
        int count=e.name=="resize"?7:e.name=="rotate"?3:e.name=="reposition"?6:0;
        if(count){
            if(e.images.size()<size_t(1+2*count))throw std::runtime_error("Short handle table");
            for(int i=1;i<=count;i++){
                auto& hover=e.images[i];
                auto& pressed=e.images[i+count];
                if(!resolve(hover)||!resolve(pressed)||!hover.ends_with(" normal"))
                    throw std::runtime_error("Invalid handle frame");
                ctl.handles.push_back({hover.substr(0,hover.size()-7),hover,pressed});
            }
            ctl.pressed.clear();
            auto& pic=images.at(ctl.normal);
            if(pic.width!=ctl.bounds.width()||pic.height!=ctl.bounds.height())
                throw std::runtime_error("Invalid handle surface");
            ctl.pickMap.reserve(pic.pixels.size());
            for(auto& pixel:pic.pixels){
                auto value=Byte(pixel>>24);
                ctl.pickMap.push_back(value<=count?value:0);
                pixel|=0xff000000;
            }
        }
        if(e.name=="randomize" && ctl.normal=="2d disperse"){
            for(auto& pixel:images.at(ctl.normal).pixels)pixel|=0xff000000;
        }
        if(e.name=="fog height & intensity" || e.name=="shadow intensity" ||
           e.name=="haze intensity" || e.name=="cloud height" || e.name=="cloud cover" ||
           e.name=="sun / moon" || e.name=="sky mode" || e.name=="view control" || e.name=="randomize"){
            if(!e.images.empty() && std::all_of(e.images.begin(),e.images.end(),resolve)){
                ctl.frames=e.images;
                ctl.columns=e.name=="fog height & intensity"?6:int(ctl.frames.size());
                if(ctl.frames.size()%ctl.columns!=0)throw std::runtime_error("Invalid frame grid");
            }
        }
        controls.push_back(std::move(ctl));
    };
    for(auto& e:elements){
        add(e);
        if(e.name=="align"){
            for(auto sub:source.elements(e.id)){
                sub.bounds.left+=e.bounds.left;sub.bounds.right+=e.bounds.left;
                sub.bounds.top+=e.bounds.top;sub.bounds.bottom+=e.bounds.top;
                add(sub);
            }
        }
    }
}
int Palette::hit(int x,int y,int& part)const{
    part=-1;
    for(int k=int(controls.size())-1;k>=0;--k){
        auto& c=controls[k];
        if(!c.bounds.contains(x,y))continue;
        if(!c.pickMap.empty()){
            auto i=size_t(y-c.bounds.top)*c.bounds.width()+(x-c.bounds.left);
            part=int(c.pickMap[i])-1;
            if(part<0)continue;
        }
        if(!c.normal.empty() || c.name.ends_with(" text"))return k;
    }
    return -1;
}
bool Palette::setFrame(Id element,int column,int row){
    for(auto& c:controls)if(c.id==element && c.columns>0 && column>=0 && column<c.columns &&
                                row>=0 && row<int(c.frames.size())/c.columns){
        c.current=row*c.columns+column;
        return true;
    }
    return false;
}
int Palette::draggedFrame(int x,int y)const{
    const auto& c=controls[down];
    // Map one control-width to the whole range. The UI layer deals in
    // discrete resource frames, not physical sky or camera units.
    int nx=c.columns,ny=int(c.frames.size())/nx;
    auto scaled=[](int from,int to,int n,int span,int baseIndex){
        auto delta=(std::int64_t(to)-from)*n/span;
        return int(std::clamp<std::int64_t>(baseIndex+delta,0,n-1));
    };
    int col=scaled(startX,x,nx,c.bounds.width(),startFrame%nx);
    int row=scaled(y,startY,ny,c.bounds.height(),startFrame/nx);
    return col+row*nx;
}
std::string_view Palette::capturedHandle()const{
    if(down<0||downPart<0)return {};
    return controls[down].handles[downPart].name;
}
bool Palette::move(int x,int y){
    if(down>=0 && controls[down].columns>0){
        auto next=draggedFrame(x,y);
        return std::exchange(controls[down].current,next)!=next;
    }
    int part=-1;
    int next=hit(x,y,part);
    if(next==hot && part==hoverPart)return false;
    hot=next;hoverPart=part;
    return true;
}
bool Palette::press(int x,int y){
    if(down>=0)cancel();
    hot=down=hit(x,y,downPart);
    hoverPart=downPart;
    if(down<0)return false;
    startX=x;startY=y;startFrame=controls[down].current;
    return true;
}
bool Palette::cancel(){
    bool changed=down>=0||hot>=0;
    if(down>=0 && controls[down].columns>0)controls[down].current=startFrame;
    down=hot=hoverPart=downPart=-1;
    return changed;
}
bool Palette::release(int x,int y,Action& result,bool dragHandles){
    if(down<0)return false;
    int from=down,part=downPart;
    auto& c=controls[from];
    move(x,y);
    down=downPart=-1;
    hot=hit(x,y,hoverPart);
    if(!c.columns && (from!=hot||part!=hoverPart) && (part<0||!dragHandles))return false;
    result={c.id,c.name,{},0,0};
    if(part>=0)result.detail=c.handles[part].name;
    if(c.columns){
        if(hot==from && c.current==startFrame && x==startX && y==startY &&
            (c.name=="sky mode" || c.name=="sun / moon" || c.name=="view control" || c.name=="randomize"))
            c.current=(startFrame+1)%c.columns;
        result.detail=c.frames[c.current];
        result.column=c.current%c.columns;
        result.row=c.current/c.columns;
    }
    return true;
}
Image Palette::compose()const{
    Image img=base;
    for(size_t k=0;k<controls.size();++k){
        const auto& c=controls[k];
        if(c.normal.empty())continue;
        const std::string* name=c.frames.empty()?&c.normal:&c.frames[c.current];
        if(!c.handles.empty()){
            if(down==int(k) && downPart>=0)name=&c.handles[downPart].pressed;
            else if(down<0 && hot==int(k) && hoverPart>=0)name=&c.handles[hoverPart].hover;
        }else if(int(k)==hot){
            if(down==hot && !c.pressed.empty())name=&c.pressed;
            else if(down<0 && !c.highlight.empty())name=&c.highlight;
        }
        if(c.name=="camera options menu"||c.name=="trackball options menu"||c.name=="render options menu")continue;
        auto& layer=images.at(*name);
        img.draw(layer,c.bounds.left,c.bounds.top);
        // The active label is already in the background. Dim the secondary tabs.
        if((c.name.ends_with(" text") || c.name.ends_with(" plopup")) && int(k)!=hot){
            for(int y=c.bounds.top;y<std::min(img.height,c.bounds.top+layer.height);++y)
                for(int x=c.bounds.left;x<std::min(img.width,c.bounds.left+layer.width);++x){
                    if(x<0||y<0)continue;
                    auto& p=img.pixels[size_t(y)*img.width+x];
                    auto a=(layer.pixels[size_t(y-c.bounds.top)*layer.width+x-c.bounds.left]>>24);
                    if(a && (p&255)>135){
                        auto q=105u;
                        p=0xff000000|(q*0x10101);
                    }
                }
        }
    }
    return img;
}
}

