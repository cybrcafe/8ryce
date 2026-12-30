#include "lightcolors.inl"
// Local lights use the private installation's original Light Lab composite.
// Keep the edit independent from the scene until the user clicks the tick.
struct LightLab final:TexturePanel {
    fs::path dir;
    Light work;
    int swatch=-1;
    Image spectrum;
    static constexpr int paletteX=139,paletteY=213;
    Light::Color& chosen(){return swatch==0?work.color:work.ambient;}
    const Viewport& navigator;
    const Sky* sky;
    int drag=-1;
    bool isolated=true;
    bool pending[Light::Count]{};
    struct Slot { int x,y; };
    inline static constexpr Slot slot[]={{562,71},{562,94},{312,463},{312,397},{312,431},{474,464}};
    LightLab(Scene& s,const fs::path& data,const Viewport& vp,const Sky* weather):
        TexturePanel(s,data/"editlight.dat",713,533),dir(data),work(*s.active().lamp),navigator(vp),sky(weather){}
    bool enabled(int i)const{
        if(i==Light::Range)return work.falloff()==Light::Ranged;
        return i<=Light::Specular||work.casts();
    }
    INT_PTR controlColor(HDC dc)override{
        auto field=WindowFromDC(dc);
        int i=field?GetDlgCtrlID(field)-4200:-1;
        Id bg=i>=0&&i<Light::Count?base.pixels[(slot[i].y+6)*width+slot[i].x+114]:0xc8c7ab;
        auto c=RGB(bg>>16,bg>>8,bg);
        SetTextColor(dc,RGB(41,40,32));SetBkColor(dc,c);
        SetDCBrushColor(dc,c);return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    void sync(int i){
        put(i,std::round(work.value(i)*100.)*.01);
        pending[i]=false;
    }
    void init()override{
        SetWindowTextW(window,L"Light Lab");
        for(int i=0;i<Light::Count;i++){
            create(i,slot[i].x+102,slot[i].y+1,24);sync(i);
        }
        refresh();
    }
    void command(int id,int event)override{
        int i=id-4200;
        if(updating||i<0||i>=Light::Count)return;
        if(event==EN_CHANGE)pending[i]=true;
        if(event==EN_KILLFOCUS&&pending[i]&&readField(i,false))refresh();
    }
    bool readField(int i,bool strict){
        float v=0;
        if(!get(i,v,strict))return false;
        int lo=i<=Light::Specular?-1000:0,hi=Light::limits[i];
        if(v<lo||v>hi){
            if(!strict)return false;
            auto field=GetDlgItem(window,4200+i);
            SetFocus(field);SendMessageW(field,EM_SETSEL,0,-1);
            char error[96];sprintf_s(error,"Use a value between %d and %d.",lo,hi);
            throw std::runtime_error(error);
        }
        work.set(i,v);sync(i);return true;
    }
    void flush(){for(int i=0;i<Light::Count;i++)if(pending[i])readField(i,true);}
    void accept()override{flush();scene.setLight(work);}
    void startColor(int index){
        if(spectrum.pixels.empty())spectrum=artwork(dir/"colorpicker.dat").at(5);
        swatch=index;SetCapture(window);
        base.draw(spectrum,paletteX,paletteY);
        InvalidateRect(window,nullptr,FALSE);
    }
    void endColor(int x,int y){
        auto& c=chosen();
        int i=swatch;
        swatch=-1;ReleaseCapture();
        int u=x-paletteX,v=y-paletteY;
        if(u>=0&&u<spectrum.width&&v>=0&&v<spectrum.height){
            auto pixel=spectrum.pixels[v*spectrum.width+u];
            c={float(pixel>>16&255)/255,float(pixel>>8&255)/255,float(pixel&255)/255};
        }else if(std::abs(x-(i?421:603))<=9&&std::abs(y-(i?384:143))<=9){
            refresh();
            LightColors(scene,dir,c).show(window);
        }
        refresh();
    }
    void bar(int x,int y,double fraction){
        draw(800,x,y);
        const auto& f=art.at(fraction<0?802:801);
        int n=int(std::round(sample::sat(std::abs(fraction))*f.width));
        if(!n)return;
        Image clip{n,f.height,std::vector<Id>(size_t(n)*f.height)};
        for(int j=0;j<f.height;j++)std::copy_n(f.pixels.data()+f.width*j,n,clip.pixels.data()+j*n);
        base.draw(clip,x,y);
    }
    void render(HDC dc)override{
        SetTextColor(dc,RGB(230,230,220));
        text(dc,325,301,52,L"Image");text(dc,385,301,55,L"Procedural");
        text(dc,469,338,67,L"Image");text(dc,551,338,67,L"Procedural");
        text(dc,465,173,67,L"Import");text(dc,546,173,67,L"Edit");
        text(dc,471,507,84,L"00:00:00.00");
        SetTextColor(dc,RGB(102,100,81));
        text(dc,121,97,17,L"0");text(dc,201,97,17,L"0");
        text(dc,570,268,24,L"100");
    }
    void refresh(){
        draw(10,0,0);
        draw(1013,88,52);
        for(int j=-19;j<=19;j++)for(int i=-19;i<=19;i++){
            double r=(i*i+j*j)/400.;
            if(r>=1.)continue;
            Id v=Id(22+55*(1.-r)+67*std::exp(-24*r));
            base.pixels[(84+j)*width+37+i]=0xff000000u+v*0x10101u+Id(23*(1.-r));
        }
        for(int j=0;j<10;j++)for(int i=0;i<128;i++)
            base.pixels[(202+j)*width+465+i]=0xff000000u+(220-i*160/127)*0x10101u;
        
        draw(1013,464,140);draw(1013,603,391);draw(1013,268,270);
        draw(201,454,170);draw(202,461,334);
        if(work.casts())draw(1011,266,358);
        draw(1013,472,392+17*int(work.falloff()));
        draw(80+Id(std::clamp(std::abs(work.value(0))*.02,0.,20.)),463,72);
        draw(150+Id(std::clamp(work.value(Light::Softness)*.1,0.,10.)),265,382);
        for(int i=0;i<Light::Count;i++){
            bool active=enabled(i);
            auto h=GetDlgItem(window,4200+i);
            if(!!(GetWindowLongW(h,GWL_STYLE)&WS_VISIBLE)!=active)ShowWindow(h,active?SW_SHOWNA:SW_HIDE);
            if(active)bar(slot[i].x,slot[i].y,work.value(i)/Light::limits[i]);
        }
        auto chip=[&](int x,int y,Light::Color c){
            Id col=SkyLab::rgb(c);
            for(int j=0;j<12;j++)std::fill_n(base.pixels.begin()+(y+j)*width+x,13,col);
        };
        chip(597,137,work.color);chip(415,378,work.ambient);
        base.draw(navigator.nano(scene,sky,true,&work,1,isolated),266,89);
        InvalidateRect(window,nullptr,FALSE);
    }
    void adjust(int x){
        auto p=slot[drag];
        work.set(drag,std::round(Light::limits[drag]*sample::sat((x-p.x)/96.)));
        sync(drag);refresh();
    }
    void input(UINT msg,int x,int y,WPARAM)override{
        if(msg==WM_CAPTURECHANGED){
            drag=-1;
            if(swatch>=0){swatch=-1;refresh();}
            return;
        }
        if(swatch>=0){
            if(msg==WM_LBUTTONUP)endColor(x,y);
            return;
        }
        if(drag>=0&&(msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP)){
            adjust(x);
            if(msg==WM_LBUTTONUP){drag=-1;ReleaseCapture();}
            return;
        }
        if(msg!=WM_LBUTTONDOWN)return;
        auto hit=[=](int a,int b,int w,int h){return x>=a&&y>=b&&x<a+w&&y<b+h;};
        if(hit(651,505,26,23)){close(false);return;}
        if(hit(681,505,26,23)){close(true);return;}
        flush();SetFocus(window);
        for(int i=0;i<Light::Count;i++){
            auto p=slot[i];
            if(!enabled(i)||!hit(p.x-1,p.y-1,98,15))continue;
            drag=i;SetCapture(window);adjust(x);return;
        }
        for(int j=0;j<4;j++)if(hit(470,389+17*j,74,16)){
            work.falloff(Light::Falloff(j));refresh();return;
        }
        if(hit(264,355,102,18))work.flags^=Light::noShadow;
        else if(hit(266,89,160,120)||hit(407,209,22,18))isolated=!isolated;
        else if(hit(595,135,17,17))startColor(0);
        else if(work.casts()&&hit(413,376,17,17))startColor(1);
        else return;
        if(swatch<0)refresh();
    }
};
