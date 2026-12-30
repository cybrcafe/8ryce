// Group transforms are composed once per render strip. Leaf numbers
// drive the existing surface, texture, light and optical passes.
struct GeometryBatch {
    using F=preview::F;
    SceneObject::Children shapes;
    struct Term {int leaf,op;};
    using Expression=std::vector<Term>;
    std::vector<Expression> programs;
    std::vector<int> address;
    int groups=0;
    bool complex=false;
    static void combine(Expression& a,Expression b,int op){
        if(b.empty())return;
        if(a.empty()){a=std::move(b);return;}
        a.insert(a.end(),b.begin(),b.end());a.push_back({-1,op});
    }
    Expression descend(SceneObject o,int depth){
        if(depth>32)throw std::runtime_error("Maximum group depth exceeded");
        if(!o.children){
            complex|=bool(o.mesh);
            int index=int(shapes.size());shapes.push_back(std::move(o));
            return {{index,0}};
        }
        ++groups;complex=true;
        Expression positive,negative,intersection;
        auto pose=composePose(o.pose,o.local);
        for(auto c:*o.children){
            c.pose=composePose(pose,c.pose);
            Id role=c.role;
            auto e=descend(std::move(c),depth+1);
            if(role==8)combine(positive,std::move(e),1);
            else if(role==16)combine(negative,std::move(e),1);
            else if(role==32)combine(intersection,std::move(e),2);
            // Neutral members remain independent even in a negative group.
            else if(e.size()>1)programs.push_back(std::move(e));
        }
        combine(positive,std::move(intersection),2);
        if(!positive.empty())combine(positive,std::move(negative),3);
        return positive;
    }
    explicit GeometryBatch(const Scene& scene){
        for(auto& item:scene.shapes()){
            auto e=descend(item,0);
            if(e.size()>1)programs.push_back(std::move(e));
        }
        for(auto& o:shapes)if(auto m=scene.findMaterial(o.material))
            complex|=scene.pictures.contains(m->surface.colorSource[0]);
        address.resize(shapes.size(),-1);
    }
    // Nodes are depth first. An internal node stores the number of float4
    // pairs to skip on a miss. Leaves store up to six triangles. No GPU stack.
    static void packMesh(std::vector<F>& out,const MeshData& m){
        using V=MeshData::Vec;
        std::vector<Id> order(m.triangles.size());
        std::iota(order.begin(),order.end(),0u);
        auto vec=[](V a,float w=0.f){return F{float(a[0]),float(a[1]),float(a[2]),w};};
        auto emit=[&](auto&& self,size_t first,size_t stop)->void{
            V lo=m.high,hi=m.low;
            for(size_t i=first;i<stop;++i)for(Id p:m.triangles[order[i]])
                for(int k=0;k<3;k++){lo[k]=std::min(lo[k],m.points[p][k]);hi[k]=std::max(hi[k],m.points[p][k]);}
            size_t node=out.size();out.push_back(vec(lo));out.push_back(vec(hi));
            if(stop-first>6){
                int axis=0;
                for(int k=1;k<3;k++)if(hi[k]-lo[k]>hi[axis]-lo[axis])axis=k;
                auto center=[&](Id f){
                    auto t=m.triangles[f];return m.points[t[0]][axis]+m.points[t[1]][axis]+m.points[t[2]][axis];
                };
                size_t mid=(first+stop)/2;
                std::nth_element(order.begin()+first,order.begin()+mid,order.begin()+stop,[&](Id a,Id b){return center(a)<center(b);});
                self(self,first,mid);self(self,mid,stop);
            }else{
                out[node+1].w=float(stop-first);
                for(size_t i=first;i<stop;++i){
                    Id f=order[i];auto t=m.triangles[f],n=m.normalIndices[f];
                    bool smooth=n[0]<m.normals.size()&&n[1]<m.normals.size()&&n[2]<m.normals.size();
                    for(auto v:t)out.push_back(vec(m.points[v],smooth?1.f:0.f));
                    for(auto v:n)out.push_back(smooth?vec(m.normals[v]):F{});
                    auto uv=m.uvIndices[f];
                    if(uv[0]<m.coords.size()&&uv[1]<m.coords.size()&&uv[2]<m.coords.size()){
                        auto a=m.coords[uv[0]],b=m.coords[uv[1]],c=m.coords[uv[2]];
                        out.push_back({a[0],a[1],b[0],b[1]});
                        out.push_back({c[0],c[1],1,0});
                    }else{out.push_back({});out.push_back({});}
                }
            }
            out[node].w=float((out.size()-node)/2);
        };
        emit(emit,0,order.size());
    }
    void finish(preview::Packets& packets,const Scene& scene){
        auto& a=packets.optics;packets.objectCount=int(a.size()/10);
        packets.groups=groups;
        if(!complex||a.empty())return;
        for(auto& e:programs){
            int size=0;
            bool valid=true;
            for(auto t:e){
                size+=t.op?-1:1;
                if(size>36)throw std::runtime_error("Boolean expression is too deeply nested");
                if(t.op)continue;
                if(address[t.leaf]<0){valid=false;break;}
            }
            if(!valid)throw std::runtime_error("Boolean operations require supported closed solids");
            ++packets.booleans;
            float start=float(a.size());
            a.push_back({float(e.size()),0,0,0});
            for(auto t:e){
                if(t.op){a.push_back({-1,float(t.op),0,0});continue;}
                int j=address[t.leaf];
                a[10*j+9].w=start;
                a.push_back({float(j),0,0,0});
            }
        }
        // Store four immutable RGB24 texels per packet. Each 24-bit integer
        // is exactly representable in an OpenCL float. Reuse shared images.
        std::unordered_map<Id,float> pages;
        for(size_t i=0;i<shapes.size();i++){
            int j=address[i];if(j<0)continue;
            auto m=scene.findMaterial(shapes[i].material);if(!m)continue;
            Id id=m->surface.colorSource[0];if(!scene.pictures.contains(id))continue;
            if(!pages.contains(id)){
                auto& img=scene.pictures.at(id);
                if(a.size()>=16777216)throw std::runtime_error("Bitmap address limit exceeded");
                pages[id]=float(a.size());
                a.push_back({float(img.width),float(img.height),packets.smoothMaps?1.f:0.f,0});
                auto rgb=[&](size_t k){return k<img.pixels.size()?float(img.pixels[k]&0xffffffu):0.f;};
                for(size_t k=0;k<img.pixels.size();k+=4)a.push_back({rgb(k),rgb(k+1),rgb(k+2),rgb(k+3)});
                ++packets.pictures;
            }
            a[10*j+7].w=pages.at(id);
            if(auto mesh=shapes[i].mesh)for(auto& f:mesh->uvIndices)
                if(f[0]<mesh->coords.size()&&f[1]<mesh->coords.size()&&f[2]<mesh->coords.size())++packets.uvFaces;
        }
        std::unordered_map<const MeshData*,float> offsets;
        for(size_t i=0;i<shapes.size();i++)if(auto m=shapes[i].mesh){
            int j=address[i];if(j<0)continue;
            if(!offsets.contains(m.get())){
                if(a.size()>=16777216||m->triangles.size()>4000000)
                    throw std::runtime_error("Mesh exceeds this build's GPU geometry address limit");
                offsets[m.get()]=float(a.size());packMesh(a,*m);
            }
            a[10*j+9].z=offsets.at(m.get());
            packets.triangles+=m->triangles.size();++packets.meshes;
        }
    }
};
