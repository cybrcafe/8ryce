// Same image sampling code runs in OpenCL and in the CPU fallback. A
// triangle carries three independent UV pairs. No screen projection.
LIGHT_PROGRAM(
static inline F imageTap(GLOBAL const F* data,int w,int h,int x,int y){
    if(x<0)x+=w;if(x>=w)x-=w;
    if(y<0)y+=h;if(y>=h)y-=h;
    int index=y*w+x;
    F texels=data[1+index/4];
    int p=(int)((index&3)==0?texels.x:(index&3)==1?texels.y:(index&3)==2?texels.z:texels.w);
    return mul3(v3((float)((p>>16)&255),(float)((p>>8)&255),(float)(p&255)),1.f/255.f);
}
static inline F sampleBitmap(GLOBAL const F* data,float u,float v){
    int w=(int)data[0].x,h=(int)data[0].y;
    if(data[0].z==0.f)
        return imageTap(data,w,h,(int)floor((u-floor(u))*w),(int)floor((v-floor(v))*h));
    float fx=(u-floor(u))*w-.5f,fy=(v-floor(v))*h-.5f;
    int x=(int)floor(fx),y=(int)floor(fy);
    float a=fx-x,b=fy-y;
    F top=plus3(mul3(imageTap(data,w,h,x,y),1.f-a),mul3(imageTap(data,w,h,x+1,y),a));
    F bottom=plus3(mul3(imageTap(data,w,h,x,y+1),1.f-a),mul3(imageTap(data,w,h,x+1,y+1),a));
    return plus3(mul3(top,1.f-b),mul3(bottom,b));
}
// Preserve object space for optics, especially the exit surface of glass.
// Replace only the final pigment lookup, after the closest hit is known.
static inline F surfaceSample(OpticalHit hit,GLOBAL const F* objects){
    if(hit.shape<0||hit.uv.w<=0.f)return hit.uv;
    GLOBAL const F* b=objects+10*hit.shape;
    int addr=(int)b[7].w;if(!addr)return hit.uv;
    int kind=(int)b[0].w;
    F p=hit.uv;
    float u=0,v=0;
    if(kind==10){
        if(hit.st.z==0.f){F c=b[8];c.w=p.w;return c;}
        u=hit.st.x;v=hit.st.y;
    }else if(kind==1||kind==4||kind==5||kind==6){
        u=.5f+atan2(p.x,p.z)*.159154943091895f;
        v=kind==1?.5f-asin(fmax(-1.f,fmin(1.f,p.y)))*.31830988618379f:.5f-.5f*p.y;
    }else if(kind==2||kind==9){
        float x=fabs(p.x),y=fabs(p.y),z=fabs(p.z);
        if(y>=x&&y>=z){u=.5f+p.x;v=.5f+(p.y>0?p.z:-p.z);}
        else if(x>=z){u=.5f+(p.x>0?-p.z:p.z);v=.5f-p.y;}
        else{u=.5f+(p.z>0?p.x:-p.x);v=.5f-p.y;}
    }else{u=.5f+p.x;v=.5f-p.z;}
    F color=sampleBitmap(objects+addr,u,v);color.w=hit.uv.w;return color;
}
)
