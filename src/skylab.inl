// Private Sky Lab. All editing, including nested DTE operations, uses one draft.
struct SkyLab final:TexturePanel {
    fs::path dir;
    Sky work;
    Viewport& navigator;
    CloudState savedClouds;
    CloudClock clock;
    Art controls;
    bool accepted=false;
    int page,drag=-1;
    double savedSoftness=10;
    bool pending[Sky::Count]{};
    struct Spot {int page,x,y;};
    inline static constexpr Spot spot[Sky::Count]={
        {0,262,113},{0,262,142},{0,262,373},{0,262,418},{0,262,458},{0,262,479},
        {1,162,83},{1,162,112},{1,162,148},{1,162,177},{1,262,207},{1,262,236},
        {1,162,274},{1,162,303},{1,162,330},{1,162,359},{1,262,383},{1,262,412},
        {2,78,161},{2,78,190},{2,78,219},{2,78,274},{2,78,303},{2,78,332},
        {-1,575,402},{-1,575,418}
    };
    struct Chip {int page,x,y;Sky::Swatch key;};
    inline static constexpr Chip chips[]={
        {0,20,479,Sky::Ambient},{0,104,479,Sky::Dome},
        {2,158,141,Sky::Fog},{2,158,254,Sky::Haze},{-1,443,359,Sky::Day}
    };
    struct Check {int page,x,y,w;Sky::Toggle key;};
    inline static constexpr Check checks[]={
        {0,214,353,140,Sky::CastShadow},{1,46,78,67,Sky::Stratus},{1,46,269,67,Sky::Cumulus},
        {2,28,144,50,Sky::GroundFog},{2,28,257,50,Sky::Mist},{-1,401,419,100,Sky::SunLight}
    };
    SkyLab(Scene& s,const fs::path& data,int tab,Viewport& vp):
        TexturePanel(s,data/"editskyfog.dat",640,540),dir(data),work(s.weather()),navigator(vp),savedClouds(vp.clouds),
        controls(artwork(data/"timecontrols.dat")),page(tab){}
    ~SkyLab()override{if(!accepted)navigator.clouds=savedClouds;}
    bool shown(int n)const{return n<0||page==n;}
    double value(int i)const{return work.value(Sky::Field(i));}
    INT_PTR controlColor(HDC dc)override{
        SetTextColor(dc,RGB(23,52,90));SetBkColor(dc,RGB(174,184,206));
        SetDCBrushColor(dc,RGB(174,184,206));return reinterpret_cast<INT_PTR>(GetStockObject(DC_BRUSH));
    }
    void sync(int i){
        put(i,std::round(value(i)*10.)/10.);
        pending[i]=false;
    }
    void init()override{
        SetWindowTextW(window,L"Sky Lab");
        for(int i=0;i<Sky::Count;i++){
            auto p=spot[i];bool angle=i>=Sky::Azimuth;
            create(i,p.x+(angle?0:98),p.y,angle?36:27);sync(i);
        }
        switchTab(page);
    }
    void switchTab(int tab){
        SetFocus(window);page=tab;
        for(int i=0;i<Sky::Count;i++)
            ShowWindow(GetDlgItem(window,4200+i),shown(spot[i].page)?SW_SHOWNA:SW_HIDE);
        refresh();
    }
    void command(int id,int event)override{
        int i=id-4200;
        if(updating||i<0||i>=Sky::Count)return;
        if(event==EN_CHANGE)pending[i]=true;
        if(event==EN_KILLFOCUS&&pending[i]&&readField(i,false))refresh();
    }
    bool readField(int i,bool strict){
        float v=0;
        if(!get(i,v,strict))return false;
        auto r=Sky::ranges[i];
        if(v<r.lo||v>r.hi){
            if(!strict)return false;
            HWND field=GetDlgItem(window,4200+i);
            SetFocus(field);SendMessageW(field,EM_SETSEL,0,-1);
            char s[96];sprintf_s(s,"Use a value between %g and %g.",r.lo,r.hi);
            throw std::runtime_error(s);
        }
        work.set(Sky::Field(i),v);sync(i);
        return true;
    }
    void flush(){
        for(int i=0;i<Sky::Count;i++)if(pending[i])readField(i,true);
    }
    void accept()override{flush();scene.setWeather(work);accepted=true;}
    using Color=Sky::RGBValue;
    static Id rgb(Color c){
        Id pixel=255;
        for(auto f:c)pixel=(pixel<<8)|Id(sample::sat(f)*255+.5);
        return pixel;
    }
    void pick(Sky::Swatch key){
        static COLORREF custom[16]{};
        auto c=work.color(key);
        CHOOSECOLORW cc{sizeof(cc)};
        cc.hwndOwner=window;cc.lpCustColors=custom;cc.Flags=CC_FULLOPEN|CC_RGBINIT;
        auto v=rgb(c);cc.rgbResult=RGB((v>>16)&255,(v>>8)&255,v&255);
        if(ChooseColorW(&cc)){
            auto n=cc.rgbResult;
            work.color(key,{GetRValue(n)/255.f,GetGValue(n)/255.f,GetBValue(n)/255.f});
        }
    }
    // Approximate light and procedural cloud sample for interactive feedback.
    // The scene stores Bryce parameters, never these sampled pixels.
    void preview(){
        double az=value(Sky::Azimuth)*std::numbers::pi/180.;
        double alt=value(Sky::Altitude)*std::numbers::pi/180.;
        double ax=std::sin(az)*std::cos(alt),ay=std::sin(alt),azd=std::cos(az)*std::cos(alt);
        bool lit=work.on(Sky::SunLight);
        double diffuse=lit?std::max(0.,value(Sky::Diffuse)*.01):0;
        double specular=lit?std::max(0.,value(Sky::Specular)*.01):0;
        Color lamp=work.color(Sky::Day),ambient=work.color(Sky::Ambient);
        for(int j=-29;j<=29;j++)for(int i=-29;i<=29;i++){
            double x=i/29.,y=-j/29.,z=1-x*x-y*y;if(z<0)continue;
            z=std::sqrt(z);
            double a=ax*x+ay*y+azd*z;
            double shine=std::pow(std::max(0.,2*z*a-azd),24.)*specular;
            Color c{};
            for(int k=0;k<3;k++)c[k]=float(.035+.09*ambient[k]+(.72*std::max(0.,a)*diffuse+shine*.42)*lamp[k]);
            base.pixels[(346+j)*width+501+i]=rgb(c);
        }
        base.draw(navigator.nano(scene,&work,true),420,119);
    }
    void transport(){
        // Time controls are drawn into the Sky Lab background.
        int n=navigator.clouds.frame();
        int left=29+548*n/CloudState::last;
        base.draw(controls.at(230),left,500);
        if(clock.playing)base.draw(controls.at(101),255,513);
    }
    void refresh(){
        draw(1,0,0);
        if(page==0){draw(13,12,85);draw(120,32,44);}
        if(page==1){draw(14,13,72);draw(121,203,44);}
        if(page==2){draw(15,12,90);draw(122,378,44);}
        for(int i=0;i<Sky::Azimuth;i++){
            auto p=spot[i];if(p.page!=page)continue;
            draw(800,p.x,p.y);
            const auto& bar=art.at(801);
            int n=int(std::round(bar.width*sample::sat(value(i)/Sky::ranges[i].hi)));
            if(!n)continue;
            Image slice{n,bar.height,std::vector<Id>(size_t(n)*bar.height)};
            for(int j=0;j<bar.height;j++)
                std::copy_n(bar.pixels.data()+j*bar.width,n,slice.pixels.data()+j*n);
            base.draw(slice,p.x,p.y);
        }
        for(auto c:checks)if(shown(c.page)){
            if(c.key==Sky::SunLight){if(!work.on(c.key))draw(1013,c.x,c.y);}
            else if(work.on(c.key))draw(1012,c.x,c.y);
        }
        if(!page&&value(Sky::Softness)>0)draw(1012,214,398);
        if(page==1)for(int i=0;i<2;i++)sample::tile(base,work.layers[i],-1,38,97+191*i,92,0);
        if(page==1)for(int i=0;i<2;i++){
            double angle=work.wind(i);
            int x=330+int(std::round(20.*std::cos(angle)));
            int y=(i?324:145)-int(std::round(20.*std::sin(angle)));
            draw(2021,x-13,y-13);
        }
        transport();
        draw(70,440,312);
        for(auto c:chips)if(shown(c.page)){
            Id tint=rgb(work.color(c.key));
            for(int j=0;j<12;j++)std::fill_n(base.pixels.begin()+(j+c.y)*width+c.x,13,tint);
        }
        preview();
        InvalidateRect(window,nullptr,FALSE);
    }
    void adjust(int x,int y){
        if(drag==Sky::Count+3){
            navigator.clouds.seek(CloudClock::scrub(x,42,590));
        }else if(drag>Sky::Count){
            int i=drag-Sky::Count-1;
            int dx=x-330,dz=(i?324:145)-y;
            if(dx*dx+dz*dz>4)work.wind(i,std::atan2(double(dz),double(dx)));
        }else if(drag==Sky::Count){
            double az=std::fmod(72000.+startAz+(x-startX)*2.,360.);
            work.aim(az,std::clamp(startAlt+(startY-y)*1.5,-90.,90.));
            sync(Sky::Azimuth);sync(Sky::Altitude);
        }else{
            auto p=spot[drag];auto r=Sky::ranges[drag];
            double v=std::round(r.hi*sample::sat((x-p.x)/95.));
            work.set(Sky::Field(drag),v);sync(drag);
        }
        refresh();
    }
    int startX=0,startY=0;
    double startAz=0,startAlt=0;
    void input(UINT msg,int x,int y,WPARAM key)override{
        if(msg==WM_TIMER&&key==CloudClock::timer){
            if(clock.advance(window,navigator.clouds)){
                // Restore just the time strip, including the previous head.
                const auto& background=art.at(1);
                if(background.width>=width&&background.height>=530)for(int row=496;row<530;row++)
                    std::copy_n(background.pixels.data()+row*background.width,width,base.pixels.data()+row*width);
                try{transport();preview();InvalidateRect(window,nullptr,FALSE);}
                catch(...){clock.pause(window);throw;}
            }
            return;
        }
        if(msg==WM_CAPTURECHANGED){drag=-1;return;}
        if(drag>=0&&(msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP)){
            adjust(x,y);
            if(msg==WM_LBUTTONUP){drag=-1;ReleaseCapture();}
            return;
        }
        if(msg!=WM_LBUTTONDOWN)return;
        auto hit=[=](int a,int b,int w,int h){return x>=a&&y>=b&&x<a+w&&y<b+h;};
        if(hit(572,508,24,23)){close(false);return;}
        if(hit(602,508,24,23)){close(true);return;}
        flush();SetFocus(window);
        if(hit(255,509,29,20)){clock.toggle(window,navigator.clouds);refresh();return;}
        clock.pause(window);
        if(hit(163,509,184,20)){
            auto& state=navigator.clouds;
            if(x<195)state.seek(0);
            else if(x<225)state.seek(state.frame()-1);
            else if(x>=315)state.seek(CloudState::last);
            else if(x>=285)state.seek(state.frame()+1);
            refresh();return;
        }
        if(hit(29,496,575,14)){
            drag=Sky::Count+3;SetCapture(window);adjust(x,y);return;
        }
        if(hit(31,44,146,26)){switchTab(0);return;}
        if(hit(203,44,143,26)){switchTab(1);return;}
        if(hit(378,44,137,26)){switchTab(2);return;}
        if(hit(546,44,55,26)){
            MessageBoxW(window,L"Image-based lighting is preserved. HDRI editing is unavailable in this build.",L"Sky Lab",MB_OK);return;
        }
        if(hit(471,316,60,60)){
            startX=x;startY=y;startAz=value(Sky::Azimuth);startAlt=value(Sky::Altitude);
            drag=Sky::Count;SetCapture(window);return;
        }
        for(auto c:chips)if(shown(c.page)&&hit(c.x-1,c.y-1,15,14)){pick(c.key);refresh();return;}
        for(auto c:checks)if(shown(c.page)&&hit(c.x,c.y-2,c.w,15)){
            work.enable(c.key,!work.on(c.key));refresh();return;
        }
        if(!page&&hit(214,396,122,15)){
            double v=value(Sky::Softness);
            if(v>0)savedSoftness=std::min(100.,v);
            work.set(Sky::Softness,v>0?0:savedSoftness);sync(Sky::Softness);refresh();return;
        }
        if(page==1)for(int i=0;i<2;i++){
            if(hit(304,(i?324:145)-25,52,50)){
                drag=Sky::Count+i+1;SetCapture(window);adjust(x,y);return;
            }
            int dy=i*191;
            if(hit(103,194+dy,29,14)||hit(38,97+dy,92,92)){
                DeepEditor panel(scene,dir,work.layers[i]);panel.show(window);refresh();return;
            }
            if(hit(39,194+dy,36,14)){work.layers[i]=scene.cloud(i);refresh();return;}
        }
        for(int i=0;i<Sky::Azimuth;i++){
            auto p=spot[i];if(p.page!=page||!hit(p.x,p.y-1,97,15))continue;
            drag=i;SetCapture(window);adjust(x,y);return;
        }
    }
};
