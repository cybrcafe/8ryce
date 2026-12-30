// Shared OpenCL C and C++ scene intersections. All distances are in the
// incoming ray parameter. The three dual rows map into object space and
// transform gradients back by the inverse transpose.
LIGHT_PROGRAM(
static inline F product3(F a,F b){return v3(a.x*b.x,a.y*b.y,a.z*b.z);}
static inline F reflect3(F i,F n){return minus3(i,mul3(n,2.f*dp(n,i)));}
static inline float max3(F a){return fmax(a.x,fmax(a.y,a.z));}
static inline F transformN(GLOBAL const F* b,F n){
    return unit3(plus3(plus3(mul3(b[1],n.x),mul3(b[2],n.y)),mul3(b[3],n.z)));
}
typedef struct {F normal,uv,st;int shape;} OpticalHit;
static inline float torusContact(F p,F d,float ring,float tube,float limit,F* n){
    // Intersect an enclosing sphere first, then march the exact signed
    // distance in object space. This also works through the hole.
    float speed=len3(d);
    F u=mul3(d,1.f/speed);
    float mid=-dp(p,u),outer=ring+tube;
    F nearAxis=plus3(p,mul3(u,mid));
    float discr=outer*outer-dp(nearAxis,nearAxis);
    if(discr<=0.f)return limit;
    float radius=sqrt(discr);
    float t=fmax(.00101f*speed,mid-radius),end=fmin(limit*speed,mid+radius);
    float eps=fmax(.000001f,tube*.00005f);
    for(int k=0;k<80&&t<=end;k++){
        F a=plus3(nearAxis,mul3(u,t-mid));
        float l=sqrt(a.x*a.x+a.z*a.z),q=l-ring;
        float dist=sqrt(q*q+a.y*a.y)-tube;
        if(fabs(dist)<eps){
            float scale=q/fmax(l,1.e-10f);
            *n=v3(a.x*scale,a.y,a.z*scale);
            return t/speed;
        }
        t+=fabs(dist);
    }
    return limit;
}
static inline float solidContact(int kind,F p,F d,float limit,F* n){
    // Boxes and pyramids are intersections of planar half spaces.
    if(kind==2||kind==9){
        float lo=-1.e30f,hi=1.e30f;
        F front=v3(0,0,0),back=front;
        for(int j=0;j<6;j++){
            F axis=j<2?v3(j==0?1.f:-1.f,0,0):j<4?v3(0,0,j==2?1.f:-1.f):v3(0,j==4?1.f:-1.f,0);
            float h=.5f;
            if(kind==9&&j<4){axis.y=.5f;h=.25f;}
            float den=dp(d,axis),delta=h-dp(p,axis);
            if(fabs(den)<1.e-10f){if(delta<0.f)return limit;continue;}
            float t=delta/den;
            if(den<0.f&&t>lo){lo=t;front=axis;}
            if(den>0.f&&t<hi){hi=t;back=axis;}
            if(hi<lo)return limit;
        }
        *n=lo>.001f?front:back;
        return lo>.001f?lo:hi;
    }
    if(kind==3||kind==7||kind==8){
        if(fabs(d.y)<1.e-10f)return limit;
        float t=-p.y/d.y;
        if(t<=.001f||t>=limit)return limit;
        F q=plus3(p,mul3(d,t));
        if((kind==7&&fmax(fabs(q.x),fabs(q.z))>1.f)||(kind==8&&dp(q,q)>1.f))return limit;
        *n=v3(0,1,0);
        return t;
    }
    // Capped cylinder or cone, both with local height two.
    int cone=kind==6;
    float r=cone?(1.f-p.y)*.5f:1.f,dr=cone?-.5f*d.y:0.f;
    float a=d.x*d.x+d.z*d.z-dr*dr,b=p.x*d.x+p.z*d.z-r*dr,c=p.x*p.x+p.z*p.z-r*r;
    float det=b*b-a*c;
    if(det>=0.f){
        float root=sqrt(det);
        for(int j=0;j<2;j++){
            float t=fabs(a)>1.e-15f?(-b+(j?root:-root))/a:fabs(b)>1.e-15f?-c/(2.f*b):limit;
            if(t<=.001f||t>=limit)continue;
            F q=plus3(p,mul3(d,t));
            if(fabs(q.y)>1.f)continue;
            limit=t;*n=v3(q.x,cone?.25f*(1.f-q.y):0.f,q.z);
        }
    }
    if(fabs(d.y)>1.e-10f)for(int j=0;j<(cone?1:2);j++){
        float signY=j?1.f:-1.f,t=(signY-p.y)/d.y;
        if(t<=.001f||t>=limit)continue;
        F q=plus3(p,mul3(d,t));
        if(q.x*q.x+q.z*q.z<=1.f){limit=t;*n=v3(0,signY,0);}
    }
    return limit;
}
)
#include "meshtrace.inl"
#include "picturetrace.inl"
LIGHT_PROGRAM(
static inline OpticalHit nearestSurface(F origin,F ray,GLOBAL const F* objects,int objectCount,
                           GLOBAL const F* fields,int terrainCount,GLOBAL const Height16* heights){
    OpticalHit best;
    best.st=v3(0,0,0);best.shape=-1;best.normal=v3(0,0,0);best.normal.w=1.e30f;best.uv=v3(0,0,0);
    for(int j=0;j<objectCount;j++){
        GLOBAL const F* b=objects+10*j;
        F p=localVector(minus3(origin,b[0]),b+1),d=localVector(ray,b+1);
        int code=(int)b[9].w;
        float cursor=0.f;
        int events=!code?1:b[0].w==10.f?96:b[0].w==4.f?4:2;
        for(int step=0;step<events;step++){
            F normal=v3(0,0,0),st=v3(0,0,0);
            float delta=objectRay(objects,b,plus3(p,mul3(d,cursor)),d,best.normal.w-cursor,&normal,&st);
            float t=cursor+delta;
            if(!(delta>.001f&&t<best.normal.w-.000001f))break;
            normal=transformN(b,normal);
            F point=plus3(origin,mul3(ray,t));
            if(code){
                int mask=changeAt(objects,code,j,point,ray,normal);
                if(!mask||mask==3){cursor=t;continue;}
                if((mask==2)!=(dp(ray,normal)<0.f))normal=mul3(normal,-1.f);
            }
            best.normal=normal;best.normal.w=t;
            best.uv=localVector(minus3(point,b[0]),b+1);best.uv.w=b[2].w;
            best.st=st;best.shape=j;break;
        }
    }
    F land[2];land[0]=best.normal;land[1]=best.uv;
    findTerrain(origin,ray,fields,terrainCount,heights,land);
    if(land[0].w<best.normal.w){best.normal=land[0];best.uv=land[1];best.shape=-1;}
    return best;
}
)
// Smooth noise gradients and travelling wave components use the material's
// world projection and two DTE frequency sets. No frame-space distortion.
LIGHT_PROGRAM(
static inline float seaSeed(int x,int y){
    unsigned a=(unsigned)x*1597334677u+(unsigned)y*3812015801u;
    a=(a^(a>>16))*0x7feb352du;a=(a^(a>>15))*0x846ca68bu;
    return (float)((a^(a>>16))&65535u)/65535.f;
}
static inline F seaGradient(float x,float z){
    int i=(int)floor(x),j=(int)floor(z);
    float u=x-(float)i,v=z-(float)j;
    float a=seaSeed(i,j),b=seaSeed(i+1,j),c=seaSeed(i,j+1),d=seaSeed(i+1,j+1);
    float du=6.f*u*(1.f-u),dv=6.f*v*(1.f-v);
    float sx=u*u*(3.f-2.f*u),sz=v*v*(3.f-2.f*v);
    return v3(du*((b-a)+sz*(d-c-b+a)),0,dv*((c-a)+sx*(d-b-c+a)));
}
static inline F waveNormal(GLOBAL const F* m,F point,F normal,float footprint){
    F parms=m[5],low=m[6],axis=m[9];
    if(parms.x==0.f)return normal;
    F tangent=unit3(minus3(m[1],mul3(normal,dp(m[1],normal))));
    F bitan=unit3(minus3(m[3],mul3(normal,dp(m[3],normal))));
    F delta=minus3(point,m[0]);
    float x=dp(delta,tangent)+low.z,z=dp(delta,bitan)+low.w;
    float u=axis.x*x+axis.y*z,v=axis.x*z-axis.y*x;
    float a=u*parms.y,b=v*parms.z;
    if(fmax(fabs(a),fabs(b))>1.e6f)return normal;
    float filter=1.f/sqrt(1.f+footprint*footprint*(parms.y*parms.y+parms.z*parms.z));
    F g=seaGradient(a,b);
    if(parms.w>1.f){
        F fine=seaGradient(1.63f*a+1.12f*b+1.73f,1.63f*b-1.12f*a+7.61f);
        g.x+=filter*(.38f*fine.x-.26f*fine.z);
        g.z+=filter*(.26f*fine.x+.38f*fine.z);
        F detail=seaGradient(4.07f*a-2.43f*b,2.43f*a+4.07f*b);
        g.x+=filter*(.21f*detail.x+.12f*detail.z);
        g.z+=filter*(-.12f*detail.x+.21f*detail.z);
    }
    if(low.x!=0.f||low.y!=0.f){
        float s=sin(6.2831853f*(low.x*u+low.y*v*.41f)+g.x*.65f);
        float t=sin(6.2831853f*(low.y*v-low.x*u*.23f)+g.z*.69f);
        g.x+=.36f*s-.14f*t;g.z+=.15f*s+.37f*t;
    }
    float gain=parms.x*.62f*(.65f+.35f*sqrt(filter));
    F slope=plus3(mul3(tangent,axis.x*g.x-axis.y*g.z),mul3(bitan,axis.x*g.z+axis.y*g.x));
    return unit3(minus3(normal,mul3(slope,gain)));
}
typedef struct { F origin,direction,weight; int hops; } Branch;
// A camera hit has the usual two records. The third stores glints and
// the fraction of the primary surface's diffuse contribution. Three
// bounded paths follow, with four records each for deferred texture and sky.
static inline void traceOptics(int x,int y,GLOBAL const F* camera,GLOBAL const F* objects,int count,
                        GLOBAL F* result,GLOBAL const F* fields,int fieldCount,GLOBAL const Height16* heights){
    F offset=plus3(mul3(camera[1],(float)x),mul3(camera[2],(float)y));
    F origin=camera[0].w>0?plus3(camera[0],offset):camera[0];
    F ray=camera[0].w>0?camera[3]:plus3(camera[3],offset);
    OpticalHit first=nearestSurface(origin,ray,objects,count,fields,fieldCount,heights);
    if(dp(first.normal,ray)>0.f){
        first.normal.x=-first.normal.x;first.normal.y=-first.normal.y;first.normal.z=-first.normal.z;
    }
    result[0]=first.normal;result[1]=surfaceSample(first,objects);
    float shadow=0.f;
    if(first.uv.w>0.f&&camera[5].w>0.f&&camera[5].x==2.f&&dp(first.normal,camera[4])>0.f){
        F pos=plus3(plus3(origin,mul3(ray,first.normal.w)),mul3(first.normal,.0015f));
        OpticalHit obstacle=nearestSurface(pos,camera[4],objects,count,fields,fieldCount,heights);
        if(obstacle.shape>=0)shadow=camera[5].w*(1.f-objects[10*obstacle.shape+4].y);
    }
    result[15]=v3(0,0,0);result[15].w=shadow;
    F sum=v3(0,0,0);sum.w=-1.f;result[2]=sum;
    if(first.shape<0)return;
    GLOBAL const F* material=objects+first.shape*10;
    if(material[4].x+material[4].y<.00001f)return;
    sum.w=0.f;
    for(int i=0;i<3;i++)result[6+4*i]=v3(0,0,0);
    F sun=camera[4];
    Branch todo[3];
    int pending=0,leaves=0;
    F mainDir=unit3(ray);
    F start=plus3(origin,mul3(ray,first.normal.w));
    F weight=v3(1,1,1);
    F incoming=mainDir;
    OpticalHit hit=first;
    int hops=0;
    // Split a dielectric at most twice. A harder bound on path length
    // makes mutually facing mirrors and total internal reflection finite.
    for(int step=0;step<18;step++){
        int finished=hit.shape<0;
        if(!finished){
            GLOBAL const F* b=objects+10*hit.shape;
            F surf=b[4];
            if(surf.x+surf.y<.00001f)finished=1;
            else{
                int kind=(int)b[0].w;
                F n=hit.normal;
                if(dp(n,incoming)>0.f)n=mul3(n,-1.f);
                if(kind==3&&b[5].x!=0.f){
                    F facet=waveNormal(b,start,n,sun.w*hit.normal.w);
                    // Back-facing microfacets are masked at grazing angles.
                    // Fold their slope into the visible half of the distribution.
                    n=dp(incoming,facet)<0.f?facet:unit3(minus3(mul3(n,2.f),facet));
                    if(hops==0){F perturbed=n;perturbed.w=hit.normal.w;result[0]=perturbed;}
                }
                float cosine=sat1(-dp(n,incoming));
                F mirror=reflect3(incoming,n);
                if(kind==3&&dp(mirror,hit.normal)*dp(incoming,hit.normal)>0.f)
                    mirror=reflect3(mirror,hit.normal);
                F through=v3(0,0,0),exitPt=start;
                float f0=(surf.z-1.f)/(surf.z+1.f);f0*=f0;
                float fresnel=f0+(1.f-f0)*pow(1.f-cosine,5.f);
                if(surf.z<=1.00001f)fresnel=0.f;
                float shine=pow(sat1(dp(mirror,sun)),kind==3?310.f:66.f);
                if(surf.y>0.f){
                    int underside=kind==3&&dp(incoming,b[2])>0.f;
                    through=throughSurface(incoming,n,underside?surf.z:1.f/surf.z);
                    if(kind==1){
                        F d=localVector(through,b+1);
                        float t=-2.f*dp(hit.uv,d)/fmax(dp(d,d),1.e-20f);
                        if(t>.000001f){
                            exitPt=plus3(start,mul3(through,t));
                            F rearN=transformN(b,plus3(hit.uv,mul3(d,t)));
                            shine+=(1.f-fresnel)*pow(sat1(dp(reflect3(through,rearN),sun)),143.f);
                            through=throughSurface(through,mul3(rearN,-1.f),surf.z);
                        }
                    }
                    if(dp(through,through)<.5f)fresnel=1.f;
                }
                float transparency=surf.y;
                // Use both glass interfaces for a closed dielectric. On a
                // water plane use the unpolarized dielectric reflectance.
                float specBalance=2.f*fresnel-fresnel*fresnel;
                if(kind==3&&surf.z>1.f&&fresnel<1.f){
                    float eta=dp(incoming,b[2])>0.f?1.f/surf.z:surf.z;
                    float ct=sat1(-dp(n,through));
                    float rs=(cosine-eta*ct)/fmax(1.e-6f,cosine+eta*ct);
                    float rp=(eta*cosine-ct)/fmax(1.e-6f,eta*cosine+ct);
                    float f=.5f*(rs*rs+rp*rp);
                    specBalance=sqrt(f)*(1.18f-.18f*sqrt(f));
                }
                float reflection=surf.x+(1.f-surf.x)*transparency*(kind==1?sqrt(fresnel)*(1.25f-.25f*fresnel):specBalance);
                float transmission=transparency*(1.f-surf.x)*(1.f-specBalance);
                if(kind==1)transmission*=1.f-.76f*pow(1.f-cosine,1.25f);
                if(hops==0)sum.w=1.f-transparency;
                float glint=shine*surf.w*1.27f;
                // Wide specular halo from the illuminated sky hemisphere.
                float skyLobe=sat1(mirror.y*.8f+.25f);
                glint+=.16f*skyLobe*surf.w*surf.x;
                // Broad dielectric halo alongside the two solar highlights.
                if(kind==1)glint+=.082f*surf.w*transparency*cosine*sat1(22.f*f0);
                float lambert=sat1(dp(n,sun))*b[8].w*(1.f-transparency);
                if(hops==0)lambert=0.f;
                F light=plus3(mul3(b[8],lambert),v3(glint,glint,glint));
                F add=product3(weight,light);
                sum.x+=add.x;sum.y+=add.y;sum.z+=add.z;
                F wr=mul3(weight,reflection);
                F wt=mul3(product3(weight,b[7]),transmission);
                int send=max3(wt)>max3(wr);
                F other=send?wr:wt;
                if(max3(other)>.008f&&leaves+pending<2){
                    todo[pending].origin=send?start:exitPt;
                    todo[pending].direction=send?mirror:through;
                    todo[pending].weight=other;
                    todo[pending].hops=hops+1;
                    ++pending;
                }
                incoming=send?through:mirror;
                weight=send?wt:wr;
                if(send)start=exitPt;
                ++hops;
                if(hops<5&&max3(weight)>.002f){
                    hit=nearestSurface(start,incoming,objects,count,fields,fieldCount,heights);
                    if(hit.uv.w>0)start=plus3(start,mul3(incoming,hit.normal.w));
                    continue;
                }
                hit.uv=v3(0,0,0);hit.normal=v3(0,0,0);hit.normal.w=1.e30f;
            }
        }
        if(leaves<3){
            GLOBAL F* outp=result+3+4*leaves;
            if(dp(hit.normal,incoming)>0.f){
                hit.normal.x=-hit.normal.x;hit.normal.y=-hit.normal.y;hit.normal.z=-hit.normal.z;
            }
            if(hit.uv.w>0&&fieldCount&&dp(hit.normal,sun)>0.f){
                float blocked=fieldShadow(start,sun,1.e25f,fields,fieldCount,heights);
                weight=mul3(weight,1.f-blocked*camera[5].w);
            }
            // Preserve each final ray origin for partial and full cloud
            // crossings, including secondary rays ending on a surface.
            result[15+leaves]=hit.uv.w>0.f?minus3(start,mul3(incoming,hit.normal.w)):start;
            outp[0]=incoming;outp[1]=hit.normal;outp[2]=surfaceSample(hit,objects);outp[3]=weight;++leaves;
        }
        if(pending<=0||leaves>=3)break;
        Branch next=todo[--pending];
        start=next.origin;incoming=next.direction;weight=next.weight;hops=next.hops;
        hit=nearestSurface(start,incoming,objects,count,fields,fieldCount,heights);
        if(hit.uv.w>0)start=plus3(start,mul3(incoming,hit.normal.w));
    }
    result[2]=sum;result[15].w=shadow;
}
)

// The hit buffer remains resident after the primary pass. The host resolves
// BR7 color inputs only. Apply the device-computed path weights here before
// direct local lighting and the final atmospheric pass.
LIGHT_PROGRAM(
static inline F unpackRGB(unsigned c){
    return v3((float)((c>>16)&255),(float)((c>>8)&255),(float)(c&255));
}
static inline unsigned combineOptics(unsigned base,GLOBAL const F* hit,GLOBAL const unsigned* colors,float spec,GLOBAL const F* sky){
    if(hit[2].w<0.f)return base;
    F sum=plus3(unpackRGB(base),mul3(product3(hit[2],unpackRGB(colors[3])),spec));
    for(int i=0;i<3;i++){
        GLOBAL const F* path=hit+3+4*i;
        F weight=path[3];
        if(weight.x+weight.y+weight.z<=0.f)continue;
        float depth=path[2].w>0.f?path[1].w:1.e30f;
        F origin=hit[15+i];
        unsigned c=skyResolve(colors[i],sky,path[0],depth,origin);
        sum=plus3(sum,product3(weight,unpackRGB(c)));
    }
    return 0xff000000u|((unsigned)fmin(255.f,sum.x+.5f)<<16)|((unsigned)fmin(255.f,sum.y+.5f)<<8)|(unsigned)fmin(255.f,sum.z+.5f);
}
)
