// Group membership is immutable across revisions. Transform gestures only
// change the root, so undo keeps a shared mesh instead of copying triangles.
namespace {
constexpr Basis identity13{1,0,0,0,1,0,0,0,1};
SceneObject containerObject(Id id,std::string name,SceneObject::Children children,Vec center){
    SceneObject g{};g.id=id;g.kind="grou";g.name=std::move(name);
    g.local=g.pose=identity13;
    for(int j=0;j<3;++j){
        g.pose[9+j]=center[j];
        for(auto& child:children)child.pose[9+j]-=center[j];
    }
    g.original=g.pose;
    g.children=std::make_shared<SceneObject::Children>(std::move(children));
    auto raw=std::make_shared<Buffer>(1292);
    auto p=raw->data();
    storeLE(p,1);storeLE(p+4,1);storeLE(p+264,2);storeLE(p+268,0x88000040);
    storeLE(p+272,0x04020000);storeLE(p+1036,UINT32_MAX);storeLE(p+1288,1);
    std::memcpy(p+284,g.local.data(),96);
    g.prototype=raw;return g;
}
}
bool Scene::markedAt(size_t i)const{
    return selection&&(selected==i||std::find(marked.begin(),marked.end(),objects.at(i).id)!=marked.end());
}
void Scene::toggle(size_t i){
    if(i>=objects.size())return;
    if(!selection){select(i);return;}
    if(i==selected){
        if(marked.empty()){selection=false;return;}
        auto key=marked.back();marked.pop_back();
        for(size_t k=0;k<objects.size();++k)if(objects[k].id==key)selected=k;
    }else{
        auto item=std::find(marked.begin(),marked.end(),objects[i].id);
        if(item!=marked.end())marked.erase(item);
        else {marked.push_back(objects[selected].id);selected=i;}
    }
}
bool Scene::replaceList(SceneObject::Children list,size_t choice){
    demand(flat(),"This BR7 contains unsupported records. Group editing is disabled.");
    Change c{};c.index=choice;c.prior=selected;c.hadSelection=selection;
    c.from=version;c.to=++sequence;
    c.oldList=std::make_shared<SceneObject::Children>(objects);
    c.newList=std::make_shared<SceneObject::Children>(std::move(list));
    old.push_back(std::move(c));restore(old.back(),true);
    if(old.size()>512)old.pop_front();next.clear();return true;
}
bool Scene::group(){
    demand(selection&&!marked.empty(),"Shift-click at least two objects to group them.");
    SceneObject::Children list,members;
    Vec low{1.e30,1.e30,1.e30},high{-1.e30,-1.e30,-1.e30};
    for(size_t i=0;i<objects.size();++i){
        auto& o=objects[i];
        if(!markedAt(i)){list.push_back(o);continue;}
        members.push_back(o);
        for(int j=0;j<3;++j){
            low[j]=std::min(low[j],o.pose[j+9]);high[j]=std::max(high[j],o.pose[j+9]);
        }
    }
    for(int j=0;j<3;j++)low[j]=(low[j]+high[j])*.5;
    Id key;do{key=freshId();}while(disk->byId.contains(key+1));
    size_t choice=list.size();
    list.push_back(containerObject(key,uniqueName("Group"),std::move(members),low));
    return replaceList(std::move(list),choice);
}
bool Scene::ungroup(){
    demand(selection&&active().children,"Select a group to ungroup it.");
    auto list=objects;auto& parent=active();auto parts=*parent.children;
    for(auto& c:parts)c.pose=composePose(composePose(parent.pose,parent.local),c.pose);
    list.erase(list.begin()+selected);
    list.insert(list.begin()+selected,parts.begin(),parts.end());
    bool ok=replaceList(std::move(list),selected);
    for(size_t j=1;j<parts.size();j++)marked.push_back(parts[j].id);
    return ok;
}
bool Scene::booleanRole(Id role){
    demand(selection,"Select the objects first.");
    auto list=objects;
    for(size_t i=0;i<list.size();i++)if(markedAt(i)){
        auto& o=list[i];
        demand(!o.lamp&&!o.side&&o.kind!="plne"&&o.kind!="slab"&&o.kind!="circ"&&o.kind!="sqre",
               "Use closed solid shapes or groups for Boolean operations.");
        o.role=role;
    }
    auto keep=marked;
    auto ok=replaceList(std::move(list),selected);marked=std::move(keep);return ok;
}
#include "objimport.inl"
