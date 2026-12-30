#include "sample.inl"
namespace sample {
Id swapRB(Id v){return (v&0xff00)|((v&0xff)<<16)|((v>>16)&0xff);}
Id gray(double f){return 0xff000000|Id(sat(f)*255+.5)*0x10101;}
void tile(Image& dest,const Texture& t,int i,int x,int y,int size,int shape,int channel=0){
    Shader shader(t);
    for(int j=0;j<size;j++)for(int k=0;k<size;k++){
        double u=(k+.5)/size-.5,v=.5-(j+.5)/size,w=.13,lit=1;
        if(shape==0)w+=v*.57;
        if(shape==2){
            double z=.242-u*u-v*v;if(z<0)continue;
            w=std::sqrt(z);lit=.27+1.7*std::max(0.,.62*w+.7*v-.39*u);
        }else if(shape==1){
            if(std::abs(u)>.42||std::abs(v)+.5*std::abs(u)>.485)continue;
            w=.42-std::abs(u);lit=v>.485-w*.5-.21?1.2:u>0?.58:.88;
        }
        Pixel s=shader.get(i,u,v,w);
        Id pixel=255;
        if(channel==1)pixel=gray(s.level);
        else if(channel==2)pixel=gray(.5+3*(shader.get(i,u+.015,v+.012,w).level-s.level));
        else for(float c:s.color)pixel=(pixel<<8)|Id(sat(c*lit)*255+.5);
        dest.pixels[(y+j)*dest.width+x+k]=pixel;
    }
}
}

struct TextureMenus {
    using List=std::vector<std::string>;
    List options[6];
    explicit TextureMenus(const fs::path& data){
        Composite c(data/"dteditors.dat");
        for(auto& m:c.records("menu"))if(m.id>=1001&&m.id<=1005){
            auto& a=options[m.id-1000];
            for(size_t k=0;k+32<=m.payload.size();k+=40){
                auto first=m.payload.begin()+k;
                a.emplace_back(first,std::find(first,first+32,Byte(0)));
            }
        }
    }
    const char* label(int group,int index)const{
        auto& list=options[group];
        return unsigned(index)<list.size()?list[index].c_str():"Custom";
    }
    int pick(HWND h,int group,int current,int x,int y)const{
        HMENU menu=CreatePopupMenu();
        auto& list=options[group];
        for(int i=group==4?3:0;i<int(list.size());++i){
            UINT flags=i==current?MF_CHECKED:0;
            if(i&&i%25==0)flags|=MF_MENUBARBREAK;
            AppendMenuA(menu,flags,i+1,list[i].c_str());
        }
        POINT p{x,y};ClientToScreen(h,&p);
        int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,h,nullptr);
        DestroyMenu(menu);return id?id-1:current;
    }
};
struct TexturePanel:Panel {
    using Panel::Panel;
    bool updating=false;
    bool autoFocus()const override{return false;}
    static void caption(HDC dc,int x,int y,int w,const char* s){
        RECT r{x,y,x+w,y+16};
        DrawTextA(dc,s,-1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    }
    void create(int i,int x,int y,int w){
        HWND field=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_CENTER|ES_AUTOHSCROLL,
            x,y,w,13,window,reinterpret_cast<HMENU>(INT_PTR(4200+i)),GetModuleHandleW(nullptr),nullptr);
        if(!field)throw std::runtime_error("Unable to create a texture field.");
        SendMessageW(field,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        SendMessageW(field,EM_SETLIMITTEXT,15,0);
    }
    INT_PTR controlColor(HDC dc)override{
        SetTextColor(dc,RGB(245,246,245));SetBkColor(dc,RGB(71,71,71));
        SetDCBrushColor(dc,RGB(71,71,71));return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    void put(int i,double v){
        wchar_t buf[32];swprintf_s(buf,L"%.5g",v);
        updating=true;SetDlgItemTextW(window,4200+i,buf);updating=false;
        SendDlgItemMessageW(window,4200+i,EM_SETMODIFY,FALSE,0);
    }
    bool changed(int i){return SendDlgItemMessageW(window,4200+i,EM_GETMODIFY,0,0)!=0;}
    bool get(int i,float& out,bool strict,bool integer=false){
        wchar_t buf[32];GetDlgItemTextW(window,4200+i,buf,32);
        wchar_t* end=nullptr;double v=std::wcstod(buf,&end);
        if(end==buf||*end||!std::isfinite(v)||std::abs(v)>100000||(integer&&v!=std::trunc(v))){
            if(!strict)return false;
            SetFocus(GetDlgItem(window,4200+i));SendDlgItemMessageW(window,4200+i,EM_SETSEL,0,-1);
            throw std::runtime_error(integer?"C requires a whole number.":"Enter a number between -100000 and 100000.");
        }
        out=float(v);return true;
    }
};

struct NoiseEditor final:TexturePanel{
    Texture& target;
    const TextureMenus& menus;
    int index;bool phase;
    Texture::Noise v,initial;
    float& field(int i){return i==0?v.xy:i==1?v.yz:i==2?v.x:i==3?v.y:v.z;}
    NoiseEditor(Scene& s,const fs::path& dir,Texture& t,const TextureMenus& m,int i,bool p):
        TexturePanel(s,dir/"dteditors.dat",268,216),target(t),menus(m),index(i),phase(p),v(t.read(i,p)),initial(v){}
    void init()override{
        SetWindowTextW(window,phase?L"Phase":L"Noise");
        create(0,63,122,61);create(1,63,144,61);
        for(int i=2;i<5;i++)create(i,185,122+(i-2)*21,61);
        fields();SetFocus(window);
    }
    void fields(){for(int i=0;i<5;i++)put(i,field(i));preview();}
    void check(){for(int i=0;i<5;i++)if(changed(i))get(i,field(i),true);}
    void preview(){
        draw(3000,0,0);
        if(v.dimension>=1&&v.dimension<=3)draw(3000+10*v.dimension,23+43*(v.dimension-1),187);
        sample::Field f(v);
        for(int j=0;j<64;j++)for(int i=0;i<64;i++)
            base.pixels[(20+j)*width+178+i]=sample::gray(f((i-32)/64.,(32-j)/64.,.13));
        InvalidateRect(window,nullptr,FALSE);
    }
    void render(HDC dc)override{
        SetTextColor(dc,RGB(247,247,247));
        caption(dc,51,26,103,menus.label(5,v.type));caption(dc,51,50,103,menus.label(1,v.mode));
        text(dc,20,73,130,(L"Octaves   "+std::to_wstring(v.octaves)).c_str());
    }
    void command(int id,int evt)override{
        int i=id-4200;
        if(!updating&&evt==EN_CHANGE&&i>=0&&i<5&&get(i,field(i),false))preview();
    }
    void input(UINT msg,int x,int y,WPARAM)override{
        if(msg!=WM_LBUTTONDOWN)return;
        if(y>=185&&x>=215){close(x>=236);return;}
        if(y>=161&&y<=181&&x<130){v=initial;fields();return;}
        check();
        if(y>=185&&x>=20&&x<155)v.dimension=std::clamp((x-22)/43+1,1,3);
        else if(x<157&&y>=13&&y<49)v.type=menus.pick(window,5,v.type,51,46);
        else if(x<157&&y>=49&&y<71)v.mode=menus.pick(window,1,v.mode,51,71);
        else if(x<157&&y>=71&&y<=92){
            auto menu=CreatePopupMenu();
            for(int i=1;i<=10;i++)AppendMenuW(menu,i==v.octaves?MF_CHECKED:0,i,std::to_wstring(i).c_str());
            POINT p{63,90};ClientToScreen(window,&p);
            int id=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY,p.x,p.y,0,window,nullptr);
            DestroyMenu(menu);if(id)v.octaves=id;
        }else if(y>=117&&y<181){
            bool freq=x>140;
            int i=(freq?2:0)+(y-117)/22;
            if((freq||i<2)&&(x<(freq?158:29)||x>=(freq?248:124))){
                auto& val=field(i);val=std::clamp(val+(x<(freq?158:29)?-1.f:1.f),-100000.f,100000.f);
                put(i,val);
            }
        }
        preview();
    }
    void accept()override{
        check();
        if(v.mode!=initial.mode||v.octaves!=initial.octaves||v.type!=initial.type||v.dimension!=initial.dimension||
           v.xy!=initial.xy||v.yz!=initial.yz||v.x!=initial.x||v.y!=initial.y||v.z!=initial.z)
            target.write(index,phase,v);
    }
};

struct DeepEditor final:TexturePanel{
    fs::path dir;
    Texture& target;
    Texture work;
    TextureMenus menus;
    int active=0,shape=0;
    int display[4]{};
    static constexpr int left[4]={273,90,273,455},top[4]={257,135,80,135};
    int key()const{return Texture::filter(active);}
    DeepEditor(Scene& s,const fs::path& data,Texture& t):
        TexturePanel(s,data/"dteditors.dat",640,480),dir(data),target(t),work(t),menus(data){}
    void init()override{
        SetWindowTextW(window,L"Deep Texture Editor");
        create(0,53,393,57);create(1,130,393,57);create(2,146,411,34);
        load();SetFocus(window);
    }
    void load(){
        put(0,work.real(key()+8));put(1,work.real(key()+12));put(2,int(work.word(key()+4)));preview();
    }
    void read(int i,bool strict){
        float v=0;if(!get(i,v,strict,i==2))return;
        if(i==2)work.set(key()+4,Id(int(v)));
        else work.number(key()+8+4*i,v);
    }
    void check(){for(int i=0;i<3;i++)if(changed(i))read(i,true);}
    void command(int id,int evt)override{
        int i=id-4200;
        if(!updating&&evt==EN_CHANGE&&i>=0&&i<3){read(i,false);preview();}
    }
    void preview(){
        draw(0,0,0);draw(80-10*shape,shape==2?604:shape==1?566:532,11);
        if(work.count()>=2)draw(90,42,46);
        if(work.count()>=3)draw(100,67,54);
        for(int i=-1;i<work.count();i++){
            int x=left[i+1],y=top[i+1];
            sample::tile(base,work,i,x,y,100,shape,display[i+1]);
            if(i>=0)draw(180+30*i+10*display[i+1],x+101,y+7+23*display[i+1]);
            if(i==active)draw(270+10*(i+1),x+1,y-18);
        }
        draw(1000,24,262);
        int b=active<0?3:active;
        draw(1010,123+14*b,277);
        for(int x=0;x<=100;x++){
            int y=int(sample::curve(work,active,x*.01)*65);
            for(int j=0;j<=y;j++)base.pixels[(360-j)*width+x+60]=j==y?0xffdbf1bc:0xff485449;
        }
        draw(2000,409,274);draw(2500,409,347);
        if(active>=0){
            draw(2630,491+14*b,288);draw(2630,493+14*b,359);
            draw(410+30*active,left[active+1]-20,top[active+1]-15);
        }
        InvalidateRect(window,nullptr,FALSE);
    }
    void render(HDC dc)override{
        SetTextColor(dc,RGB(236,236,234));
        for(int i=-1;i<work.count();i++){
            int x=left[i+1],y=top[i+1];
            auto brush=GetStockObject(DC_BRUSH);
            auto old=SelectObject(dc,brush);auto pen=SelectObject(dc,GetStockObject(BLACK_PEN));
            for(int k=0;k<3;k++){
                SetDCBrushColor(dc,sample::swapRB(work.word(Texture::palette(i)+4*k)));
                int cy=y+43+25*k;Ellipse(dc,x-21,cy-7,x-6,cy+8);
            }
            SelectObject(dc,pen);SelectObject(dc,old);
            if(i==active){
                RECT border{x-1,y-1,x+101,y+101};
                FrameRect(dc,&border,GetSysColorBrush(COLOR_3DHILIGHT));
            }
        }
        for(int j=0;j<work.count()-1;j++)caption(dc,j?414:103,78,129,menus.label(2,int(work.word(512+4*j))));
        caption(dc,30,371,162,menus.label(3,int(work.word(key()))));
        if(active>=0){
            caption(dc,443,305,146,menus.label(5,work.read(active,false).type));
            caption(dc,443,375,146,menus.label(5,work.read(active,true).type));
        }
        std::string label=work.name()+"   /   "+(active<0?std::string("Combination"):"Component "+std::to_string(active+1));
        caption(dc,12,451,215,label.c_str());
    }
    void color(int i,int j){
        static COLORREF wells[16]{};
        CHOOSECOLORW c{sizeof(c)};c.hwndOwner=window;c.lpCustColors=wells;c.Flags=CC_FULLOPEN|CC_RGBINIT;
        int off=Texture::palette(i)+4*j;
        c.rgbResult=sample::swapRB(work.word(off));
        if(ChooseColorW(&c))work.set(off,(work.word(off)&0xff000000)|sample::swapRB(c.rgbResult));
    }
    void noise(bool phase){
        if(active<0){
            MessageBoxW(window,L"Select a numbered component to edit its noise or phase.",L"Deep Texture Editor",MB_OK);
            return;
        }
        NoiseEditor panel(scene,dir,work,menus,active,phase);panel.show(window);load();
    }
    void filter(){
        int value=menus.pick(window,3,int(work.word(key())),33,391);
        work.set(key(),Id(value));preview();
    }
    void input(UINT msg,int x,int y,WPARAM wp)override{
        if(msg==WM_KEYDOWN){
            if(wp=='N'||wp=='P'){check();noise(wp=='P');}
            else if(wp=='F'){check();filter();}
            return;
        }
        if(msg!=WM_LBUTTONDOWN)return;
        auto hit=[&](int l,int t,int r,int b){return x>=l&&x<=r&&y>=t&&y<=b;};
        if(hit(554,443,582,474)){close(false);return;}
        if(hit(588,443,626,474)){close(true);return;}
        check();SetFocus(window);
        for(int j=0;j<3;++j)if(hit(14+25*j,j==1?43:51,36+25*j,j==1?65:73)){
            // All three component records remain in a BR7 even when inactive.
            // Changing the count leaves their stored controls intact.
            work.set(504,Id(j+1));active=j;load();return;
        }
        if(hit(531,9,632,40)){shape=x<563?0:x<598?1:2;preview();return;}
        for(int j=0;j<work.count()-1;j++)if(hit(j?414:103,75,j?543:232,98)){
            int p=512+j*4;work.set(p,Id(menus.pick(window,2,int(work.word(p)),x,y)));preview();return;
        }
        if(hit(246,442,326,474)){noise(false);return;}
        if(hit(343,442,428,474)||hit(31,369,194,392)){filter();return;}
        if(hit(439,442,524,474)){noise(true);return;}
        if(hit(31,409,108,427)){
            int k=key();
            std::copy_n(target.raw.data()+k,16,work.raw.data()+k);load();return;
        }
        if(hit(121,272,179,291)){
            int n=std::clamp((x-121)/14,0,3);
            if(n<work.count()||n==3){active=n==3?-1:n;load();}return;
        }
        if(hit(423,282,611,323)||hit(423,352,611,396)){
            bool ph=y>340;
            if(x>=490&&x<=547&&y<(ph?376:302)){
                int n=(x-490)/14;if(n<work.count()){active=n;load();}return;
            }
            noise(ph);return;
        }
        for(int i=-1;i<work.count();i++){
            int a=left[i+1],b=top[i+1];
            if(!hit(a-25,b-22,a+128,b+123))continue;
            active=i;
            if(hit(a-24,b+30,a-3,b+103)){
                int j=std::clamp((y-b-30)/25,0,2);color(i,j);
            }else if(hit(a-25,b+105,a+1,b+124)){
                int k=key()+16;
                int mode=menus.pick(window,4,int(work.word(k))+3,x,y);
                work.set(k,Id(mode-3));
            }else if(hit(a+102,b-21,a+126,b+3)){load();filter();return;}
            else if(i>=0&&hit(a-24,b-21,a+1,b+3)){noise(false);return;}
            else if(i>=0&&hit(a+100,b+101,a+126,b+123)){noise(true);return;}
            else if(i>=0&&hit(a+101,b+7,a+129,b+75))display[i+1]=(y-b-7)/23;
            load();return;
        }
    }
    void accept()override{check();target=work;}
};
