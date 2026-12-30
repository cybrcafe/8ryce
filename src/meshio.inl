// Static Bryce triangle mesh data. Retain original records verbatim for
// file copies, including projection channels that the viewport cannot use.
namespace {
using Vec=MeshData::Vec;
Vec diff(Vec a,const Vec& b){for(int i=0;i<3;i++)a[i]-=b[i];return a;}
Vec normalOf(Vec a,Vec b){
    Vec n{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
    double length=std::hypot(n[0],n[1],n[2]);
    if(length>0)for(auto& x:n)x/=length;
    return n;
}
void meshBounds(MeshData& m){
    m.low=m.high=m.points.front();
    for(auto& v:m.points)for(int j=0;j<3;j++){
        demand(std::isfinite(v[j])&&std::abs(v[j])<1.e12,"Invalid mesh coordinate");
        m.low[j]=std::min(m.low[j],v[j]);m.high[j]=std::max(m.high[j],v[j]);
    }
}
std::shared_ptr<MeshData> readMesh(Bytes data){
    auto p=data.data();
    Id nv=le(p+1292),nn=le(p+1296),nt=le(p+1300),nu=le(p+1304);
    if(le(p+1288)!=3||!nt||!nv||nt>8000000)return {};
    Wide expected=1508+24*(Wide(nv)+nn)+76*Wide(nt);
    bool uv32=nu&&expected+8*Wide(nu)==data.size();
    bool uv64=nu&&expected+16*Wide(nu)==data.size();
    if(expected!=data.size()&&!uv32&&!uv64)return {};
    auto m=std::make_shared<MeshData>();
    p+=1508;
    m->points.resize(nv);std::memcpy(m->points.data(),p,24ull*nv);p+=24ull*nv;
    meshBounds(*m);
    if(nn){
        m->normals.resize(nn);std::memcpy(m->normals.data(),p,24ull*nn);p+=24ull*nn;
        for(auto& n:m->normals)for(double v:n)if(!std::isfinite(v)||std::abs(v)>1.e6)return {};
    }
    if(uv32||uv64){
        m->coords.resize(nu);
        for(auto& pair:m->coords)for(auto& x:pair){
            if(uv32){std::memcpy(&x,p,4);p+=4;}
            else{double d;std::memcpy(&d,p,8);x=float(d);p+=8;}
            if(!std::isfinite(x)||std::abs(x)>1.e6)return {};
        }
    }
    m->uvIndices.resize(nt);
    m->triangles.resize(nt);m->normalIndices.resize(nt);
    for(Id i=0;i<nt;++i,p+=76)for(int k=0;k<3;k++){
        Id a=le(p+4*k),n=le(p+12+4*k);if(a>=nv)return {};
        m->triangles[i][k]=a;
        Id t=le(p+24+4*k);
        m->uvIndices[i][k]=t<m->coords.size()?t:UINT32_MAX;
        m->normalIndices[i][k]=le(p+72)&&n<nn?n:UINT32_MAX;
    }
    return m;
}
Buffer encodeMesh(const MeshData& mesh){
    const size_t n=mesh.points.size(),q=mesh.normals.size(),t=mesh.triangles.size();
    auto u=mesh.coords.size();
    Buffer data(1508+24*(n+q)+8*u+76*t);
    auto p=data.data();
    storeLE(p,1);storeLE(p+4,1);storeLE(p+264,2);storeLE(p+268,0x88000040);
    storeLE(p+272,0x800000);storeLE(p+1032,1);storeLE(p+1036,UINT32_MAX);storeLE(p+1288,3);
    storeLE(p+1292,Id(n));storeLE(p+1296,Id(q));storeLE(p+1300,Id(t));storeLE(p+1304,Id(u));
    if(u)storeLE(p+1388,1);
    for(int k=0;k<3;k++){
        double pad=std::max(1.e-7,(mesh.high[k]-mesh.low[k])*.01);
        double lo=mesh.low[k]-pad,hi=mesh.high[k]+pad;
        std::memcpy(p+1308+8*k,&lo,8);std::memcpy(p+1332+8*k,&hi,8);
    }
    Basis unit{1,0,0,0,1,0,0,0,1};
    std::memcpy(p+284,unit.data(),96);
    p+=1508;std::memcpy(p,mesh.points.data(),n*24);p+=n*24;
    if(q){std::memcpy(p,mesh.normals.data(),q*24);p+=q*24;}
    if(u){std::memcpy(p,mesh.coords.data(),u*8);p+=u*8;}
    for(size_t i=0;i<t;++i,p+=76){
        auto uv=mesh.uvIndices.at(i);
        bool mapped=uv[0]<u&&uv[1]<u&&uv[2]<u;
        auto f=mesh.triangles[i],ni=mesh.normalIndices[i];
        auto& a=mesh.points[f[0]];
        auto normal=normalOf(diff(mesh.points[f[2]],a),diff(mesh.points[f[1]],a));
        std::memcpy(p,f.data(),12);std::memcpy(p+36,normal.data(),24);
        bool smooth=ni[0]<q&&ni[1]<q&&ni[2]<q;
        for(int k=0;k<3;k++){
            storeLE(p+12+4*k,smooth?ni[k]:0);
            storeLE(p+24+4*k,mapped?uv[k]:UINT32_MAX);
            storeLE(p+60+4*k,smooth?2:mapped?1:3);
        }
        storeLE(p+72,mapped?19:smooth?1:0);
    }
    return data;
}
}
