// Dialogs are rendered from the owner's installed composites at runtime.
fs::path examples(){
    std::wstring buf(32768,0);
    auto n=GetModuleFileNameW(nullptr,buf.data(),DWORD(buf.size()));
    if(!n||n>=buf.size())throw std::runtime_error("Cannot locate editor");
    buf.resize(n);
    auto dir=fs::path(buf).parent_path();
    if(dir.filename()=="build"&&dir.parent_path().filename()=="src")dir=dir.parent_path().parent_path();
    return dir/"examples";
}
struct Panel {
    int width,height;
    Image base;
    HFONT font=nullptr;
    HWND window=nullptr;
    Scene& scene;
    Art art;
    explicit Panel(Scene& s,const fs::path& data,int w,int h)
        :width(w),height(h),base{w,h,std::vector<Id>(size_t(w)*h,0xffa3a59b)},scene(s),art(artwork(data)){}
    virtual ~Panel(){if(font)DeleteObject(font);}
    void draw(Id key,int x,int y){base.draw(art.at(key),x,y);}
    virtual void init(){}
    virtual bool autoFocus()const{return true;}
    virtual void command(int,int){}
    virtual INT_PTR controlColor(HDC){return FALSE;}
    virtual void render(HDC){}
    virtual void accept()=0;
    virtual void input(UINT,int,int,WPARAM){}
    void close(bool ok){
        if(ok)accept();
        EndDialog(window,ok?IDOK:IDCANCEL);
    }
    void text(HDC dc,int x,int y,int w,const wchar_t* label){
        RECT r{x,y,x+w,y+16};DrawTextW(dc,label,-1,&r,DT_VCENTER|DT_CENTER|DT_SINGLELINE|DT_NOPREFIX);
    }
    static INT_PTR CALLBACK proc(HWND h,UINT msg,WPARAM w,LPARAM l){
        auto p=reinterpret_cast<Panel*>(GetWindowLongPtrW(h,DWLP_USER));
        try{
            if(msg==WM_INITDIALOG){
                p=reinterpret_cast<Panel*>(l);p->window=h;
                SetWindowLongPtrW(h,DWLP_USER,l);
                RECT r{};GetWindowRect(GetParent(h),&r);
                RECT box{0,0,p->width,p->height};
                AdjustWindowRect(&box,DWORD(GetWindowLongPtrW(h,GWL_STYLE)),FALSE);
                auto sx=box.right-box.left,sy=box.bottom-box.top;
                SetWindowPos(h,nullptr,(r.left+r.right-sx)/2,(r.top+r.bottom-sy)/2,sx,sy,SWP_NOZORDER);
                p->font=CreateFontW(-11,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,
                                          ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Arial");
                p->init();return p->autoFocus()?TRUE:FALSE;
            }
            if(!p)return FALSE;
            switch(msg){
            case WM_ERASEBKGND:return TRUE;
            case WM_CLOSE:p->close(false);return TRUE;
            case WM_CTLCOLOREDIT:return p->controlColor(reinterpret_cast<HDC>(w));
            case WM_COMMAND:
                if(LOWORD(w)==IDOK||LOWORD(w)==IDCANCEL){p->close(LOWORD(w)==IDOK);return TRUE;}
                p->command(LOWORD(w),HIWORD(w));return FALSE;
            case WM_PAINT:{
                PAINTSTRUCT paint{};auto dc=BeginPaint(h,&paint);
                try{
                    BITMAPINFO bi{};auto& bh=bi.bmiHeader;bh.biSize=sizeof(bh);
                    bh.biWidth=p->width;bh.biHeight=-p->height;bh.biPlanes=1;bh.biBitCount=32;
                    SetDIBitsToDevice(dc,0,0,p->width,p->height,0,0,0,p->height,p->base.pixels.data(),&bi,DIB_RGB_COLORS);
                    auto prior=SelectObject(dc,p->font);
                    SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(39,39,39));
                    p->render(dc);SelectObject(dc,prior);
                }catch(...){EndPaint(h,&paint);throw;}
                EndPaint(h,&paint);return TRUE;
            }
            case WM_TIMER:
                if(w!=0x8c11)return FALSE;
                p->input(msg,0,0,w);return TRUE;
            case WM_LBUTTONDOWN:case WM_LBUTTONUP:case WM_RBUTTONDOWN:case WM_RBUTTONUP:
            case WM_MOUSEMOVE:case WM_MOUSEWHEEL:case WM_KEYDOWN:case WM_CAPTURECHANGED:
                p->input(msg,GET_X_LPARAM(l),GET_Y_LPARAM(l),w);return TRUE;
            }
        }catch(const std::exception& ex){
            MessageBoxA(h,ex.what(),"8ryce",MB_ICONWARNING);
            if(msg==WM_INITDIALOG)EndDialog(h,IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }
    void show(HWND owner){
        struct alignas(4) Empty { DLGTEMPLATE t;WORD menu,cls,name; } d{};
        d.t.style=WS_POPUP|WS_BORDER|WS_CLIPCHILDREN|DS_CENTER;
        d.t.cx=160;d.t.cy=190;
        if(DialogBoxIndirectParamW(GetModuleHandleW(nullptr),&d.t,owner,proc,reinterpret_cast<LPARAM>(this))==-1)
            throw std::runtime_error("Could not open panel");
    }
};
struct Attributes:Panel {
    std::array<std::string,9> initial;
    std::array<double,9> values{};
    bool constrain=false,boolean=false;
    int role=0;
    void redraw(){
        draw(1,0,20);
        if(boolean){
            draw(1001,31,96+15*role);
        }else draw(7,31,96);
        if(constrain)draw(1003,219,218);
        if(window)InvalidateRect(window,nullptr,FALSE);
    }
    Attributes(Scene& s,const fs::path& dir):Panel(s,dir/"editobjattrs.dat",240,357){
        draw(20,0,0);draw(1,0,20);draw(40,215,339);draw(50,195,339);draw(1001,31,96);
        auto& o=s.active();auto& b=o.pose;
        boolean=s.flat()&&!o.lamp&&!o.side&&o.kind!="plne"&&o.kind!="slab"&&o.kind!="circ"&&o.kind!="sqre";
        role=o.role==8?1:o.role==16?2:o.role==32?3:0;
        redraw();
        auto d=Viewport::dimensions(o);
        auto length=[&](int i){return std::hypot(b[i],b[i+1],b[i+2]);};
        double rad=std::numbers::pi/180;
        double y=std::asin(std::clamp(-b[2]/length(0),-1.,1.));
        double x=std::atan2(b[5]/length(3),b[8]/length(6)),z=std::atan2(b[1],b[0]);
        if(std::abs(std::cos(y))<1e-8){x=std::atan2(-b[7],b[4]*length(6)/length(3));z=0;}
        values={b[9],b[10],b[11],x/rad,y/rad,z/rad,d.x,d.y,d.z};
        for(size_t i=0;i<values.size();i++){
            std::ostringstream str;str<<std::setprecision(6)<<(std::abs(values[i])<1e-8?0.:values[i]);initial[i]=str.str();
        }
    }
    void edit(int id,const std::string& value,int x,int y,int w,bool locked=false){
        auto control=CreateWindowExA(0,"EDIT",value.c_str(),WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL|
            (id==10?ES_LEFT:ES_CENTER)|(locked?ES_READONLY:WS_TABSTOP),x,y,w,13,window,
            reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        if(!control)throw std::runtime_error("Cannot create numeric field");
        SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        SendMessageW(control,EM_SETLIMITTEXT,id==10?255:24,0);
    }
    void init()override{
        SetWindowTextW(window,L"Object Attributes");
        edit(10,scene.active().name,10,72,220);
        for(int i=0;i<9;i++)edit(i+20,initial[i],55+53*(i%3),228+21*(i/3),42,i>=6&&std::abs(values[i])<1e-7);
        for(int i=0;i<3;i++)edit(i+29,initial[i],55+53*i,207,42,true);
    }
    void render(HDC dc)override{text(dc,52,190,156,L"World Space");}
    void input(UINT msg,int x,int y,WPARAM)override{
        if(msg!=WM_LBUTTONDOWN)return;
        if(y<20){SendMessageW(window,WM_NCLBUTTONDOWN,HTCAPTION,0);return;}
        if(y>=339&&x>=195){close(x>=215);return;}
        if(boolean&&x>=31&&x<92&&y>=96&&y<154){
            role=(y-96)/15;
            redraw();return;
        }
        if(x>=217&&x<=235&&y>=215&&y<=238){
            constrain=!constrain;
            redraw();
            InvalidateRect(window,nullptr,FALSE);
        }
    }
    std::string read(int id){
        char buf[256]{};GetDlgItemTextA(window,id,buf,256);return buf;
    }
    void accept()override{
        auto& o=scene.active();
        auto b=o.pose;
        auto v=values;
        bool rotate=false;
        int axis=-1;
        for(int i=0;i<9;i++){
            auto value=read(i+20);
            if(initial[i]==value)continue;
            char* end=nullptr;double x=std::strtod(value.c_str(),&end);
            if(end==value.c_str()||*end||!std::isfinite(x)||std::abs(x)>1e7||(i>=6&&x<=1.e-7))
                throw std::runtime_error("Enter a number in each field. Sizes must be positive.");
            v[i]=x;
            if(i>=3&&i<6)rotate=true;
            if(i>=6)axis=i;
        }
        if(constrain&&axis>=6)for(int i=6;i<9;i++)v[i]=values[i]*(v[axis]/values[axis]);
        if(rotate){
            const auto angle=std::numbers::pi/180.;
            double cx=cos(v[3]*angle),sx=sin(v[3]*angle),cy=cos(v[4]*angle),sy=sin(v[4]*angle),
                   cz=cos(v[5]*angle),sz=sin(v[5]*angle);
            b={cz*cy,sz*cy,-sy,cz*sy*sx-sz*cx,sz*sy*sx+cz*cx,cy*sx,
               cz*sy*cx+sz*sx,sz*sy*cx-cz*sx,cy*cx,0,0,0};
        }
        for(int j=0;j<3;j++){
            b[9+j]=v[j];
            auto& orig=o.pose;
            auto scale=rotate?std::hypot(orig[j*3],orig[j*3+1],orig[j*3+2]):1.;
            if(values[6+j]>1e-7)scale*=v[6+j]/values[6+j];
            for(int i=0;i<3;i++)b[3*j+i]*=scale;
        }
        constexpr int flags[]={0,8,16,32};
        scene.attributes(read(10),b,o.material,boolean?flags[role]:-1);
    }
};

struct TerrainPanel:Panel{
    using Field=SceneObject::Field;
    using Sample=std::uint16_t;
    static constexpr int X=75,Y=44,W=384,A=491,B=222;
    int n,brush=4,hardness=4,flow=5,mode=0,px=0,py=0,activeKnob=0,startKnob=0;
    Field surface,undo;
    std::vector<Element> actions;
    bool touched=false;
    TerrainPanel(Scene& s,const fs::path& path):Panel(s,path/"terraineditor.dat",802,604),
        n(s.active().side),surface(*s.active().heights){
        auto& tile=art.at(1);
        for(int y=0;y<height;y+=tile.height)for(int x=0;x<width;x+=tile.width)draw(1,x,y);
        Composite dat(path/"terraineditor.dat");
        for(auto& e:dat.elements(401))if(e.id>=104&&e.id<=133)actions.push_back(e);
        // Elevation uses gray labels on a dark charcoal ground.
        auto& elevation=art.at(100);
        for(int y=24;y<elevation.height-5;++y)for(int x=5;x<elevation.width-5;++x){
            auto& c=elevation.pixels[size_t(y)*elevation.width+x];
            auto lum=int(c&255);
            if(lum>52) c=(c&0xff000000u)|Id(std::min(226,52+(lum-52)*4))*0x10101u;
        }
        draw(100,A,B);draw(70,743,543);draw(80,685,543);
        draw(60,109,548);draw(535,15,41);draw(532,15,183);draw(533,17,235);
        refresh();
    }
    int cell(int x,int y)const{return std::clamp(y,0,n-1)*n+std::clamp(x,0,n-1);}
    static Sample clip(double v){return Sample(std::clamp(v,0.,65535.));}
    void refresh(){
        draw(500+brush,15,78);draw(510+hardness,15,113);draw(520+flow,15,148);
        for(auto& e:actions){
            auto r=e.bounds;
            if(e.id==104)draw(206,A+r.left,B+r.top);
            else draw(e.id==106?202:e.id<=107?204:200,A+r.left,B+r.top);
        }
        auto plot=[&](int x,int y,Id color){base.pixels[size_t(y)*width+x]=0xff000000|color;};
        for(int y=-2;y<W+2;y++)for(int x=-2;x<W+2;x++){
            auto c=surface[cell(x*n/W,y*n/W)]>>8;
            plot(X+x,Y+y,x<0||x>=W||y<0||y>=W?0x31332e:c*0x10101);
        }
        // Orthographic relief thumbnail. Project far rows first and fill
        // vertical gaps between samples to keep steep ridges solid.
        for(int y=0;y<192;y++)for(int x=0;x<256;x++)plot(505+x,19+y,0x7389b6+Id(y*3/4)*0x010100u+Id(y/3));
        int step=std::max(1,n/256);
        for(int z=0;z<256;z++)for(int i=0;i<256;i++){
            int x=i*n/256,y=z*n/256;
            double h=surface[cell(x,y)]/65535.;
            double dx=(surface[cell(x-step,y)]-surface[cell(x+step,y)])/4096.;
            double dy=(surface[cell(x,y-step)]-surface[cell(x,y+step)])/4096.;
            double light=std::clamp(.48+.61*(1+dx*.6-dy*.5)/std::hypot(dx,dy,1.),.22,1.2);
            Id color=(Id((86+112*h)*light)<<16)|(Id((84+99*h)*light)<<8)|Id((63+108*h)*light);
            int level=88+z*2/5;
            for(int j=level-int(84*h);j<=level;j++)plot(505+i,19+j,color);
        }
        if(window)InvalidateRect(window,nullptr,FALSE);
    }
    void init()override{SetWindowTextW(window,L"Terrain Editor");}
    void render(HDC dc)override{
        SetTextColor(dc,RGB(45,45,43));text(dc,75,22,W,L"Terrain Canvas");
        text(dc,70,442,396,L"Left drag raises terrain. Right drag lowers it. Scroll to resize.");
        text(dc,70,462,396,L"Drag the brush controls for size, hardness and flow.");
        text(dc,70,485,396,(std::to_wstring(n)+L" x "+std::to_wstring(n)+L"    /    16 bit").c_str());
    }
    void accept()override{
        if(touched&&surface!=*scene.active().heights)
            scene.terrain(std::make_shared<const Field>(surface));
    }
    void dab(int mx,int my,int sign){
        int cx=(mx-X)*n/W,cy=(my-Y)*n/W;
        double radius=std::max(1.,n*(2.+brush*brush*.68)/W);
        int r=int(std::ceil(radius));
        for(int y=std::max(0,cy-r);y<=std::min(n-1,cy+r);++y)
            for(int x=std::max(0,cx-r);x<=std::min(n-1,cx+r);++x){
                auto& v=surface[cell(x,y)];
                double f=std::clamp((1-std::hypot(x-cx,y-cy)/radius)/(1.-hardness*.1),0.,1.);
                v=clip(v+sign*(flow+1)*530*f*f*(3-2*f));
            }
        touched=true;
    }
    // The private reference establishes the storage and scale. This is our
    // own ridged height generator, with independent, deterministic row bands.
    template<class F>void bands(F fn){
        int count=std::clamp(int(std::thread::hardware_concurrency()),1,std::max(1,n/16));
        std::vector<std::jthread> work;
        for(int b=1;b<count;b++)work.emplace_back(fn,n*b/count,n*(b+1)/count);
        fn(0,n/count);
    }
    void fractal(bool eroded){
        Id seed=Id(GetTickCount64());
        auto value=[=](int x,int y){
            Id h=Id(x)*0x8da6b343u+Id(y)*0xd8163841u+seed;
            h=(h^(h>>16))*0x45d9f3bu;h=(h^(h>>16))*0x45d9f3bu;
            return double((h^(h>>16))&65535)/32767.5-1.;
        };
        auto noise=[&](double u,double v){
            int i=int(std::floor(u)),j=int(std::floor(v));
            double tx=u-i,ty=v-j;
            tx*=tx*(3-2*tx);ty*=ty*(3-2*ty);
            return std::lerp(std::lerp(value(i,j),value(i+1,j),tx),
                             std::lerp(value(i,j+1),value(i+1,j+1),tx),ty);
        };
        Field output(surface.size());
        bands([&](int begin,int end){
            for(int y=begin;y<end;y++)for(int x=0;x<n;x++){
                double u=2.*x/(n-1)-1,v=2.*y/(n-1)-1;
                double a=2.5*u+.48*noise(u*2+15,v+3),b=2.5*v+.48*noise(u-24,v*2);
                double sum=0,weight=.54;
                for(int i=0;i<8;i++){
                    double ridge=1-std::abs(noise(a,b));
                    sum+=ridge*ridge*weight;
                    double ax=a;
                    a=1.57*ax-1.3*b+7.25;b=1.3*ax+1.57*b-23.5;weight*=.525;
                }
                double fall=std::max(0.,1.-std::hypot(u,v));
                output[cell(x,y)]=clip(65535*fall*(.46+.78*sum));
            }
        });
        if(eroded){
            Field prev(output.size());
            for(int pass=0;pass<9;++pass){
                prev.swap(output);
                bands([&](int begin,int end){
                    for(int y=begin;y<end;y++)for(int x=0;x<n;x++){
                        int i=cell(x,y);
                        auto transfer=[&](int j){int d=int(prev[j])-prev[i];return d-std::clamp(d,-440,440);};
                        int delta=transfer(cell(x-1,y))+transfer(cell(x+1,y))+transfer(cell(x,y-1))+transfer(cell(x,y+1));
                        output[i]=clip(prev[i]+delta*.19);
                    }
                });
            }
        }
        undo=std::move(surface);surface=std::move(output);touched=true;refresh();
    }
    void picture(){
        std::array<wchar_t,32768> filename{};
        OPENFILENAMEW request{};request.lStructSize=sizeof(request);request.hwndOwner=window;
        request.lpstrFilter=L"Height map\0*.png;*.bmp;*.jpg;*.jpeg;*.tif;*.tiff\0\0";
        request.lpstrFile=filename.data();request.nMaxFile=DWORD(filename.size());
        request.Flags=OFN_EXPLORER|OFN_PATHMUSTEXIST|OFN_FILEMUSTEXIST|OFN_DONTADDTORECENT|OFN_NOCHANGEDIR;
        if(!GetOpenFileNameW(&request))return;
        ULONG_PTR token{};
        Gdiplus::GdiplusStartupInput input;
        if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)throw std::runtime_error("GDI+ unavailable");
        struct End {ULONG_PTR token;~End(){Gdiplus::GdiplusShutdown(token);}} cleanup{token};
        Gdiplus::Bitmap image(filename.data());
        int w=int(image.GetWidth()),h=int(image.GetHeight());
        if(w<1||h<1||w>32768||h>32768)throw std::runtime_error("Cannot read this height map.");
        Field output(surface.size());
        Gdiplus::Rect rect(0,0,w,h);Gdiplus::BitmapData pixels{};
        if(image.LockBits(&rect,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&pixels)!=Gdiplus::Ok)
            throw std::runtime_error("Could not decode the height map.");
        auto sample=[&](int x,int y){
            auto p=static_cast<const Byte*>(pixels.Scan0)+std::ptrdiff_t(std::min(y,h-1))*pixels.Stride+4*std::min(x,w-1);
            return (p[2]*.2126+p[1]*.7152+p[0]*.0722)*257.;
        };
        for(int y=0;y<n;y++)for(int x=0;x<n;x++){
            double u=double(x)*(w-1)/(n-1),v=double(y)*(h-1)/(n-1);
            int i=int(u),j=int(v);
            output[cell(x,y)]=clip(std::lerp(std::lerp(sample(i,j),sample(i+1,j),u-i),
                std::lerp(sample(i,j+1),sample(i+1,j+1),u-i),v-j)+.5);
        }
        image.UnlockBits(&pixels);
        undo=std::move(surface);surface=std::move(output);touched=true;refresh();
    }
    void filter(Id id){
        if(id==106){if(!undo.empty()){surface.swap(undo);refresh();}return;}
        if(id==108||id==109){fractal(id==109);return;}
        if(id==110){picture();return;}
        undo=surface;touched=true;
        auto lohi=std::minmax_element(undo.begin(),undo.end());
        auto low=*lohi.first,high=*lohi.second;
        auto sample=[&](int x,int y)->double{return undo[cell(x,y)];};
        Id seed=Id(GetTickCount64());
        for(int y=0;y<n;y++)for(int x=0;x<n;x++){
            auto old=sample(x,y),value=old;
            auto avg=(sample(x-1,y)+sample(x+1,y)+sample(x,y-1)+sample(x,y+1))*.25;
            double a=2.*x/(n-1)-1,b=2.*y/(n-1)-1;
            double r=std::hypot(a,b),edge=std::max(std::abs(a),std::abs(b));
            seed=1664525u*seed+1013904223u;
            double noise=double(seed>>16)/65535.-.5;
            switch(id){
            case 104:value=0;break;
            case 105:value=65535-old;break;
            case 107:value=old+.6*std::min(0.,avg-old);break;
            case 111:value=old+std::pow(std::abs(noise)*2,18)*28000;break;
            case 112:value=old+8000*(1+cos(18*a)*cos(18*b));break;
            case 113:value=old*.8;break;
            case 114:value=(old-low)*65535/std::max(1,int(high-low));break;
            case 115:value=std::round(old/4096)*4096;break;
            case 116:value=fmod(2*old,65536.);break;
            case 117:value=old+2000*sin(old/700);break;
            case 118:value=old+(GetKeyState(VK_SHIFT)<0?-4096:4096);break;
            case 119:value=2*old-avg;break;
            case 120:value=.2*old+.8*avg;break;
            case 121:value=old*exp(-2.*r*r);break;
            case 122:value=old*std::min(1.,(1-edge)*6);break;
            case 123:value=old*std::clamp((1-r)*4,0.,1.);break;
            case 124:value=old+noise*6500;break;
            case 125:value=old+noise*std::abs(avg-old)*4;break;
            case 126:value=old+noise*old*.3;break;
            case 127:value=old+16000*exp(-6.*r*r);break;
            case 128:value=old+noise*12000;break;
            case 129:value=old+24000*pow(edge,5);break;
            case 130:value=avg+(old-avg)*.2;break;
            case 131:value=old+16000*exp(-25*std::min(a*a,b*b));break;
            case 132:value=old+16000*exp(-25*pow(std::abs(a)-std::abs(b),2));break;
            case 133:value=old+15000*exp(-80*pow(r-.65,2));break;
            }
            surface[cell(x,y)]=clip(value);
        }
        refresh();
    }
    void input(UINT msg,int x,int y,WPARAM w)override{
        if(msg==WM_CAPTURECHANGED||msg==WM_LBUTTONUP||msg==WM_RBUTTONUP){
            mode=activeKnob=0;if(GetCapture()==window)ReleaseCapture();return;
        }
        if(msg==WM_MOUSEWHEEL){brush=std::clamp(brush+(GET_WHEEL_DELTA_WPARAM(w)>0?1:-1),0,9);refresh();return;}
        if(msg==WM_KEYDOWN&&w=='Z'&&GetKeyState(VK_CONTROL)<0){filter(106);return;}
        if(msg==WM_LBUTTONDOWN||msg==WM_RBUTTONDOWN){
            if(y>=543&&x>=685){close(x>=743);return;}
            if(Rect{X,Y,X+W,Y+W}.contains(x,y)){
                undo=surface;mode=msg==WM_LBUTTONDOWN?1:-1;px=x;py=y;SetCapture(window);
                dab(x,y,mode);refresh();return;
            }
            if(x>=10&&x<48&&y>=76&&y<180){
                activeKnob=1+(y-76)/35;startKnob=activeKnob==1?brush:activeKnob==2?hardness:flow;
                px=x;py=y;SetCapture(window);return;
            }
            for(auto& e:actions){
                auto r=e.bounds;
                if(r.left<40)r.right=e.id==104?78:132;
                else if(r.left>245)r.left=148;
                else if(e.id<=107)r.right+=46;
                if(r.contains(x-A,y-B)){filter(e.id);return;}
            }
            if(y<20)SendMessageW(window,WM_NCLBUTTONDOWN,HTCAPTION,0);
        }
        if(msg==WM_MOUSEMOVE&&activeKnob){
            auto& target=activeKnob==1?brush:activeKnob==2?hardness:flow;
            target=std::clamp(startKnob+(x-px+py-y)/6,0,activeKnob==3?11:9);
            refresh();
        }else if(msg==WM_MOUSEMOVE&&mode){
            x=std::clamp(x,X,X+W-1);y=std::clamp(y,Y,Y+W-1);
            int steps=int(std::ceil(std::hypot(x-px,y-py)/std::max(1.,brush*brush*.23)));
            for(int j=1;j<=steps;j++)dab(px+(x-px)*j/steps,py+(y-py)*j/steps,mode);
            px=x;py=y;refresh();
        }
    }
};
