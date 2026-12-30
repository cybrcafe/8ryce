// Shared analytic height field traversal. A tile covers 8 by 8 cells and
// includes all nine samples on each edge. The bounds never replace heights.
LIGHT_PROGRAM(
typedef unsigned short Height16;
static inline int gridCell(float u,int end){
    return (int)fmin((float)(end-1),fmax(0.f,floor(u)));
}
static inline float gridBound(float p,float d,int cell,int stride,int end){
    if(fabs(d)<1.e-16f)return 1.e30f;
    float edge=d>0.f?fmin((float)end,(float)((cell+1)*stride)):(float)(cell*stride);
    return (edge-p)/d;
}
static inline float sampleHeight(GLOBAL const Height16* data,int n,int x,int z){
    return (float)data[z*n+x];
}
static inline F slopeAt(GLOBAL const Height16* data,int n,int x,int z){
    int left=x>0?x-1:x,right=x<n-1?x+1:x;
    int back=z>0?z-1:z,front=z<n-1?z+1:z;
    return v3((sampleHeight(data,n,right,z)-sampleHeight(data,n,left,z))/(float)(right-left),0.f,
              (sampleHeight(data,n,x,front)-sampleHeight(data,n,x,back))/(float)(front-back));
}
static inline F mix3(F a,F b,float u){return plus3(a,mul3(minus3(b,a),u));}
static inline F fieldNormal(GLOBAL const Height16* data,int n,F hit,GLOBAL const F* m){
    int x=gridCell(hit.x,n-1),z=gridCell(hit.z,n-1);
    float u=sat1(hit.x-x),v=sat1(hit.z-z);
    F g=mix3(mix3(slopeAt(data,n,x,z),slopeAt(data,n,x+1,z),u),
             mix3(slopeAt(data,n,x,z+1),slopeAt(data,n,x+1,z+1),u),v);
    return unit3(minus3(m[2],plus3(mul3(m[1],g.x),mul3(m[3],g.z))));
}
// Within each cell intersect the two height planes along the same diagonal
// used by the terrain wireframe. Evaluate heights in cell-relative units.
static inline float fieldTile(F p,F d,GLOBAL const Height16* data,int n,int bx,int bz,float lo,float hi){
    int last=n-1;
    int xhi=(bx+1)*8<last?(bx+1)*8:last,zhi=(bz+1)*8<last?(bz+1)*8:last;
    int x=bx*8+gridCell(p.x+d.x*lo-bx*8,xhi-bx*8);
    int z=bz*8+gridCell(p.z+d.z*lo-bz*8,zhi-bz*8);
    for(int j=0;j<17&&x>=bx*8&&x<xhi&&z>=bz*8&&z<zhi;j++){
        float tx=gridBound(p.x,d.x,x,1,last),tz=gridBound(p.z,d.z,z,1,last);
        float stop=fmin(hi,fmin(tx,tz));
        float a=sampleHeight(data,n,x,z),b=sampleHeight(data,n,x+1,z);
        float c=sampleHeight(data,n,x,z+1),e=sampleHeight(data,n,x+1,z+1);
        float y0=p.y+d.y*lo,y1=p.y+d.y*stop;
        if(fmin(y0,y1)<=fmax(fmax(a,b),fmax(c,e))+1.f&&fmax(y0,y1)>=fmin(fmin(a,b),fmin(c,e))-1.f){
            float u=p.x+d.x*lo-x,v=p.z+d.z*lo-z;
            float best=1.e30f;
            for(int k=0;k<2;k++){
                float du=k?e-c:b-a,dv=k?e-b:c-a;
                float denom=d.y-du*d.x-dv*d.z;
                if(fabs(denom)<1.e-16f)continue;
                float delta=(((k?e:a)-y0)+du*(u-k)+dv*(v-k))/denom;
                float split=u+v+(d.x+d.z)*delta;
                float t=lo+delta;
                if(t>=lo-2.e-6f&&t<=stop+2.e-6f&&(k?split>=.9999f:split<=1.0001f))best=fmin(best,fmax(lo,t));
            }
            if(best<1.e30f)return best;
        }
        if(stop>=hi)break;
        if(tx<=tz)x+=d.x>0.f?1:-1;
        if(tz<=tx)z+=d.z>0.f?1:-1;
        lo=fmax(lo,stop);
    }
    return 1.e30f;
}
static inline float fieldHit(F p,F d,GLOBAL const Height16* data,int n,float lo,float hi){
    int end=n-1,tiles=(end+7)/8;
    float bound[3]={(float)end,65536.f,(float)end};
    float q[3]={p.x,p.y,p.z},r[3]={d.x,d.y,d.z};
    for(int k=0;k<3;k++){
        float bottom=k==1?-1.f:0.f;
        if(fabs(r[k])<1.e-16f){if(q[k]<bottom||q[k]>bound[k])return 1.e30f;continue;}
        float a=(bottom-q[k])/r[k],b=(bound[k]-q[k])/r[k];
        lo=fmax(lo,fmin(a,b));hi=fmin(hi,fmax(a,b));
    }
    if(!(lo<=hi))return 1.e30f;
    int x=gridCell((p.x+d.x*lo)*.125f,tiles),z=gridCell((p.z+d.z*lo)*.125f,tiles);
    for(int j=0;j<2*tiles+1&&x>=0&&z>=0&&x<tiles&&z<tiles;j++){
        float tx=gridBound(p.x,d.x,x,8,end),tz=gridBound(p.z,d.z,z,8,end);
        float stop=fmin(hi,fmin(tx,tz));
        int row=n*n+2*(z*tiles+x);
        float y0=p.y+d.y*lo,y1=p.y+d.y*stop;
        if(fmin(y0,y1)<=data[row+1]+1.f&&fmax(y0,y1)>=data[row]-1.f){
            float t=fieldTile(p,d,data,n,x,z,lo,stop);
            if(t<1.e30f)return t;
        }
        if(stop>=hi)break;
        if(tx<=tz)x+=d.x>0.f?1:-1;
        if(tz<=tx)z+=d.z>0.f?1:-1;
        lo=fmax(lo,stop);
    }
    return 1.e30f;
}
static inline F gridPos(F point,GLOBAL const F* m){
    float offset=m[0].w*.5f;
    return plus3(localVector(minus3(point,m[0]),m+1),v3(offset,32768.f,offset));
}
static inline int fieldSize(int n){
    int tiles=(n+6)/8;
    return n*n+2*tiles*tiles;
}
static inline void findTerrain(F origin,F direction,GLOBAL const F* fields,int count,GLOBAL const Height16* data,F* result){
    for(int i=0;i<count;i++){
        GLOBAL const F* m=fields+4*i;
        int n=(int)m[0].w;
        F p=gridPos(origin,m),d=localVector(direction,m+1);
        float depth=fieldHit(p,d,data,n,.001f,result[0].w);
        if(depth<result[0].w){
            F hit=plus3(p,mul3(d,depth));
            F normal=fieldNormal(data,n,hit,m);
            if(dp(normal,direction)>0)normal=mul3(normal,-1.f);
            normal.w=depth;
            F uv=v3(hit.x/(float)n-.5f,hit.y/65536.f-.5f,hit.z/(float)n-.5f);
            uv.w=m[2].w;
            result[0]=normal;result[1]=uv;
        }
        data+=fieldSize(n);
    }
}
static inline void traceFields(F origin,F direction,GLOBAL const F* fields,int count,GLOBAL const Height16* data,GLOBAL F* result){
    F pair[2];pair[0]=result[0];pair[1]=result[1];
    findTerrain(origin,direction,fields,count,data,pair);
    result[0]=pair[0];result[1]=pair[1];
}
static inline float fieldShadow(F pos,F ray,float limit,GLOBAL const F* fields,int count,GLOBAL const Height16* data){
    float opacity=0.f;
    for(int i=0;i<count;i++){
        GLOBAL const F* m=fields+4*i;
        int n=(int)m[0].w;
        F p=gridPos(pos,m),d=localVector(ray,m+1);
        float nearT=m[3].w/len3(ray);
        if(m[1].w>0&&fieldHit(p,d,data,n,nearT,limit)<limit){
            opacity+=m[1].w*(1.f-opacity);
            if(opacity>.9999f)break;
        }
        data+=fieldSize(n);
    }
    return opacity;
}
)
