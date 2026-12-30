// Wavefront OBJ. Import positions and corner normals in the same coordinate
// frame across parts. Only local sibling material libraries are considered.
bool Scene::importOBJ(const fs::path& path,const Scene& lib){
    demand(flat(),"Import requires a fully decoded document.");
    std::ifstream in(path);demand(bool(in),"Cannot open the selected OBJ");
    using Face=MeshData::Face;
    struct Part {std::string label,material;std::vector<Face> faces,normals,uv;};
    std::vector<Part> parts;
    std::vector<Vec> positions,normals;
    std::vector<MeshData::UV> coords;
    std::unordered_map<std::string,fs::path> bitmaps;
    auto localAsset=[&](std::string name)->fs::path{
        if(name.size()>=2&&name.front()=='"'&&name.back()=='"')name=name.substr(1,name.size()-2);
        fs::path rel=name;
        if(rel.empty()||rel.has_root_path()||name.find(':')!=name.npos)return {};
        auto file=path.parent_path();
        for(auto& component:rel){
            if(component=="..")return {};
            file/=component;
            auto attr=GetFileAttributesW(file.c_str());
            if(attr==INVALID_FILE_ATTRIBUTES||(attr&FILE_ATTRIBUTE_REPARSE_POINT))return {};
        }
        return fs::is_regular_file(file)?file:fs::path{};
    };
    std::unordered_map<std::string,Surface::Color> paint;
    std::string line,label="Mesh",material;
    auto index=[](std::string_view word,size_t count){
        int value=0;auto end=word.data()+word.size();
        auto parsed=std::from_chars(word.data(),end,value);
        auto k=value>0?std::int64_t(value)-1:std::int64_t(count)+value;
        demand(parsed.ec==std::errc{}&&parsed.ptr==end&&value&&k>=0&&size_t(k)<count,"Invalid OBJ vertex or normal index");
        return Id(k);
    };
    auto tail=[](std::istream& s){
        std::string v;std::getline(s>>std::ws,v);v.resize(v.find_last_not_of(" \t\r")+1);
        return v.substr(0,240);
    };
    size_t faces=0;
    while(std::getline(in,line)){
        auto comment=line.find('#');if(comment!=line.npos)line.resize(comment);
        std::istringstream src(line);std::string tag;if(!(src>>tag))continue;
        if(tag=="o"||tag=="g"){label=tail(src);if(label.empty())label="Mesh";}
        if(tag=="usemtl")material=tail(src);
        if(tag=="mtllib"){
            auto file=localAsset(tail(src));
            if(file.empty()||_wcsicmp(file.extension().c_str(),L".mtl"))continue;
            std::ifstream m(file);
            std::string key;
            while(std::getline(m,line)){
                auto hash=line.find('#');if(hash!=line.npos)line.resize(hash);
                std::istringstream row(line);if(!(row>>tag))continue;
                if(tag=="map_Kd"&&!key.empty()){
                    auto image=localAsset(tail(row));
                    demand(!image.empty(),"Cannot find map_Kd. Use a local bitmap beside the OBJ or in its subfolder.");
                    bitmaps[key]=image;
                }
                if(tag=="newmtl")key=tail(row);
                if(tag=="Kd"&&!key.empty()){
                    Surface::Color c{};if(row>>c[0]>>c[1]>>c[2]){
                        for(float& v:c)v=std::clamp(v,0.f,1.f);paint[key]=c;
                    }
                }
            }
        }else if(tag=="vt"){
            float u=0,v=0;demand(bool(src>>u>>v)&&std::abs(u)<=1.e6f&&std::abs(v)<=1.e6f,"Invalid texture coordinate");
            coords.push_back({u,1.f-v}); // Bryce stores top-down image coordinates
        }else if(tag=="v"||tag=="vn"){
            Vec v{};demand(bool(src>>v[0]>>v[1]>>v[2]),"Invalid OBJ coordinate");
            for(double d:v)demand(std::isfinite(d)&&std::abs(d)<1.e10,"OBJ coordinate out of range");
            v[0]=-v[0]; // OBJImport changes handedness on the X axis
            (tag=="v"?positions:normals).push_back(v);
        }else if(tag=="f"){
            if(parts.empty()||label!=parts.back().label||material!=parts.back().material)
                parts.push_back({label,material,{},{},{}});
            auto& part=parts.back();
            std::string w;std::vector<Id> p,n,t;
            while(src>>w){
                auto slash=w.find('/'),last=w.rfind('/');
                p.push_back(index(std::string_view(w).substr(0,slash),positions.size()));
                auto stop=last==slash?w.size():last;
                t.push_back(slash!=w.npos&&stop>slash+1?index(std::string_view(w).substr(slash+1,stop-slash-1),coords.size()):UINT32_MAX);
                n.push_back(last!=slash&&last+1<w.size()?index(std::string_view(w).substr(last+1),normals.size()):UINT32_MAX);
            }
            demand(p.size()>=3,"An OBJ face needs at least three vertices");
            if(p.size()>3&&p.front()==p.back()){p.pop_back();n.pop_back();t.pop_back();}
            auto triangle=[&](size_t a,size_t b,size_t c){
                demand(++faces<=8000000,"OBJ exceeds the triangle budget of this build.");
                part.faces.push_back({p[a],p[b],p[c]});part.normals.push_back({n[a],n[b],n[c]});
                part.uv.push_back({t[a],t[b],t[c]});
            };
            if(p.size()==3){triangle(0,1,2);continue;}
            // Project onto the dominant plane for concave caps. Retain
            // each corner's OBJ normal even when a vertex has more than one.
            Vec area{};
            for(size_t i=0;i<p.size();++i){
                auto a=diff(positions[p[i]],positions[p.front()]);
                auto b=diff(positions[p[(i+1)%p.size()]],positions[p.front()]);
                for(int j=0;j<3;j++)area[j]+=a[(j+1)%3]*b[(j+2)%3]-a[(j+2)%3]*b[(j+1)%3];
            }
            int axis=0;
            for(int j=1;j<3;j++)if(std::abs(area[j])>std::abs(area[axis]))axis=j;
            int x=(axis+1)%3,y=(axis+2)%3;
            if(area[axis]<0)std::swap(x,y);
            auto side=[&](size_t a,size_t b,size_t c){
                auto& u=positions[p[a]];auto& v=positions[p[b]];auto& w=positions[p[c]];
                return (v[x]-u[x])*(w[y]-u[y])-(v[y]-u[y])*(w[x]-u[x]);
            };
            bool convex=true;
            for(size_t i=0;i<p.size();i++)if(side(i,(i+1)%p.size(),(i+2)%p.size())<0){convex=false;break;}
            if(convex){for(size_t i=2;i<p.size();++i)triangle(0,i-1,i);continue;}
            demand(p.size()<=4096,"Triangulate very large concave polygons before importing.");
            std::vector<size_t> ring;
            for(size_t j=0;j<p.size();j++)ring.push_back(j);
            while(ring.size()>3){
                bool ok=false;
                for(size_t i=0;i<ring.size();i++){
                    auto a=ring[(i+ring.size()-1)%ring.size()],b=ring[i],c=ring[(i+1)%ring.size()];
                    if(side(a,b,c)<=0)continue;
                    bool blocked=false;
                    for(auto j:ring)if(j!=a&&j!=b&&j!=c&&side(a,b,j)>=0&&side(b,c,j)>=0&&side(c,a,j)>=0){
                        blocked=true;break;
                    }
                    if(blocked)continue;
                    triangle(a,b,c);ring.erase(ring.begin()+i);ok=true;break;
                }
                demand(ok,"An OBJ polygon is degenerate or self-intersecting. Triangulate it before import.");
            }
            triangle(ring[0],ring[1],ring[2]);
        }
    }
    demand(faces>0&&!in.bad(),"No readable polygon faces in this OBJ");
    Vec lo=positions.front(),hi=lo;
    for(auto& v:positions)for(int j=0;j<3;++j){lo[j]=std::min(lo[j],v[j]);hi[j]=std::max(hi[j],v[j]);}
    Vec center{};double spanSize=0;
    for(int j=0;j<3;j++){center[j]=(hi[j]+lo[j])*.5;spanSize=std::max(spanSize,hi[j]-lo[j]);}
    demand(spanSize>1.e-9,"Degenerate OBJ bounds");
    // Keep the imported model at its native scale, centered at Bryce's creation point.
    Vec location{0,3,0};
    SceneObject::Children children;
    std::unordered_map<std::string,Id> palette;
    auto sphere=std::find_if(lib.objects.begin(),lib.objects.end(),[](auto& o){return o.kind=="sphr";});
    demand(sphere!=lib.objects.end(),"Missing Primitives.br7");
    for(auto& part:parts){
        auto mesh=std::make_shared<MeshData>();
        std::unordered_map<Id,Id> pmap,nmap;
        for(auto& f:part.faces)for(auto& v:f){
            if(!pmap.contains(v)){
                pmap[v]=Id(mesh->points.size());auto value=diff(positions[v],center);
                mesh->points.push_back(value);
            }
            v=pmap.at(v);
        }
        for(auto& f:part.normals)for(auto& v:f)if(v!=UINT32_MAX){
            if(!nmap.contains(v)){nmap[v]=Id(mesh->normals.size());mesh->normals.push_back(normals[v]);}
            v=nmap.at(v);
        }
        std::unordered_map<Id,Id> tmap;
        for(auto& f:part.uv){
            if(f[0]==UINT32_MAX||f[1]==UINT32_MAX||f[2]==UINT32_MAX){f.fill(UINT32_MAX);continue;}
            for(auto& v:f){
                if(!tmap.contains(v)){tmap[v]=Id(mesh->coords.size());mesh->coords.push_back(coords[v]);}
                v=tmap.at(v);
            }
        }
        mesh->uvIndices=std::move(part.uv);
        mesh->triangles=std::move(part.faces);mesh->normalIndices=std::move(part.normals);
        meshBounds(*mesh);
        SceneObject o{};o.kind="tmsh";o.id=freshId();o.name=uniqueName(part.label);
        o.pose=o.local=identity13;
        for(int j=0;j<3;++j){
            double localCenter=(mesh->low[j]+mesh->high[j])*.5;
            for(auto& v:mesh->points)v[j]-=localCenter;
            o.pose[j+9]=location[j]+localCenter;
        }
        meshBounds(*mesh);o.original=o.pose;
        o.mesh=mesh;o.prototype=std::make_shared<Buffer>(encodeMesh(*mesh));
        if(!palette.contains(part.material)){
            auto raw=lib.disk->block(sphere->material).unpack(lib.disk->source.data);
            auto name=part.material.empty()?std::string("Mesh material"):part.material;
            std::fill_n(raw.data()+8,256,Byte(0));std::copy(name.begin(),name.end(),raw.begin()+8);
            if(paint.contains(part.material))std::memcpy(raw.data()+300,paint.at(part.material).data(),12);
            if(bitmaps.contains(part.material)){
                auto key=addPicture(bitmaps.at(part.material));
                auto p=raw.data()+272;
                std::fill_n(p,28,Byte(0));std::memcpy(p,"xtcp",4);storeLE(p+4,key);
                storeLE(p+24,0x10000000);raw[268]|=0x40;
                float diffuse=1.f;std::memcpy(raw.data()+580,&diffuse,4);
            }
            auto id=freshId();palette[part.material]=id;
            materials.push_back({id,name,readSurface(raw)});disk->extras.push_back({id,id,std::move(raw)});
        }
        o.material=palette.at(part.material);
        children.push_back(std::move(o));
    }
    if(children.size()==1)return commit(objects.size(),{},children.front());
    Id key;do{key=freshId();}while(disk->byId.contains(key+1));
    return commit(objects.size(),{},containerObject(key,uniqueName("Group"),std::move(children),location));
}
