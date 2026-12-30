// Object materials use the same world rays as the surface and sky passes.
// After the sky descriptor, record 92 holds volume count, light count and
// shadow strength. Each object occupies 96 float4s: transform, material,
// two mappings and two DTE descriptors. Lamps follow the last volume.
LIGHT_PROGRAM(
typedef struct {float begin,end;} MediumSpan;
static inline MediumSpan mediumClip(MediumSpan s,float p,float d,float r){
    if(fabs(d)<1.e-9f){
        if(fabs(p)>r)s.end=0.f;
    }else{
        float t=-p/d,k=fabs(r/d);
        s.begin=fmax(s.begin,t-k);s.end=fmin(s.end,t+k);
    }
    return s;
}
static inline MediumSpan mediumBounds(GLOBAL const F* v,F eye,F dir,float limit){
    F p=localVector(minus3(eye,v[0]),v+1),d=localVector(dir,v+1);
    int kind=(int)v[0].w;
    MediumSpan span={0.f,fmin(limit,1.e5f)};
    if(kind==1)return mediumClip(span,p.y,d.y,1.f);
    if(kind==2||kind==4){
        if(kind==4){
            span=mediumClip(span,p.y,d.y,1.f);
            p.y=0;d.y=0;
        }
        float a=dp(d,d),b=dp(p,d),c=dp(p,p)-1.f;
        float delta=b*b-a*c;
        if(delta<=0.f||a<1.e-16f){
            if(c>=0.f)span.end=0.f;
        }else{
            float root=sqrt(delta);
            span.begin=fmax(span.begin,(-b-root)/a);
            span.end=fmin(span.end,(-b+root)/a);
        }
    }else{
        float radius=(kind==5?1.f:kind==7?v[1].w+v[2].w:.5f);
        span=mediumClip(span,p.x,d.x,radius);
        span=mediumClip(span,p.z,d.z,radius);
        span=mediumClip(span,p.y,d.y,kind==7?v[2].w:radius);
    }
    return span;
}
static inline float mediumEdge(GLOBAL const F* v,F p){
    int kind=(int)v[0].w;
    float a=fabs(p.y),b=fmax(fabs(p.x),fabs(p.z));
    if(kind==1)return 1.f-a;
    if(kind==2)return 1.f-len3(p);
    if(kind==3)return 1.f-2.f*fmax(a,b);
    if(kind==6)return fmin(1.f-2.f*a,.5f-p.y-2.f*b);
    float r=sqrt(p.x*p.x+p.z*p.z);
    if(kind==7){
        float x=r-v[1].w;
        return 1.f-sqrt(x*x+p.y*p.y)/fmax(.0001f,v[2].w);
    }
    return fmin(1.f-a,(kind==5?.5f*(1.f-p.y):1.f)-r);
}
static inline F mediumPoint(GLOBAL const F* map,F p){
    p=minus3(p,map[1]);
    F angles=mul3(map[2],.01745329252f);
    if(angles.x!=0.f)p=v3(p.x,p.y*cos(angles.x)+p.z*sin(angles.x),p.z*cos(angles.x)-p.y*sin(angles.x));
    if(angles.y!=0.f)p=v3(p.x*cos(angles.y)-p.z*sin(angles.y),p.y,p.x*sin(angles.y)+p.z*cos(angles.y));
    if(angles.z!=0.f)p=v3(p.x*cos(angles.z)+p.y*sin(angles.z),p.y*cos(angles.z)-p.x*sin(angles.z),p.z);
    return skyTint(p,map[0]);
}
)
LIGHT_PROGRAM(
// Return scattering color and the extinction coefficient at the point.
// A linked density row uses texture alpha. The RGB ramp can instead drive
// diffuse color or both channels together.
static inline F mediumSample(GLOBAL const F* v,F pos,int shadow){
    F empty=v3(0,0,0);
    F p=localVector(minus3(pos,v[0]),v+1);
    float edge=mediumEdge(v,p);
    if(edge<=0.f)return empty;
    F values=v[4],links=v[9];
    float fade=skySmooth(sat1(edge/fmax(.001f,values.y)));
    F density=v3(1,1,1);
    float level=values.x;
    if(level<=0.f)return empty;
    if(links.x>0.f){
        density=skyCloud(v+16,mediumPoint(v+10,pos));
        float alpha=density.w;
        // Shared alpha and transparency leave clear gaps between cloud banks.
        // An independent alpha channel modulates the base concentration.
        if(links.z>0.f){
            float threshold=1.013f-.36f*level;
            level=sat1((alpha-threshold)*5.6f)*(.65f+level);
        }else level=sat1(1.5f*alpha+.88f*level-.47f)*sat1(level*4.f);
    }
    if(level<.0001f)return empty;
    float opacity=1.f-v[7].w*(links.z>0.f?density.w:1.f);
    float extinction=pow(fmax(.00001f,sat1(level)),fmax(.09f,values.z))*fade*opacity*3.6f;
    F color=v[5];
    if(!shadow){
        if(links.y==1.f)color=density;
        if(links.y==2.f)color=skyCloud(v+56,mediumPoint(v+13,pos));
    }
    if(links.y>0.f)color=skyMix(color,v[5],.25f);
    if(v[0].w!=1.f&&links.z<=0.f){
        // Use the distance to the boundary in the object for the soft rim.
        extinction*=3.3f/pow(fmax(.00001f,fade),.59f);
    }
    color.w=extinction;
    return color;
}
static inline F mediumLamps(GLOBAL const F* lamps,int count,F pos){
    F sum=v3(0,0,0);
    for(int i=0;i<count;++i){
        GLOBAL const F* a=lamps+8*i;
        F offset=minus3(a[0],pos),power=a[5];
        float d=len3(offset),mode=a[0].w,beam=1.f;
        if(mode>0.f){
            F q=localVector(offset,a+1);
            if(q.y<=0.f)continue;
            float radius=(mode==2||mode==4)?fmax(fabs(q.x),fabs(q.z)):sqrt(q.x*q.x+q.z*q.z);
            if(mode<=2)radius/=fmax(.0001f,q.y*.5f);
            else d=q.y/len3(a[2]);
            beam=sat1((1.f-radius)*36.f);
        }
        float loss=power.z==1?1.f/fmax(.05f,d):power.z==2?1.f/fmax(.05f,d*d):
            power.z==3?sat1(1.f-d/fmax(.0001f,power.w)):1.f;
        sum=plus3(sum,mul3(a[4],beam*loss*power.x));
    }
    return sum;
}
// Secondary light ray from a visible solid into every intervening medium.
static inline float mediumShadow(GLOBAL const F* s,F pos){
    if(s[92].z<=0.f||s[5].w<=0.f||s[3].y<=0.f)return 1.f;
    float optical=0.f;
    for(int i=0;i<(int)s[92].x;i++){
        GLOBAL const F* v=s+93+96*i;
        MediumSpan hit=mediumBounds(v,pos,s[3],1.e5f);
        if(hit.end<=hit.begin)continue;
        int steps=9+(int)(12.f*(1.f-v[4].w));
        float dt=(hit.end-hit.begin)/steps;
        for(int j=0;j<steps;++j){
            F p=plus3(pos,mul3(s[3],hit.begin+(j+.5f)*dt));
            optical+=mediumSample(v,p,1).w*dt;
            if(optical>5.f)break;
        }
    }
    return 1.f-s[92].z*.87f*(1.f-exp(-optical*.84f));
}
)
LIGHT_PROGRAM(
// Sweep boundaries in ray order. In overlapping media sum extinction and
// weight the scattered light by density, independent of object list order.
static inline F traceMedia(GLOBAL const F* s,F eye,F ray,float depth,F back){
    int count=(int)s[92].x;
    GLOBAL const F* lamps=s+93+96*count;
    float now=0.f,clear=1.f,weightedDepth=0.f;
    F glow=v3(0,0,0),sun=s[3];
    if(depth<1.e29f)back=mul3(back,mediumShadow(s,plus3(eye,mul3(ray,depth))));
    back=skyAttenuate(s,eye,ray,depth,back);
    // A fixed phase per ray keeps narrow bands from aligning at grazing
    // angles. Direction and origin keep the sampling stable during playback.
    float phase=skyHash((int)(ray.x*131071.f),(int)(ray.y*131071.f),
        (int)(skyFrac(eye.x*.73f+eye.y*.29f+eye.z*.51f)*65535.f));
    for(int eventIndex=0;eventIndex<2*count&&clear>.002f;eventIndex++){
        float nextT=1.e30f;
        int steps=0;
        for(int i=0;i<count;i++){
            GLOBAL const F* v=s+93+96*i;
            MediumSpan hit=mediumBounds(v,eye,ray,depth);
            if(hit.end<=hit.begin||hit.end<=now)continue;
            if(hit.begin>now){nextT=fmin(nextT,hit.begin);continue;}
            nextT=fmin(nextT,hit.end);
            // The turtle end of the control spends more samples per segment.
            float quality=1.f-v[4].w;
            int fast=v[9].w>0.f;
            int n=fast?12+(int)(quality*22.f):24+(int)(quality*48.f);
            if(v[0].w==1.f){
                float slope=fabs(dp(v[2],ray))/fmax(1.e-6f,len3(v[2]));
                n+=(int)((fast?12.f:44.f)*sat1(.14f/(.015f+slope)));
            }
            if(v[0].w==7.f)n*=2;
            if(n>steps)steps=n;
        }
        if(nextT>=1.e29f)break;
        if(steps==0){now=nextT;continue;}
        float dt=(nextT-now)/steps;
        for(int k=0;k<steps&&clear>.002f;k++){
            float jitter=skyFrac(phase+.61803399f*k)-.5f;
            float t=now+(k+.5f+.68f*jitter)*dt;
            F pos=plus3(eye,mul3(ray,t));
            F sum=v3(0,0,0);
            float sigma=0.f;
            for(int i=0;i<count;i++){
                GLOBAL const F* v=s+93+96*i;
                F sampleColor=mediumSample(v,pos,0);
                float rho=sampleColor.w;
                if(rho<.00001f)continue;
                F lamp=mediumLamps(lamps,(int)s[92].y,pos);
                float toward=sat1(dp(ray,sun));
                float shadow=exp(-.105f*rho/(.35f+fabs(sun.y)));
                F fill=v3(.40f,.41f,.46f);
                if(v[0].w!=1.f){
                    // Attenuate only the direct beam over the remaining chord
                    // in the direction of the sun. Ambient light fills the core.
                    MediumSpan beam=mediumBounds(v,pos,sun,1.e5f);
                    float path=fmax(0.f,beam.end);
                    float opaque=sqrt(rho);
                    if(v[9].z>0.f){
                        // A cloud can have an open path to the sun even when
                        // the current sample is dense. Test along the beam.
                        float occluder=mediumSample(v,plus3(pos,mul3(sun,.35f*path)),1).w;
                        opaque=.12f*opaque+.88f*sqrt(occluder);
                    }
                    shadow=exp(-.82f*path*opaque);
                    fill=v[9].z>0.f?v3(.37f,.38f,.43f):v3(.11f,.115f,.13f);
                }
                if(v[0].w==1.f)shadow*=.94f;
                F light=plus3(plus3(fill,lamp),mul3(s[4],s[5].w*(.83f+.19f*toward*toward)*shadow));
                F diffuse=mul3(skyTint(sampleColor,light),v[5].w);
                F ambient=mul3(v[6],v[6].w*.55f);
                F tint=skyTint(v[7],skyMix(v3(1,1,1),v[8],v[7].w));
                F lit=plus3(plus3(diffuse,ambient),mul3(s[4],v[8].w*pow(toward,16.f)));
                sum=plus3(sum,mul3(skyClamp(skyTint(lit,tint)),rho));sigma+=rho;
            }
            if(sigma<=0.f)continue;
            float a=1.f-exp(-sigma*dt);
            weightedDepth+=clear*a*t;
            glow=plus3(glow,mul3(sum,clear*a/sigma));clear*=1.f-a;
        }
        now=nextT;
    }
    // Apply the foreground atmosphere at the opacity-weighted distance.
    // This keeps the horizon behind dense media, even against open sky.
    float alpha=1.f-clear;
    if(alpha<=.00001f)return back;
    F fogged=skyAttenuate(s,eye,ray,weightedDepth/alpha,mul3(glow,1.f/alpha));
    return plus3(mul3(fogged,alpha),mul3(back,clear));
}
)
