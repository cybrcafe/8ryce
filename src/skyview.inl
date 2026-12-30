// Shared world-space daylight model for the navigator and Sky Lab.
// This estimates viewport illumination. All BR7 parameters remain in Bryce units.
#include "sample.inl"
struct Daylight {
    using Color=Sky::RGBValue;
    V3 sun{};
    double f[Sky::Count]{};
    Color lamp,ambient,dome;
    Color haze,fog;
    Id zenith,horizon;
    double diffuse,specular,shadow,day;
    bool active[2];
    double wind[2]{};
    sample::Shader layers[2];
    static Id rgb(Color c){
        Id v=255;for(float x:c)v=(v<<8)|Id(sample::sat(x)*255+.5);
        return v;
    }
    static void mix(Id& a,Id b,double v){blend(a,b,int(sample::sat(v)*255.));}
    explicit Daylight(const Sky& s):lamp(s.color(Sky::Day)),ambient(s.color(Sky::Ambient)),dome(s.color(Sky::Dome)),
        haze(s.color(Sky::Haze)),fog(s.color(Sky::Fog)),
        active{s.on(Sky::Stratus),s.on(Sky::Cumulus)},layers{sample::Shader(s.layers[0]),sample::Shader(s.layers[1])}{
        wind[0]=s.wind(0);wind[1]=s.wind(1);
        for(int i=0;i<Sky::Count;i++)f[i]=s.value(Sky::Field(i))*.01;
        double a=s.value(Sky::Azimuth)*pi/180.,b=s.value(Sky::Altitude)*pi/180.;
        sun={std::sin(a)*std::cos(b),std::sin(b),std::cos(a)*std::cos(b)};
        day=sample::sat(.32+sun.y*1.35);
        diffuse=s.on(Sky::SunLight)?std::clamp(f[Sky::Diffuse],0.,10.):0;
        specular=s.on(Sky::SunLight)?std::clamp(f[Sky::Specular],0.,10.):0;
        shadow=s.on(Sky::CastShadow)&&diffuse>0?sample::sat(f[Sky::Shadows]):0;
        if(!s.on(Sky::Mist))f[Sky::HazeDensity]=0;
        if(!s.on(Sky::GroundFog))f[Sky::FogDensity]=0;
        zenith=0xff090e26;horizon=0xffa3472b;
        mix(zenith,active[0]||active[1]?0xff4a50ae:0xff0e18a4,day);mix(horizon,0xff627fdc,day);
    }
    static void encodeTexture(preview::F* a,const sample::Shader& layer,double unitsPerCycle){
        using F=preview::F;
        const auto& t=layer.t;
        auto filter=[&](F* dest,int j){
            int k=Texture::filter(j),r=Texture::palette(j);
            dest[0]={float(t.word(k)&65535u),float(t.word(k+4)),t.real(k+8),t.real(k+12)};
            dest[1]={float(t.word(r)&0xffffffu),float(t.word(r+4)&0xffffffu),
                     float(t.word(r+8)&0xffffffu),float(t.word(k+16))};
        };
        auto field=[](F* dest,const sample::Field& n,double units){
            const auto& v=n.v;
            auto scale=[&](float f){return std::clamp(double(f),-1.e5,1.e5)*units;};
            double x=scale(v.x),y=v.dimension>1?scale(v.y):0.,z=v.dimension>2?scale(v.z):0.;
            dest[0]={float(v.type),float(v.mode),float(v.octaves),float(v.dimension)};
            dest[1]={float(n.ca*x),float(n.sa*n.cb*x),float(-n.sa*n.sb*x),0};
            dest[2]={float(-n.sa*y),float(n.ca*n.cb*y),float(n.ca*n.sb*y),0};
            dest[3]={0,float(n.sb*z),float(n.cb*z),0};
        };
        filter(a+2,-1);
        for(int j=0;j<t.count();j++){
            auto b=a+4+12*j;
            field(b,layer.noise[j],unitsPerCycle);field(b+4,layer.phase[j],1./360.);
            filter(b+8,j);
            b[10]={float(t.word(508+4*j)&65535u),std::clamp(t.real(Texture::part(j)+36)/360.f,-2.f,2.f),0,0};
        }
    }
    // Transfer scalar controls and texture descriptors, never a raster sky.
    void bind(preview::Packets& p,V3 across,V3 down,V3 forward,V3 eye,bool ortho,int width,double cx,double cy,const CloudState& clouds,bool interactive)const{
        using F=preview::F;
        auto vector=[](V3 v,double w){return F{float(v.x),float(v.y),float(v.z),float(w)};};
        auto color=[](Color c,double w){return F{c[0],c[1],c[2],float(w)};};
        auto swatch=[](Id c,double w){return F{float((c>>16)&255)/255.f,float((c>>8)&255)/255.f,float(c&255)/255.f,float(w)};};
        auto& s=p.sky;
        s.assign(93,F{});
        s[0]=vector(across,width);s[1]=vector(down,cx);s[2]=vector(forward,cy);
        s[3]=vector(sun,f[Sky::Glow]);s[4]=color(lamp,f[Sky::Disk]);s[5]=color(dome,day*diffuse);
        // A long path through the lower atmosphere warms low-angle sunlight.
        double warm=sample::smooth(sample::sat((.49-sun.y)*3.7))*sample::sat(5*f[Sky::HazeDensity])
                   *sample::sat(1.+sun.y*6.);
        s[6]=swatch(zenith,warm);s[7]=swatch(horizon,clouds.seconds);
        s[8]=color(fog,f[Sky::FogDensity]);s[9]=color(haze,f[Sky::HazeDensity]);
        s[10]={float(.045+.55*sample::sat(f[Sky::HazeThickness])),float(.2*f[Sky::HazeBase]),
               float(5.*std::pow(sample::sat(f[Sky::FogThickness]),2)),float(f[Sky::FogBase])};
        s[11]=vector(eye,ortho?1.:0.);
        for(int l=0;l<2;l++){
            // Spare record after the first texture component. x/z wind,
            // ray samples (zero selects sheets), and a reserved field.
            const double angle=clouds.overrideWind?clouds.direction[l]:wind[l];
            s[12+40*l+15]={float(std::cos(angle)),float(std::sin(angle)),clouds.volume?(interactive?6.f:10.f):0.f,0};
            if(!active[l])continue;
            const auto& layer=layers[l];const auto& t=layer.t;
            int i=l?Sky::LowCover:Sky::HighCover;
            auto a=s.data()+12+40*l;
            a[0]={float(f[i]),float(f[i+1]),float(f[i+2]),float(f[i+3])};
            a[1]={float(t.count()),t.word(564)?1.f:0.f,float(sample::sat(f[i+5])),float(sample::sat(f[i+4]))};
            encodeTexture(a,layer,.04);
        }
    }
    Id glint(Id color)const{
        Color c{};
        for(int k=0;k<3;k++)c[k]=lamp[k]*float((color>>(16-8*k))&255)/255.f;
        return rgb(c);
    }
    Id shade(Id base,double indirect,double sunlight,double upward)const{
        Color c{};
        for(int k=0;k<3;k++){
            double albedo=((base>>(16-8*k))&255)/255.;
            double fill=indirect*(.38+ambient[k]+.65*dome[k]*std::max(0.,upward));
            c[k]=float(albedo*(fill+sunlight*diffuse*lamp[k]));
        }
        return rgb(c);
    }
};
