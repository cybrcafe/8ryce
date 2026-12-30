// The owner's colorpicker.dat supplies the artwork and hit areas. Only
// accepting commits a new color. Switching models does not round the RGB data.
struct LightColors final:TexturePanel {
    using Color=Light::Color;
    using Values=std::array<double,3>;
    enum Model {RGBMode,HSVMode,HLSMode,CMYMode};
    Model mode=RGBMode;
    Color& result;
    Color color;
    Values channels{};
    int drag=-1;
    bool pending[3]{};
    double hue=0.;
    inline static constexpr int tabs[]={17,71,126,181};
    inline static constexpr int labels[]={15,18,17,16};
    LightColors(Scene& s,const fs::path& data,Color& c):
        TexturePanel(s,data/"colorpicker.dat",365,144),result(c),color(c){}
    INT_PTR controlColor(HDC dc)override{
        SetBkColor(dc,RGB(255,255,255));SetTextColor(dc,RGB(36,36,36));
        return reinterpret_cast<INT_PTR>(GetStockObject(WHITE_BRUSH));
    }
    int limit(int i)const{return mode==RGBMode||mode==CMYMode?255:i==0?360:100;}
    Color convert(const Values& a)const{
        if(mode==RGBMode||mode==CMYMode){
            Color out{};
            for(int i=0;i<3;i++)out[i]=float(mode==RGBMode?a[i]/255.:1.-a[i]/255.);
            return out;
        }
        double h=a[0]/60.;
        double s=a[mode==HSVMode?1:2]/100.,v=a[mode==HSVMode?2:1]/100.;
        double c=mode==HSVMode?s*v:s*(1.-std::abs(2*v-1));
        double offset=mode==HSVMode?v-c:v-.5*c;
        auto channel=[&](double k){
            return float(std::clamp(offset+c*std::clamp(std::abs(std::fmod(h+k,6.)-3.)-1.,0.,1.),0.,1.));
        };
        return {channel(0),channel(4),channel(2)};
    }
    void model(Model next){
        mode=next;
        double r=sample::sat(color[0]),g=sample::sat(color[1]),b=sample::sat(color[2]);
        double hi=std::max({r,g,b}),lo=std::min({r,g,b}),c=hi-lo;
        if(c>0){
            hue=60*(hi==r?(g-b)/c:hi==g?2.+(b-r)/c:4.+(r-g)/c);
            if(hue<0)hue+=360.;
        }
        if(mode==RGBMode)channels={255*r,255*g,255*b};
        if(mode==CMYMode)channels={255*(1-r),255*(1-g),255*(1-b)};
        if(mode==HSVMode)channels={hue,hi>0?100*c/hi:0,100*hi};
        if(mode==HLSMode){
            double l=(hi+lo)*.5;
            channels={hue,l*100,c>0?100*c/(1-std::abs(2*l-1)):0};
        }
        for(int i=0;i<3;i++){put(i,std::round(channels[i]));pending[i]=false;}
        refresh();
    }
    void init()override{
        SetWindowTextW(window,L"Colors");
        for(int i=0;i<3;i++)create(i,37,42+i*24,27);
        model(RGBMode);
        auto first=GetDlgItem(window,4200);
        SetFocus(first);SendMessageW(first,EM_SETSEL,0,-1);
    }
    void refresh(){
        draw(6,0,0);
        draw(labels[mode],7,36);
        for(int i=0;i<4;i++)draw(7+2*i+(i==mode),tabs[i],i==3?126:125);
        draw(4,320,125);draw(2,340,125);
        for(int j=0;j<17;j++)std::fill_n(base.pixels.begin()+(16+j)*width+299,31,SkyLab::rgb(color));
        for(int i=0;i<3;i++){
            int x=int(std::round(256*channels[i]/limit(i)));
            for(int j=0;j<=256;j++){
                auto v=channels;v[i]=j*limit(i)/256.;
                Id tone=SkyLab::rgb(convert(v));
                for(int y=0;y<17;y++){
                    bool tip=std::abs(j-x)<=3-std::min(y,16-y);
                    base.pixels[(40+i*24+y)*width+73+j]=tip?(std::abs(j-x)<3-std::min(y,16-y)?0xffffffffu:0xff141414u):tone;
                }
            }
        }
        InvalidateRect(window,nullptr,FALSE);
    }
    void change(int i,double v){
        channels[i]=v;
        if(i==0&&(mode==HSVMode||mode==HLSMode))hue=v;
        color=convert(channels);
        pending[i]=false;put(i,v);refresh();
    }
    void read(int i,bool strict){
        if(!pending[i])return;
        float v;
        if(!get(i,v,strict,true))return;
        if(v<0||v>limit(i)){
            if(!strict)return;
            SetFocus(GetDlgItem(window,4200+i));SendDlgItemMessageW(window,4200+i,EM_SETSEL,0,-1);
            throw std::runtime_error("Enter a value from 0 through "+std::to_string(limit(i))+".");
        }
        change(i,v);
    }
    void command(int id,int event)override{
        int i=id-4200;
        if(updating||i<0||i>=3)return;
        if(event==EN_CHANGE)pending[i]=true;
        if(event==EN_KILLFOCUS)read(i,false);
    }
    void flush(){for(int i=0;i<3;i++)read(i,true);}
    void accept()override{flush();result=color;}
    void slide(int x){
        change(drag,std::round(limit(drag)*std::clamp((x-73)/256.,0.,1.)));
    }
    void input(UINT msg,int x,int y,WPARAM)override{
        if(msg==WM_CAPTURECHANGED){drag=-1;return;}
        if(drag>=0&&(msg==WM_MOUSEMOVE||msg==WM_LBUTTONUP)){
            slide(x);
            if(msg==WM_LBUTTONUP){drag=-1;ReleaseCapture();}
            return;
        }
        if(msg!=WM_LBUTTONDOWN)return;
        if(y>=124&&x>=320){close(x>=340);return;}
        flush();SetFocus(window);
        if(y>=124){
            for(int i=0;i<4;i++)if(x>=tabs[i]&&x<tabs[i]+38){model(Model(i));return;}
        }
        if(x>=73&&x<=329&&y>=40&&y<=104&&(y-40)%24<17){
            drag=(y-40)/24;SetCapture(window);slide(x);
        }
    }
};
