#include "resource.hpp"
#include <algorithm>
#include <fstream>
#include <unordered_set>
#include <bit>
#include <limits>

namespace bryce {
namespace {
void check(bool good,const char* error){if(!good)throw std::runtime_error(error);}
Bytes part(Bytes b,size_t start,size_t len) {
    check(start<=b.size() && len<=b.size()-start,"Resource range outside its parent");
    return b.subspan(start,len);
}
Id be(Bytes b,size_t at){
    Bytes v=part(b,at,4);
    return (Id(v[0])<<24)|(Id(v[1])<<16)|(Id(v[2])<<8)|v[3];
}
int coord(Bytes b,size_t at) {
    int n=std::bit_cast<std::int32_t>(be(b,at));
    check(n>=-1000000 && n<=1000000,"Unsupported element coordinate");
    return n;
}
std::string text(Bytes b,size_t at,size_t cap) {
    auto bytes=part(b,at,cap);
    return std::string(bytes.begin(),std::find(bytes.begin(),bytes.end(),Byte(0)));
}
bool starts(Bytes b,std::string_view s){
    return b.size()>=s.size() && std::equal(s.begin(),s.end(),b.begin());
}
struct Slots {
    std::vector<Bytes> values;
    Bytes at(size_t i)const{
        check(i<values.size(),"Unknown resource slot");
        return values[i];
    }
    Slots(Bytes raw,std::vector<std::vector<Byte>>& chains) {
        size_t combined=0;
        // A CCmFile directory is a chain of 12-byte slot descriptors.
        // Each nonempty slot points at a second header before the actual record.
        size_t page=be(raw,592);
        std::unordered_set<size_t> visited;
        while(page){
            check(visited.insert(page).second,"Repeated directory page");
            auto head=part(raw,page,12);
            size_t bytes=be(head,4);
            check(bytes%12==0 && be(head,0)==bytes+12 && bytes/12+values.size()<=1000000,"Invalid slot table");
            auto table=part(raw,page+12,bytes);
            for(size_t k=0;k<bytes;k+=12){
                size_t n=be(table,k+4),pos=be(table,k+8);
                if(!n){values.emplace_back();continue;}
                auto h=part(raw,pos,12);
                if(be(h,4)==n&&!be(h,8)){
                    check(be(h,0)==n+12,"Invalid resource length");
                    values.push_back(part(raw,pos+12,n));
                    continue;
                }
                // BRT descriptions may be split into multiple extents.
                // Keep the joined data alive for the Composite's record views.
                check(n<=raw.size()-combined,"Oversized resource chain");
                combined+=n;
                auto& buffer=chains.emplace_back();buffer.reserve(n);
                std::unordered_set<size_t> seen;
                while(pos){
                    check(seen.insert(pos).second&&seen.size()<=65536,"Repeated resource extent");
                    auto extent=part(raw,pos,12);
                    size_t used=be(extent,4);
                    check(used&&used<=n-buffer.size()&&be(extent,0)==used+12,"Bad resource extent");
                    auto bytesPart=part(raw,pos+12,used);
                    buffer.insert(buffer.end(),bytesPart.begin(),bytesPart.end());
                    pos=be(extent,8);
                }
                check(buffer.size()==n,"Incomplete resource chain");
                values.emplace_back(buffer);
            }
            page=be(head,8);
        }
    }
    Bytes rows(Id body,Id meta,size_t stride)const{
        auto info=at(meta);
        check(be(info,0)==stride,"Unrecognized record stride");
        size_t num=be(info,12);
        check(num<=be(info,4),"Record count exceeds slot capacity");
        return part(at(body),0,num*stride);
    }
};
}
Composite::Composite(const std::filesystem::path& path){
    std::ifstream f(path,std::ios::binary|std::ios::ate);
    auto bytes=f.tellg();
    check(bytes>=656 && bytes<=std::streamoff(512)*1024*1024,"Invalid or missing resource container");
    file.resize(static_cast<size_t>(bytes));
    f.seekg(0);
    check(bool(f.read(reinterpret_cast<char*>(file.data()),static_cast<std::streamsize>(file.size()))),"Short resource file read");
    check(starts(Bytes(file).subspan(512),"Resource Composite File"),"Unsupported composite signature");
    Slots slots(file,chains);
    auto root=slots.rows(16,17,32);
    for(size_t r=0;r<root.size();r+=32){
        auto kind=text(root,r,16);
        auto entries=slots.rows(be(root,r+16),be(root,r+20),60);
        auto& group=types[kind];
        for(size_t j=0;j<entries.size();j+=60){
            group.push_back({be(entries,j),text(entries,j+12,32),
                slots.at(be(entries,j+4)),slots.at(be(entries,j+8))});
        }
    }
}
const std::vector<Record>& Composite::records(const std::string& key)const{
    static const std::vector<Record> empty;
    auto it=types.find(key);return it==types.end()?empty:it->second;
}
const Record* Composite::find(const std::string& type,Id id)const{
    for(const auto& row:records(type))if(row.id==id)return &row;
    return nullptr;
}
size_t Composite::count()const{
    size_t n=0;for(const auto& group:types)n+=group.second.size();return n;
}
std::vector<Element> Composite::elements(Id group)const{
    std::vector<Element> result;
    const Record* set=find("eset",group);
    if(!set)return result;
    auto data=set->payload;
    check(starts(data,"eset0100"),"Unknown element set format");
    auto refs=part(data,76,size_t(be(data,72))*80);
    for(size_t i=0;i<refs.size();i+=80){
        auto name=text(refs,i+20,32);
        const auto& candidates=records("elem");
        auto r=std::find_if(candidates.begin(),candidates.end(),[&](const Record& e){return e.name==name;});
        if(r==candidates.end()||!starts(r->payload,"elem0100")||r->payload.size()<472)continue;
        auto b=r->payload;
        Element e{r->id,r->name,{coord(b,388),coord(b,384),coord(b,396),coord(b,392)},{},be(b,468)};
        if(auto seq=find("ixim",r->id);seq && starts(seq->payload,"ixim0100")){
            for(size_t a=28;a+36<=seq->payload.size();a+=40){
                auto label=text(seq->payload,a,32);
                e.images.push_back(label);
            }
        }
        result.push_back(std::move(e));
    }
    return result;
}

Image Image::decode(const Record& record){
    auto h=record.info;auto bytes=record.payload;
    check(starts(h,"imgeiv32") && be(h,8)==4 && starts(bytes,"arle") && bytes.size()>=64,"Unknown image encoding");
    size_t w=be(h,12),height=be(h,20),pixels=w*height;
    check(w && height && w<=32768 && height<=32768 && pixels<=67108864 && be(h,16)==4*w,"Invalid ARGB dimensions");
    // ARLE uses a high bit for literal packets. The four channels are planar,
    // and two are differences from red, in byte arithmetic.
    std::vector<Byte> planes(4*pixels);
    size_t write=0;
    for(size_t read=64;read<bytes.size();){
        Byte tag=bytes[read++];
        size_t count=tag&127;
        check(count && count<=planes.size()-write,"Invalid ARLE count");
        if(tag&128){
            auto literal=part(bytes,read,count);
            std::copy(literal.begin(),literal.end(),planes.data()+write);read+=count;
        }else{
            check(read<bytes.size(),"Missing ARLE byte");
            std::fill_n(planes.data()+write,count,bytes[read++]);
        }
        write+=count;
    }
    check(write==planes.size(),"Incomplete image planes");
    Image image{int(w),int(height),{}};
    image.pixels.resize(pixels);
    for(size_t i=0;i<pixels;i++){
        Id a=planes[i],r=planes[pixels+i];
        Id g=(r+planes[2*pixels+i])&255,b=(r+planes[3*pixels+i])&255;
        image.pixels[i]=(a<<24)|(r<<16)|(g<<8)|b;
    }
    return image;
}
void Image::draw(const Image& layer,int x,int y){
    for(int v=std::max(-y,0);v<std::min(height-y,layer.height);++v){
        for(int u=std::max(-x,0);u<std::min(width-x,layer.width);++u){
            Id color=layer.pixels[size_t(v)*layer.width+u];
            auto& dst=pixels[size_t(v+y)*width+u+x];
            Id a=color>>24;
            if(a==255){dst=color;continue;}
            if(a==0)continue;
            Id out=0xff000000;
            for(int s:{0,8,16})out|=((a*((color>>s)&255)+(255-a)*((dst>>s)&255)+127)/255)<<s;
            dst=out;
        }
    }
}
}
