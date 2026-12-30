// Shared scalar C++ / OpenCL C lighting for the navigator and preview.
// Packed arrays contain four floats per entry. Everything is in world space
// except for the dual basis used for the shape of the beam and its shadows.
LIGHT_PROGRAM(

static inline F v3(float a,float b,float c){F r={a,b,c,0};return r;}
static inline F minus3(F a,F b){return v3(a.x-b.x,a.y-b.y,a.z-b.z);}
static inline F plus3(F a,F b){return v3(a.x+b.x,a.y+b.y,a.z+b.z);}
static inline F mul3(F a,float f){return v3(a.x*f,a.y*f,a.z*f);}
static inline float dp(F a,F b){return a.x*b.x+a.y*b.y+a.z*b.z;}
static inline float len3(F a){return sqrt(fmax(1e-12f,dp(a,a)));}
static inline F unit3(F a){return mul3(a,1.f/len3(a));}
static inline float sat1(float x){return fmax(0.f,fmin(1.f,x));}
static inline F localVector(F p,GLOBAL const F* a){return v3(dp(p,a[0]),dp(p,a[1]),dp(p,a[2]));}
)
#include "terrain.inl"
LIGHT_PROGRAM(
// Primary rays are parameterized by camera depth, as in the triangle pass.
// A dual basis maps the ray onto a unit sphere and the inverse transpose
// maps the surface normal back to world space, including nonuniform scales.
// Snell refraction is evaluated in world space. The second intersection
// uses the same transformed unit sphere as the primary ray.
static inline F throughSurface(F i,F n,float ratio){
    float cosine=-dp(n,i);
    float q=1.f-ratio*ratio*(1.f-cosine*cosine);
    if(q<=0.f)return v3(0,0,0);
    return unit3(plus3(mul3(i,ratio),mul3(n,ratio*cosine-sqrt(q))));
}
static inline void tracePrimary(int x,int y,GLOBAL const F* camera,GLOBAL const F* shapes,int count,GLOBAL F* result,
                                GLOBAL const F* fields,int terrainCount,GLOBAL const Height16* heights){
    F offset=plus3(mul3(camera[1],(float)x),mul3(camera[2],(float)y));
    F origin=camera[0].w>0?plus3(camera[0],offset):camera[0];
    F ray=camera[0].w>0?camera[3]:plus3(camera[3],offset);
    F normal=v3(0,0,0),tex=v3(0,0,0);
    normal.w=1.e30f;
    for(int i=0;i<count;i++){
        GLOBAL const F* a=shapes+4*i;
        if(a[0].w!=1.f)continue;
        F start=localVector(minus3(origin,a[0]),a+1),dir=localVector(ray,a+1);
        float lenSq=dp(dir,dir);
        if(!(lenSq>1.e-25f))continue;
        float t=-dp(start,dir)/lenSq;
        F closest=plus3(start,mul3(dir,t));
        float h=1.f-dp(closest,closest);
        if(!(h>=0.f))continue;
        float span=sqrt(h/lenSq),depth=t-span;
        if(depth<=.001f)depth=t+span;
        if(!(depth>.001f&&depth<normal.w))continue;
        tex=plus3(closest,mul3(dir,depth-t));tex.w=a[2].w;
        normal=unit3(plus3(plus3(mul3(a[1],tex.x),mul3(a[2],tex.y)),mul3(a[3],tex.z)));
        if(dp(normal,ray)>0)normal=mul3(normal,-1.f);
        normal.w=depth;
    }
    result[0]=normal;result[1]=tex;
    traceFields(origin,ray,fields,terrainCount,heights,result);
}
static inline float hitShadow(F pos,F delta,GLOBAL const F* b,float soft){
    F s=localVector(minus3(pos,b[0]),b+1),d=localVector(delta,b+1);
    if(b[0].w==1.f){
        float t=-dp(s,d)/fmax(1e-12f,dp(d,d));
        if(t<=0.f||t>=1.f)return 0;
        float distance=len3(plus3(s,mul3(d,t)));
        return sat1(.5f+(1.f-distance)/fmax(.0001f,soft*t*2.f));
    }
    float nearT=.0001f,farT=.9999f;
    float a[3]={s.x,s.y,s.z},r[3]={d.x,d.y,d.z};
    for(int j=0;j<3;j++){
        if(fabs(r[j])<1e-8f){if(fabs(a[j])>.5f)return 0;continue;}
        float t=(-.5f-a[j])/r[j],u=(.5f-a[j])/r[j];
        nearT=fmax(nearT,fmin(t,u));farT=fmin(farT,fmax(t,u));
    }
    return nearT<farT?1.f:0.f;
}
static inline unsigned illuminate(GLOBAL const F* p,GLOBAL const F* lights,int n,GLOBAL const F* blocks,int m,unsigned rgb,
                                   GLOBAL const F* fields,int terrainCount,GLOBAL const Height16* heights,GLOBAL const F* daylight){
    if(p[0].w==0.f)return rgb;
    F pos=p[0],normal=p[1],eye=p[2],base=p[3];
    F sum=v3((float)((rgb>>16)&255),(float)((rgb>>8)&255),(float)(rgb&255));
    // Positive base.w identifies a terrain surface. The CPU evaluates
    // procedural albedo, then the same light and shadow pass runs on all hits.
    if(terrainCount>0&&daylight[1].w>=0.f){
        F sun=daylight[0],lamp=daylight[1],fill=daylight[2];
        float nl=fmax(0.f,dp(normal,sun)),occ=0.f;
        if(sun.w>0&&nl>0){
            occ=fieldShadow(pos,sun,1.e25f,fields,terrainCount,heights);
            if(base.w>0)for(int k=0;k<m;k++){
                GLOBAL const F* b=blocks+4*k;
                float distance=len3(minus3(b[0],pos))*3.f+1.f;
                occ+=(1.f-occ)*hitShadow(pos,mul3(sun,distance),b,0.f)*b[1].w;
            }
        }
        float visibility=1.f-sat1(occ*sun.w);
        if(base.w>0){
            float direct=nl*normal.w*lamp.w*visibility;
            float shine=nl>0?pow(sat1(dp(normal,unit3(plus3(sun,eye)))),48.f)*eye.w*fill.w*visibility:0.f;
            sum.x=255.f*(base.x*(fill.x+direct*lamp.x)+shine*lamp.x);
            sum.y=255.f*(base.y*(fill.y+direct*lamp.y)+shine*lamp.y);
            sum.z=255.f*(base.z*(fill.z+direct*lamp.z)+shine*lamp.z);
        }else sum=mul3(sum,visibility);
    }
    for(int i=0;i<n;i++){
        GLOBAL const F* a=lights+8*i;
        F delta=minus3(a[0],pos);
        float distance=len3(delta),mode=a[0].w,beam=1;
        F dir=mul3(delta,1.f/distance);
        if(mode>0){
            F q=localVector(delta,a+1);
            float h=q.y;
            if(h<=0)continue;
            float edge=(mode==2||mode==4)?fmax(fabs(q.x),fabs(q.z)):sqrt(q.x*q.x+q.z*q.z);
            if(mode<=2)edge/=fmax(.0001f,h*.5f);
            else{
                dir=unit3(a[2]);distance=h/len3(a[2]);delta=mul3(dir,distance);
            }
            if(edge>=1)continue;
            beam=sat1((1.f-edge)*36.f);
        }
        float cosine=dp(normal,dir);
        if(cosine<=0)continue;
        F lamp=a[4],power=a[5],shadow=a[6],ambient=a[7];
        float attenuation=1.f;
        if(power.z==1)attenuation=1.f/fmax(.05f,distance);
        if(power.z==2)attenuation=1.f/fmax(.05f,distance*distance);
        if(power.z==3)attenuation=sat1(1.f-distance/fmax(.0001f,power.w));
        if(attenuation<=0)continue;
        float blocked=0;
        if(shadow.x>0)for(int k=0;k<m;k++){
            GLOBAL const F* b=blocks+4*k;
            if(p[0].w==b[2].w)continue;
            float occ=hitShadow(pos,delta,b,shadow.y)*b[1].w;
            blocked=1.f-(1.f-blocked)*(1.f-occ);
            if(blocked>.9999f)break;
        }
        if(shadow.x>0&&terrainCount>0&&blocked<1.f)
            blocked+=(1.f-blocked)*fieldShadow(pos,delta,.99999f,fields,terrainCount,heights);
        float occlusion=blocked*shadow.x;
        float shine=pow(sat1(dp(normal,unit3(plus3(dir,eye)))),48.f)*power.y*eye.w;
        float diffuse=cosine*power.x*normal.w;
        F color=plus3(mul3(lamp,1.f-occlusion),mul3(ambient,occlusion*shadow.z));
        float energy=beam*attenuation*255.f;
        sum.x+=energy*color.x*(diffuse*base.x+shine);
        sum.y+=energy*color.y*(diffuse*base.y+shine);
        sum.z+=energy*color.z*(diffuse*base.z+shine);
    }
    return 0xff000000u|((unsigned)(255.f*sat1(sum.x/255.f))<<16)|((unsigned)(255.f*sat1(sum.y/255.f))<<8)|(unsigned)(255.f*sat1(sum.z/255.f));
}
)
