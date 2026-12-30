// OpenCL C and the CPU fallback consume the same thread-safe read-only BVH.
// The ray parameter is preserved by the object's inverse affine transform.
LIGHT_PROGRAM(
static inline F geomCross(F a,F b){
    return v3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x);
}
static inline int boxRay(F lo,F hi,F p,F d,float limit){
    float nearT=0.f,farT=limit;
    for(int k=0;k<3;++k){
        float x=k==0?p.x:k==1?p.y:p.z,w=k==0?d.x:k==1?d.y:d.z;
        float l=k==0?lo.x:k==1?lo.y:lo.z,h=k==0?hi.x:k==1?hi.y:hi.z;
        if(fabs(w)<1.e-19f){if(x<l||x>h)return 0;continue;}
        float t0=(l-x)/w,t1=(h-x)/w;
        nearT=fmax(nearT,fmin(t0,t1));farT=fmin(farT,fmax(t0,t1));
    }
    return farT>=nearT-.000001f;
}
static inline float meshRay(GLOBAL const F* root,F p,F d,float limit,F* n,F* uv,int parity){
    int i=0,end=2*(int)root[0].w,inside=0;
    while(i<end){
        F lo=root[i],hi=root[i+1];
        if(!boxRay(lo,hi,p,d,limit)){i+=2*(int)lo.w;continue;}
        i+=2;
        for(int j=0;j<(int)hi.w;j++,i+=8){
            GLOBAL const F* f=root+i;
            F u=minus3(f[1],f[0]),v=minus3(f[2],f[0]),h=geomCross(d,v);
            float det=dp(u,h);if(fabs(det)<1.e-20f)continue;
            F s=minus3(p,f[0]);float a=dp(s,h)/det;
            if(a<-.0000002f||a>1.0000002f)continue;
            F q=geomCross(s,u);float b=dp(d,q)/det;
            if(b<-.0000002f||a+b>1.0000002f)continue;
            float t=dp(v,q)/det;
            if(t<=(parity?.00000001f:.001f)||t>=limit)continue;
            if(parity){inside^=1;continue;}
            limit=t;
            F normal=geomCross(v,u);
            if(f[0].w>0.f){
                F smooth=plus3(mul3(f[3],1.f-a-b),plus3(mul3(f[4],a),mul3(f[5],b)));
                if(dp(smooth,smooth)>.000001f)normal=smooth;
            }
            *n=normal;
            // Intersection barycentrics are already perspective correct.
            // A corner can have different UVs on either side of a seam.
            F st=f[6],c=f[7];
            *uv=v3(st.x*(1.f-a-b)+a*st.z+b*c.x,st.y*(1.f-a-b)+a*st.w+b*c.y,c.z);
        }
    }
    return parity?(float)inside:limit;
}
static inline int inSolid(GLOBAL const F* objects,int j,F point){
    GLOBAL const F* b=objects+j*10;
    F q=localVector(minus3(point,b[0]),b+1);
    int shape=(int)b[0].w;
    if(shape==1)return dp(q,q)<1.f;
    if(shape==2)return fmax(fabs(q.x),fmax(fabs(q.y),fabs(q.z)))<.5f;
    if(shape==9)return fabs(q.y)<.5f&&fmax(fabs(q.x),fabs(q.z))<.25f-.5f*q.y;
    float r=q.x*q.x+q.z*q.z;
    if(shape==4){float a=sqrt(r)-b[1].w;return a*a+q.y*q.y<b[3].w*b[3].w;}
    if(shape==5)return fabs(q.y)<1.f&&r<1.f;
    if(shape==6)return fabs(q.y)<1.f&&r<.25f*(1.f-q.y)*(1.f-q.y);
    if(shape==10){
        F ignore=v3(0,0,0);
        return (int)meshRay(objects+(int)b[9].z,q,v3(.77333f,.41671f,-.24951f),1.e30f,&ignore,&ignore,1);
    }
    return 0;
}
)
// Two bits represent occupancy immediately before and after a surface
// crossing. Reject internal faces and orient the walls of cavities inward.
LIGHT_PROGRAM(
static inline int changeAt(GLOBAL const F* objects,int code,int index,F at,F ray,F normal){
    GLOBAL const F* expr=objects+code;
    int stack[36],top=0;
    for(int k=1;k<=(int)expr[0].x;k++){
        int j=(int)expr[k].x,op=(int)expr[k].y;
        if(!op){
            int mask;
            if(j==index)mask=dp(normal,ray)<0.f?2:1;
            else{
                F offset=mul3(ray,.00012f);
                mask=inSolid(objects,j,minus3(at,offset))|(inSolid(objects,j,plus3(at,offset))<<1);
            }
            stack[top++]=mask;
        }else{
            int right=stack[--top],left=stack[top-1];
            stack[top-1]=op==1?(left|right):op==2?(left&right):(left&~right);
        }
    }
    return stack[0];
}
static inline float objectRay(GLOBAL const F* objects,GLOBAL const F* b,F p,F d,float limit,F* normal,F* uv){
    int kind=(int)b[0].w;
    if(kind==10)return meshRay(objects+(int)b[9].z,p,d,limit,normal,uv,0);
    if(kind==1){
        float lenSq=dp(d,d);if(lenSq<1.e-20f)return limit;
        float mid=-dp(p,d)/lenSq;
        F closest=plus3(p,mul3(d,mid));
        float discr=1.f-dp(closest,closest);if(discr<0.f)return limit;
        float span=sqrt(discr/lenSq);
        float t=mid-span>.001f?mid-span:mid+span;
        *normal=plus3(closest,mul3(d,t-mid));return t;
    }
    if(kind==4)return torusContact(p,d,b[1].w,b[3].w,limit,normal);
    return solidContact(kind,p,d,limit,normal);
}
)
