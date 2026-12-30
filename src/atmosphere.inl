// Sky Lab. Shared C++ and OpenCL C code. All color values here are in
// display RGB, 0..1. The same world ray always sees the same cloud field,
// including rays that reach the sky through glass or reflect off water.
LIGHT_PROGRAM(
static inline float skyLerp(float a,float b,float t){return a+(b-a)*t;}
static inline float skyFrac(float v){return v-floor(v);}
static inline float skySmooth(float x){return x*x*(3.f-2.f*x);}
static inline F skyMix(F a,F b,float t){return plus3(a,mul3(minus3(b,a),sat1(t)));}
static inline F skyTint(F a,F b){return v3(a.x*b.x,a.y*b.y,a.z*b.z);}
static inline F skyClamp(F a){return v3(sat1(a.x),sat1(a.y),sat1(a.z));}
static inline F skyRGB(unsigned c){return mul3(v3((float)((c>>16)&255),(float)((c>>8)&255),(float)(c&255)),1.f/255.f);}
static inline unsigned skyPack(F c){
    c=skyClamp(c);
    return 0xff000000u|((unsigned)(255.f*c.x+.5f)<<16)|((unsigned)(255.f*c.y+.5f)<<8)|(unsigned)(255.f*c.z+.5f);
}
static inline float skyHash(int x,int y,int z){
    unsigned a=(unsigned)x*1597334677u+(unsigned)y*3812015801u+(unsigned)z*2798796415u;
    a=(a^(a>>16))*0x7feb352du;a=(a^(a>>15))*0x846ca68bu;
    return (float)(a^(a>>16))*(1.f/4294967296.f);
}
static inline float skyPlane(int i,int j,int k,float u,float v){
    float a=skyLerp(skyHash(i,j,k),skyHash(i+1,j,k),u);
    float b=skyLerp(skyHash(i,j+1,k),skyHash(i+1,j+1,k),u);
    return skyLerp(a,b,v);
}
static inline float skyNoise(float x,float y,float z,int type){
    int i=(int)floor(x),j=(int)floor(y),k=(int)floor(z);
    if(type==4)return skyHash(i,j,k);
    float u=x-i,v=y-j,w=z-k;
    if(type!=5){u=skySmooth(u);v=skySmooth(v);w=skySmooth(w);}
    float s=skyPlane(i,j,k,u,v);
    return w==0.f?s:skyLerp(s,skyPlane(i,j,k+1,u,v),w);
}
static inline float skyCell(float x,float y,float z,int type,int dim){
    float d[4]={100,100,100,100},tag[4]={0,0,0,0};
    int a=(int)floor(x),b=(int)floor(y),c=(int)floor(z);
    int yr=dim>1?1:0,zr=dim>2?1:0,xr=dim>1?1:2;
    for(int i=a-xr;i<=a+xr;i++)for(int j=b-yr;j<=b+yr;j++)for(int k=c-zr;k<=c+zr;k++){
        float seed=skyHash(i,j,k);
        float dx=i+seed-x,dy=dim>1?j+skyHash(i+19,j,k)-y:0.f,dz=dim>2?k+skyHash(i,j-13,k)-z:0.f;
        float r=dx*dx+dy*dy+dz*dz;
        for(int n=0;n<4;n++)if(r<d[n]){
            float old=d[n],key=tag[n];d[n]=r;tag[n]=seed;r=old;seed=key;
        }
    }
    if(type>=45)return tag[type-45];
    if(type<39){int n=(type-31)%4;return sat1(type<35?sqrt(d[n]):d[n]);}
    int n=(type-39)/2;
    return sat1(type%2?sqrt(d[n+1])-sqrt(d[n]):d[n+1]-d[n]);
}
)
LIGHT_PROGRAM(
static inline float skyField(GLOBAL const F* field,F p,float turbulence){
    F desc=field[0];
    int type=(int)desc.x,mode=(int)desc.y;
    if(!type)return .5f;
    float u=dp(p,field[1]),q=dp(p,field[2]),r=dp(p,field[3]);
    float sum=0.f,weights=0.f,weight=1.f;
    for(int i=0;i<(int)desc.z;i++){
        if(fmax(fabs(u),fmax(fabs(q),fabs(r)))>1.e8f)break;
        float t=u+q+r,f,turn=6.283185307f;
        switch(type){
        case 1:case 19:f=.5f+.5f*sin(t*turn);break;
        case 2:f=skyFrac(t)<.5f?0.f:1.f;break;
        case 3:f=fabs(skyFrac(t)*2.f-1.f);break;
        case 7:f=skyFrac(t);break;
        case 23:f=sat1(.5f+.24f*(sin(u*turn)+sin(q*turn))+.44f*(skyNoise(3*u,3*q,3*r,23)-.5f));break;
        case 11:{float x=skyFrac(u)-.5f,y=skyFrac(q)-.5f;f=(x*x+y*y)<.08f?1.f:0.f;break;}
        case 14:f=fmin(skyFrac(u),skyFrac(q))<.1f?1.f:0.f;break;
        case 17:case 18:f=.5f+.5f*sin(turn*(u+skyNoise(u*.5f,q,r,type)));break;
        case 25:case 49:f=skyFrac(sqrt(u*u+q*q+r*r));break;
        default:
            f=type>=31&&type<=48?skyCell(u,q,r,type,(int)desc.w):skyNoise(u,q,r,type);
            if(type==10)f=fabs(2*f-1.f);
        }
        if(i&&(mode==3||mode==10||mode==12))sum=fmax(sum/weights,f)*(weights+weight);
        else if(i&&(mode==6||mode==9))sum=fmin(sum/weights,f)*(weights+weight);
        else if(i&&mode==7)sum=sum/weights*f*(weights+weight);
        else if(i&&mode==8)sum=fabs(sum/weights-f)*(weights+weight);
        else sum+=f*weight;
        weights+=weight;weight*=(mode==4?.68f:.5f)*(.5f+turbulence);
        float prior=u;u=2*u+11.19f;q=2*q+4.52f;r=2*r+9.7f;
        if(mode==5||mode==9||mode==10){u=-q;q=2*prior;}
        if(mode==1||mode==2)u+=f*mode;
        if(mode==11||mode==12){u+=f;q+=f;}
    }
    return weights>0.f?sat1(sum/weights):.5f;
}
static inline float skyCurve(F curve,float x){
    float a=curve.z,b=curve.w,c=fmax(1.f,curve.y),f=a*x+b;
    switch((int)curve.x){
    case 1:return sat1(round(f*c)/c);
    case 2:return skyFrac(f);
    case 3:return sat1(sin(a*x)+b);
    case 4:return sat1(fabs(f));
    case 5:return sat1(pow(fmax(x,.000001f),a)+b);
    case 6:{float t=a*(x+b);return sat1(exp(-t*t));}
    case 7:return sat1(f);
    case 12:return skySmooth(sat1(f));
    default:return x;
    }
}
static inline F skyCloud(GLOBAL const F* layer,F p){
    F meta=layer[1];
    float density=.5f;
    int key=0;
    for(int j=0;j<(int)meta.x;j++){
        GLOBAL const F* part=layer+4+12*j;
        float shift=part[10].y==0.f?0.f:(skyField(part+4,p,meta.z)-.5f)*part[10].y;
        F point=plus3(p,v3(shift,-shift,shift));
        float q=skyCurve(part[8],skyField(part,point,meta.z));
        if(!j){density=q;continue;}
        switch((int)part[10].x){
        case 3:density*=q;break;
        case 4:if(q>density){density=q;key=j;}break;
        case 5:if(q<density){density=q;key=j;}break;
        case 6:density=sat1(density+q);break;
        case 7:density=sat1(density-q);break;
        case 18:density=fabs(density-q);break;
        default:density=(density+q)*.5f;
        }
    }
    density=skyCurve(layer[2],density);
    F colors=meta.y>0.f?layer[3]:layer[4+12*key+9];
    float t=colors.w==4.f?skySmooth(density):density;
    if(colors.w!=5.f)t*=2.f;
    F tint=t>1.f?skyMix(skyRGB((unsigned)colors.y),skyRGB((unsigned)colors.z),t-1.f)
                :skyMix(skyRGB((unsigned)colors.x),skyRGB((unsigned)colors.y),t);
    tint.w=density;
    return tint;
}
)

#include "volume.inl"
LIGHT_PROGRAM(
static inline F skyAttenuate(GLOBAL const F* s,F origin,F ray,float depth,F c){
    int outside=depth>=1.e29f;
    F fog=s[8],haze=s[9],width=s[10];
    float h=ray.y;
    float density=haze.w*exp(-fabs(h-width.y)/width.x);
    if(density>0.f){
        float column=outside?(4.2f+4.2f*exp(-fabs(h)*49.f))/(.00065f+fabs(h)):depth;
        float optical=density*column*.014f;
        F absorb=skyMix(v3(1.55f,2.65f,5.2f),v3(2.6f,1.25f,.78f),s[6].w);
        c.x=skyLerp(haze.x,c.x,exp(-optical*absorb.x));
        c.y=skyLerp(haze.y,c.y,exp(-optical*absorb.y));
        c.z=skyLerp(haze.z,c.z,exp(-optical*absorb.z));
    }
    // Intersect the actual ray segment with the fog bank. A foreground
    // surface above the top of the bank must stay clear at any distance.
    if(fog.w>0.f&&width.z>0.f){
        float originY=origin.y,bottom=width.w,top=bottom+width.z;
        float covered=0.f;
        if(fabs(h)>.000001f){
            float a=(bottom-originY)/h,b=(top-originY)/h;
            covered=fmax(0.f,fmin(depth,fmax(a,b))-fmax(0.f,fmin(a,b)));
        }else if(originY>=bottom&&originY<=top)covered=depth;
        c=skyMix(c,fog,covered*fog.w*.915f);
    }
    return c;
}
)
#include "medium.inl"
// Header layout is paired with Daylight::bind in skyview.inl.
// 0..2 camera basis and band origin, 3..5 sun and dome, 6..7 gradient,
// 8..10 fog and haze, 11 eye and orthographic flag. Each cloud layer has a 4-record header and up to
// three 12-record Deep Texture Editor components.
LIGHT_PROGRAM(
static inline F skyBackground(GLOBAL const F* s,F ray,F origin){
    float h=ray.y;
    F sun=s[3],lamp=s[4],dome=s[5];
    float towards=sat1(.5f+.5f*dp(ray,sun));
    float warm=s[6].w;
    F sky=skyMix(s[7],s[6],1.f-exp(-fmax(0.f,h)*9.f));
    if(h<0.f)return sky;
    float radius=sqrt(fmax(0.f,2.f-2.f*dp(sun,ray)));
    float disk=lamp.w*sat1((.03f-radius)*150.f);
    F sunset=skyMix(v3(.98f,.91f,.80f),v3(1.f,.77f,.66f),sat1(3.f*towards));
    sky=skyMix(sky,sunset,warm);
    sky=skyMix(sky,lamp,sun.w*exp(-radius*9.f)+disk);
    if(s[27].z==0.f)for(int l=0;l<2;l++){
        GLOBAL const F* layer=s+12+40*l;
        F controls=layer[0];
        if(layer[1].x<1.f||controls.x<=0.f)continue;
        // Project a ray from its true origin onto the cloud deck. A
        // curved horizon bounds the footprint at grazing incidence.
        float freq=.04f+controls.z;
        float drift=.006f*freq;
        float height=fmax(.001f,(.31f+controls.y)*82.f-origin.y);
        float scale=fmin(60.f,drift*height/sqrt(.009f+h*h));
        F point=cloudPoint(layer,origin,s[7].w);
        point=plus3(point,mul3(ray,scale/fmax(.00001f,drift)));
        F cloud=cloudTexture(layer,point,l,s[7].w);
        float opacity=cloudCover(layer,cloud.w,h)*sat1(17*h);
        sky=skyMix(sky,cloudLight(s,cloud),opacity*.93f);
    }
    // Scattering warms the lower rim of the sky well before the sun sets.
    float low=sat1(1.f-h*3.65f);
    sky=skyMix(sky,v3(1.f,.84f,.71f),warm*low*.31f);
    sky.x+=warm*.095f*low;sky.y+=warm*.048f*low;sky.z+=warm*.017f*low;
    return sky;
}
static inline unsigned skyResolve(unsigned base,GLOBAL const F* s,F ray,float depth,F origin){
    int outside=depth>=1.e29f;
    F c=outside?skyBackground(s,ray,origin):skyRGB(base);
    if(s[27].z>0.f)c=cloudVolume(s,origin,ray,depth,c);
    // The background and the foreground material have different haze paths.
    if(s[92].x>0.f)c=traceMedia(s,origin,ray,depth,c);
    else c=skyAttenuate(s,origin,ray,depth,c);
    return skyPack(c);
}
static inline unsigned skyPrimary(unsigned base,GLOBAL const F* s,float depth,unsigned i){
    unsigned width=(unsigned)s[0].w;
    float x=(float)(i%width)-s[1].w,y=(float)(i/width)-s[2].w;
    F offset=plus3(mul3(s[0],x),mul3(s[1],y));
    int ortho=s[11].w!=0.f;
    F ray=ortho?s[2]:plus3(s[2],offset);
    float lengthRay=len3(ray);
    return skyResolve(base,s,mul3(ray,1.f/lengthRay),depth*lengthRay,ortho?plus3(s[11],offset):s[11]);
}
)
