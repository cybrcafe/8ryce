// Local Bryce 7 material libraries contain earlier v1 material records.
// Import the static, single-source channels only. Animation IDs in the
// preset tail belong to that library, so never write them into a BR7.
void Scene::loadVolumes(const fs::path& folder){
    if(atmosphereLoaded||!flat())return;
    for(auto file:{"Planes-Volume.mat","Clouds-Volume.mat"}){
        auto path=folder/file;
        if(!fs::is_regular_file(path))continue;
        Composite lib(path);
        for(const auto& rec:lib.records("C3dBaseMaterial")){
            auto legacy=rec.payload;
            if(legacy.size()!=976||le(legacy.data()+264)!=1||!(le(legacy.data()+268)&0x100u))continue;
            std::string name(legacy.begin()+8,std::find(legacy.begin()+8,legacy.begin()+264,Byte(0)));
            while(!name.empty()&&(name.back()=='\t'||name.back()==' '))name.pop_back();
            if(name.empty()||name.size()>=256)continue;
            if(std::any_of(materials.begin(),materials.end(),[&](auto& m){return m.surface.volume&&m.name==name;}))continue;
            Buffer data(1288);
            std::copy_n(legacy.begin(),792,data.begin());
            // Displacement was added ahead of metallic and base density.
            std::copy_n(legacy.begin()+792,108,data.begin()+832);
            storeLE(data.data()+264,3);
            std::fill(data.begin()+8,data.begin()+264,Byte(0));
            std::copy(name.begin(),name.end(),data.begin()+8);
            bool ok=true;Id base=freshId();
            std::unordered_map<Id,Id> cloned;
            std::vector<Storage::Extra> links;
            for(auto offset:{272,328,384,440,496,552,592,632,672,712,752,792,832,872}){
                Byte* p=data.data()+offset;
                if(!le(p+24)){std::fill_n(p,28,Byte(0));continue;}
                if(std::memcmp(p,"xtrb",4)||le(p+24)!=0x10000000u||
                   std::any_of(p+8,p+24,[](Byte b){return b!=0;})){ok=false;break;}
                auto key=le(p+4);
                if(!cloned.contains(key)){
                    auto entry=lib.find("C3dTexture",key);
                    if(!entry){ok=false;break;}
                    auto tex=Texture::fromPreset(entry->payload);
                    if(!tex.valid()){ok=false;break;}
                    Id id=freshId();cloned[key]=id;
                    links.push_back({id,base,Buffer(tex.raw.begin(),tex.raw.end())});
                }
                storeLE(p+4,cloned.at(key));
            }
            if(!ok)continue;
            auto finish=readSurface(data);
            for(auto& link:links)disk->extras.push_back(std::move(link));
            disk->extras.push_back({base,base,std::move(data)});
            materials.push_back({base,name,finish});
            readLinks(finish);
        }
    }
    atmosphereLoaded=true;
}
