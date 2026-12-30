// Deep Texture Editor. Local preview math is kept separate from serialized
// texture parameters. Rendering a sample never normalizes the file record.
namespace sample {
inline double sat(double v){return std::isfinite(v)?std::clamp(v,0.,1.):0.;}
inline double frac(double x){return x-std::floor(x);}
inline double smooth(double u){return u*u*(3-2*u);}
inline double hash(int x,int y,int z){
    Id a=Id(x)*1597334677u+Id(y)*3812015801u+Id(z)*2798796415u;
    a=(a^(a>>16))*0x7feb352du;a=(a^(a>>15))*0x846ca68bu;
    return double(a^(a>>16))/4294967295.;
}
// Local cellular approximation. Keep the four closest feature points
// for the distance, difference and cell identity menu entries.
double cell(double x,double y,double z,int type,int dim){
    double d[4]{100,100,100,100},tag[4]{};
    int a=int(std::floor(x)),b=int(std::floor(y)),c=int(std::floor(z));
    int yr=dim>1?1:0,zr=dim>2?1:0,xr=dim>1?1:2;
    for(int i=a-xr;i<=a+xr;i++)for(int j=b-yr;j<=b+yr;j++)for(int k=c-zr;k<=c+zr;k++){
        double seed=hash(i,j,k);
        double dx=i+seed-x,dy=dim>1?j+hash(i+19,j,k)-y:0.,dz=dim>2?k+hash(i,j-13,k)-z:0.;
        double r=dx*dx+dy*dy+dz*dz;
        for(int n=0;n<4;n++)if(r<d[n]){std::swap(r,d[n]);std::swap(seed,tag[n]);}
    }
    if(type>=45)return tag[type-45];
    if(type<39){int n=(type-31)%4;return sat(type<35?std::sqrt(d[n]):d[n]);}
    int n=(type-39)/2;
    return sat(type%2?std::sqrt(d[n+1])-std::sqrt(d[n]):d[n+1]-d[n]);
}
inline double value(double x,double y,double z,int type){
    int i=int(std::floor(x)),j=int(std::floor(y)),k=int(std::floor(z));
    if(type==4)return hash(i,j,k);
    double u=x-i,v=y-j,w=z-k;
    if(type!=5){u=smooth(u);v=smooth(v);w=smooth(w);}
    auto line=[&](int b,int c){return std::lerp(hash(i,b,c),hash(i+1,b,c),u);};
    return std::lerp(std::lerp(line(j,k),line(j+1,k),v),std::lerp(line(j,k+1),line(j+1,k+1),v),w);
}
struct Field {
    Texture::Noise v;
    double ca,sa,cb,sb;
    explicit Field(Texture::Noise n):v(n){
        double a=n.xy*std::numbers::pi/180.,b=n.yz*std::numbers::pi/180.;
        ca=std::cos(a);sa=std::sin(a);cb=std::cos(b);sb=std::sin(b);
    }
    double operator()(double x,double y,double z)const{
        if(!v.type)return .5;
        double u=(ca*x+sa*(cb*y-sb*z))*std::clamp(double(v.x),-1.e5,1.e5)*.04;
        double q=v.dimension>1?(-sa*x+ca*(cb*y+sb*z))*std::clamp(double(v.y),-1.e5,1.e5)*.04:0;
        double r=v.dimension>2?(sb*y+cb*z)*std::clamp(double(v.z),-1.e5,1.e5)*.04:0;
        double sum=0,weights=0,weight=1;
        for(int i=0;i<v.octaves;i++){
            // Cloud projection can magnify very high-octave frequencies near the horizon.
            if(std::max({std::abs(u),std::abs(q),std::abs(r)})>1e8)break;
            double t=u+q+r,f;
            switch(v.type){
            case 1:case 19:f=.5+.5*std::sin(t*6.283185307);break;
            case 2:f=frac(t)<.5?0.:1.;break;
            case 3:f=std::abs(frac(t)*2-1);break;
            case 7:f=frac(t);break;
            case 23:{
                // Smooth spotted pattern with irregular contours.
                double a=std::sin(u*6.283185307),b=std::sin(q*6.283185307);
                f=sat(.5+.24*(a+b)+.44*(value(3*u,3*q,3*r,23)-.5));break;
            }
            case 11:f=(std::pow(frac(u)-.5,2)+std::pow(frac(q)-.5,2))<.08?1.:0.;break;
            case 14:f=std::min(frac(u),frac(q))<.1?1.:0.;break;
            case 17:case 18:f=.5+.5*std::sin(6.283185307*(u+value(u*.5,q,r,v.type)));break;
            case 25:case 49:f=frac(std::sqrt(u*u+q*q+r*r));break;
            default:
                f=v.type>=31&&v.type<=48?cell(u,q,r,v.type,v.dimension):value(u,q,r,v.type);
                if(v.type==10)f=std::abs(2*f-1);break;
            }
            if(i&&(v.mode==3||v.mode==10||v.mode==12))sum=std::max(sum/weights,f)*(weights+weight);
            else if(i&&(v.mode==6||v.mode==9))sum=std::min(sum/weights,f)*(weights+weight);
            else if(i&&v.mode==7)sum=sum/weights*f*(weights+weight);
            else if(i&&v.mode==8)sum=std::abs(sum/weights-f)*(weights+weight);
            else sum+=f*weight;
            weights+=weight;weight*=v.mode==4?.68:.5;
            double prior=u;u=2*u+11.19;q=2*q+4.52;r=2*r+9.7;
            if(v.mode==5||v.mode==9||v.mode==10){u=-q;q=2*prior;}
            if(v.mode==1||v.mode==2)u+=f*v.mode;
            if(v.mode==11||v.mode==12){u+=f;q+=f;}
        }
        return weights?sat(sum/weights):.5;
    }
};
struct TerrainSample {double slope,height;};
double curve(const Texture& t,int index,double x,const TerrainSample* land=nullptr){
    auto p=Texture::filter(index);
    double a=t.real(p+8),b=t.real(p+12),c=std::max(1,int(t.word(p+4))),f=x*a+b;
    switch(t.word(p)){
    case 1:return sat(std::round(f*c)/c);
    case 2:return frac(f);
    case 3:return sat(std::sin(a*x)+b);
    case 4:return sat(std::abs(f));
    case 5:return sat(std::pow(std::max(x,.000001),a)+b);
    case 6:return sat(std::exp(-std::pow(a*(x+b),2)));
    case 7:return sat(f);
    case 8:return land?sat(x*b+a*(land->height-land->slope)):x;
    case 9:return land?sat(x*(a*land->slope+b)):x;
    case 10:return land?sat(x*(a*land->height+b)):x;
    case 12:return smooth(sat(f));
    default:return x;
    }
}
struct Pixel {double level;Surface::Color color;};
Surface::Color ramp(const Texture& t,int index,double x){
    auto mode=t.word(Texture::filter(index)+16);
    if(mode==4)x=smooth(x);
    int k=Texture::palette(index);
    if(mode!=5){x*=2;if(x>1){k+=4;x-=1;}}
    Surface::Color out{};
    for(int c=0;c<3;c++)out[c]=float(std::lerp(double((t.word(k)>>(16-8*c))&255),
        double((t.word(k+4)>>(16-8*c))&255),sat(x))/255.);
    return out;
}
struct Shader{
    const Texture& t;
    Field noise[3],phase[3];
    explicit Shader(const Texture& src):t(src),
        noise{Field(t.read(0,false)),Field(t.read(1,false)),Field(t.read(2,false))},
        phase{Field(t.read(0,true)),Field(t.read(1,true)),Field(t.read(2,true))}{}
    double component(int i,double x,double y,double z,const TerrainSample* terrain=nullptr)const{
        // Phase matrices in a BR7 texture are normalized to 360 degrees.
        double units=terrain?1./(360.*.04):1.;
        double amplitude=terrain?std::clamp(t.real(Texture::part(i)+36)/360.,-2.,2.)*2.2:1.;
        double p=amplitude==0?0:(phase[i](x*units,y*units,z*units)-.5)*amplitude;
        return curve(t,i,noise[i](x+p,y-p,z+p),terrain);
    }
    Pixel get(int i,double x,double y,double z,const TerrainSample* terrain=nullptr)const{
        if(i>=0){double f=component(i,x,y,z,terrain);return {f,ramp(t,i,f)};}
        double f=component(0,x,y,z,terrain);
        int palette=0;
        for(int j=1;j<t.count();j++){
            double q=component(j,x,y,z,terrain);
            switch(t.word(508+4*j)){
            case 3:f*=q;break;
            case 4:if(q>f){f=q;palette=j;}break;
            case 5:if(q<f){f=q;palette=j;}break;
            case 6:f=sat(f+q);break;
            case 7:f=sat(f-q);break;
            case 18:f=std::abs(f-q);break;
            default:f=(f+q)*.5;
            }
        }
        f=curve(t,-1,f,terrain);
        return {f,ramp(t,t.word(564)?-1:palette,f)};
    }
};
}
