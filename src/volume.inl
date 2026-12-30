// Height-bounded cloud volumes. Shared scalar OpenCL C / C++.
// Wind is measured in the ground plane. Advect the entire density field,
// including its fine structure, so camera changes and secondary rays see
// a single continuous sky. No per-frame resampling of random seeds.
LIGHT_PROGRAM(
static inline F cloudPoint(GLOBAL const F* layer,F world,float time){
    F wind=layer[15];
    float distance=time*layer[1].w*16.f;
    return v3(world.x-wind.x*distance,world.y,world.z-wind.y*distance);
}
static inline F cloudTexture(GLOBAL const F* layer,F p,int l,float time){
    float freq=.006f*(.04f+layer[0].z);
    float x=p.x*freq,z=p.z*freq;
    float evolve=time*layer[1].w*layer[1].z;
    float shear=layer[1].z*.094f*(skyNoise(x*8.f,z*8.f,1.7f+l+evolve*.18f,26)-.5f);
    return skyCloud(layer,v3(x+shear,z-shear,.063f+l*.48f+evolve*.025f));
}
static inline float cloudCover(GLOBAL const F* layer,float level,float height){
    F p=layer[0];
    float f=(level-.5f)*p.w*1.6f+2.f*p.x+.09f+sat1(height*4.f)*.09f;
    return sat1(f)*sat1(p.x*10.f);
}
static inline F cloudLight(GLOBAL const F* s,F tint){
    F lamp=s[4],dome=s[5];
    F light=plus3(plus3(v3(.25f,.25f,.25f),mul3(dome,.17f)),mul3(lamp,.68f*dome.w));
    F color=skyClamp(skyTint(skyTint(skyMix(v3(1,1,1),tint,.34f),light),v3(1.12f,.99f,.92f)));
    F dusk=skyMix(v3(.986f,.886f,.79f),v3(.72f,.59f,.64f),skySmooth(sat1(2.55f*(tint.w-.45f))));
    dusk=skyTint(dusk,skyMix(v3(1,1,1),skyTint(lamp,tint),.055f));
    return skyMix(color,dusk,s[6].w);
}
static inline float volumeNoise(F p,float evolve){
    float a=skyNoise(p.x,p.y,p.z,26);
    float b=skyNoise(p.x*2.17f+3.f,p.y*2.17f+evolve,p.z*2.17f+7.f,26);
    float c=skyNoise(p.x*4.31f+9.f,p.y*4.31f+5.f,p.z*4.31f-evolve,26);
    return a*.57f+b*.29f+c*.14f;
}
static inline float volumeDensity(float cover,float y,F p,float turb,float evolve){
    if(y<=0.f||y>=1.f||cover<=.001f)return 0.f;
    // A flat cloud base and softer billowing top. Erode thin regions first.
    float edge=skySmooth(sat1(y*6.f))*skySmooth(sat1((1.f-y)*2.7f));
    float structure=(volumeNoise(p,evolve)-.5f)*(.55f+1.35f*turb);
    return sat1(cover*1.24f+structure-(1.f-edge)*.82f)*edge*sat1(cover*5.f);
}
typedef struct {float entry,exitT,base,thickness;int index;} CloudSpan;
static inline CloudSpan cloudSpan(GLOBAL const F* layer,int index,F ray,F origin,float depth){
    float mid=(.31f+layer[0].y)*82.f;
    float size=(index?8.f:2.3f)*(.68f+.32f*fmin(3.f,layer[0].w));
    CloudSpan span={1.e30f,0.f,mid-size*.5f,size,index};
    if(layer[1].x<1.f||layer[0].x<=0.f)return span;
    float endT=fmin(depth,1450.f);
    if(fabs(ray.y)<1.e-6f){
        if(origin.y>span.base&&origin.y<span.base+size){span.entry=0.f;span.exitT=endT;}
        return span;
    }
    float lo=(span.base-origin.y)/ray.y,hi=(span.base+size-origin.y)/ray.y;
    float a=fmax(0.f,fmin(lo,hi)),b=fmin(endT,fmax(lo,hi));
    if(b>a){span.entry=a;span.exitT=b;}
    return span;
}
)
LIGHT_PROGRAM(
// March from the eye to the nearer of the volume boundary and opaque hit.
// Integrate transmittance and incident sunlight in front-to-back order.
// Two light samples in the sun direction estimate self-shadowing.
static inline F cloudMarch(GLOBAL const F* s,F origin,F ray,CloudSpan span,float entry,float exitT,int quality){
    F outColor=v3(0,0,0);
    if(exitT<=entry)return outColor;
    int l=span.index;
    GLOBAL const F* layer=s+12+40*l;
    F meta=layer[1],sun=s[3];
    float time=s[7].w,evolve=time*meta.w*meta.z*.23f;
    float inv=1.f/span.thickness;
    float freq=(.026f+.083f*layer[0].z)*(l?1.4f:1.f);
    float angle=sat1(dp(ray,sun)),silver=angle*angle;silver*=silver;silver*=silver;
    float scale=.04f+1.12f*fabs(ray.y);
    int steps=l?quality+4:quality;
    float stepT=(exitT-entry)/steps;
    float extinction=stepT*inv*scale*(l?1.68f:1.35f);
    float transmission=1.f;
    F windOrigin=cloudPoint(layer,origin,time);
    for(int k=0;k<steps;k++){
        float t=entry+(k+.5f)*stepT;
        F point=plus3(windOrigin,mul3(ray,t));
        float y=(point.y-span.base)*inv;
        F cloud=cloudTexture(layer,point,l,time);
        float cover=cloudCover(layer,cloud.w,fabs(ray.y));
        if(cover<.001f)continue;
        F p=v3(point.x*freq,y*1.55f+4.f*l,point.z*freq);
        float density=volumeDensity(cover,y,p,meta.z,evolve);
        if(density<=.001f)continue;
        F lightStep=v3(sun.x*freq*span.thickness,sun.y*1.55f,sun.z*freq*span.thickness);
        float nearD=volumeDensity(cover,y+.23f*sun.y,plus3(p,mul3(lightStep,.23f)),meta.z,evolve);
        float farD=volumeDensity(cover,y+.64f*sun.y,plus3(p,mul3(lightStep,.64f)),meta.z,evolve);
        float lit=exp(-(.92f*nearD+.65f*farD)/(.42f+fabs(sun.y)));
        float strength=(.19f+.3f*l)*(1.f-.48f*s[6].w);
        float shade=1.f+strength*(lit-.42f+.21f*s[6].w)+silver*.13f*lit;
        F scatter=skyClamp(mul3(cloudLight(s,cloud),shade));
        float alpha=1.f-exp(-density*extinction);
        outColor=plus3(outColor,mul3(scatter,transmission*alpha));
        transmission*=1.f-alpha;
        if(transmission<.004f)break;
    }
    float fade=skySmooth(sat1((1450.f-entry)/920.f));
    outColor=mul3(outColor,fade);outColor.w=(1.f-transmission)*fade;
    return outColor;
}
static inline F cloudOver(F front,F back){
    return plus3(front,mul3(back,1.f-front.w));
}
static inline F cloudVolume(GLOBAL const F* s,F origin,F ray,float depth,F behind){
    CloudSpan a=cloudSpan(s+12,0,ray,origin,depth),b=cloudSpan(s+52,1,ray,origin,depth);
    if(b.entry<a.entry){CloudSpan tmp=a;a=b;b=tmp;}
    if(a.exitT<=a.entry)return behind;
    int quality=(int)s[27].z;
    // Integrate disjoint decks far to near. For overlap, split into two
    // outer intervals and mix the common interval by opacity. One dynamic
    // march site keeps the OpenCL compiler from duplicating the entire DTE.
    int overlap=b.entry<a.exitT;
    int count=overlap?4:(b.exitT>b.entry?2:1);
    float endT=fmin(a.exitT,b.exitT);
    F pending=v3(0,0,0);
    for(int j=0;j<count;j++){
        CloudSpan span=(j==0&&count>1)?b:a;
        if(overlap){
            if(j==0){span=a.exitT>b.exitT?a:b;span.entry=endT;}
            else if(j<=2){span=j==1?b:a;span.entry=b.entry;span.exitT=endT;}
            else span.exitT=b.entry;
        }
        F part=cloudMarch(s,origin,ray,span,span.entry,span.exitT,quality);
        if(overlap&&j==1){pending=part;continue;}
        if(overlap&&j==2){
            float combined=part.w+pending.w-part.w*pending.w;
            part=mul3(plus3(part,pending),combined/fmax(.00001f,part.w+pending.w));
            part.w=combined;
        }
        behind=cloudOver(part,behind);
    }
    return behind;
}
)
