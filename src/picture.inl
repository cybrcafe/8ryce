// Picture textures are two linked BR7 records. The second row of an
// image pair describes its row stride, extent and display bounds.
namespace {
constexpr size_t maxPixels=64u*1024*1024;
std::optional<PictureMap> decodePicture(const Buffer& pic,const Buffer& packed,const Buffer& meta){
    auto* info=meta.data();
    if(packed.size()<64||std::memcmp(packed.data(),"arle",4)||be(info+8)!=4)return {};
    Id w=be(info+12),h=be(info+20),stride=be(info+16);
    if(!w||!h||w>32768||h>32768||stride!=4*w||Wide(w)*h>maxPixels)return {};
    PictureMap map;
    auto end=std::find(pic.begin()+8,pic.begin()+264,Byte(0));
    map.name.assign(pic.begin()+8,end);
    map.width=int(w);map.height=int(h);
    const size_t count=size_t(w)*h;
    map.pixels.resize(count);
    size_t off=64,out=0;
    while(off<packed.size()&&out<4*count){
        Byte tag=packed[off++];
        size_t n=tag&127,bytes=(tag&128)?n:1;
        if(!n||off+bytes>packed.size()||n>4*count-out)return {};
        for(size_t k=0;k<n;k++,out++){
            auto c=packed[off+((tag&128)?k:0)];
            auto& px=map.pixels[out%count];
            switch(out/count){
            case 0:px=Id(c)<<24;break;
            case 1:px|=Id(c)<<16;break;
            case 2:px|=Id(Byte(c+(px>>16)))<<8;break;
            case 3:px|=Byte(c+(px>>16));break;
            }
        }
        off+=bytes;
    }
    if(out!=4*count)return {};
    return map;
}
Buffer encodePicture(const PictureMap& map){
    Buffer dest(64),channel(map.pixels.size());
    std::memcpy(dest.data(),"arle",4);
    // Planar alpha, red, green-minus-red and blue-minus-red. Bound both
    // literal and repeated runs just as the 7.1 importer does.
    for(int plane=0;plane<4;plane++){
        for(size_t j=0;j<channel.size();j++){
            Id p=map.pixels[j];
            channel[j]=Byte(plane==0?p>>24:plane==1?p>>16:plane==2?(p>>8)-(p>>16):p-(p>>16));
        }
        auto run=[&](size_t i){
            size_t stop=i+1;
            while(stop<channel.size()&&stop-i<126&&channel[i]==channel[stop])++stop;
            return stop-i;
        };
        for(size_t i=0;i<channel.size();){
            auto n=run(i);
            if(n>=3){dest.push_back(Byte(n));dest.push_back(channel[i]);i+=n;}
            else{
                size_t first=i++;
                while(i<channel.size()&&i-first<126&&run(i)<3)i++;
                dest.push_back(Byte(128+i-first));
                dest.insert(dest.end(),channel.begin()+first,channel.begin()+i);
            }
        }
    }
    return dest;
}
PictureMap loadPictureFile(const fs::path& file){
    struct Session {
        ULONG_PTR token{};
        Session(){
            Gdiplus::GdiplusStartupInput options;
            demand(Gdiplus::GdiplusStartup(&token,&options,nullptr)==Gdiplus::Ok,"Bitmap service unavailable.");
        }
        ~Session(){Gdiplus::GdiplusShutdown(token);}
    } session;
    Gdiplus::Bitmap src(file.c_str(),FALSE);
    demand(src.GetLastStatus()==Gdiplus::Ok,"Cannot read picture. Use a local BMP, PNG, JPEG or TIFF.");
    auto w=src.GetWidth(),h=src.GetHeight();
    demand(w&&h&&w<=32768&&h<=32768&&Wide(w)*h<=maxPixels,"Picture exceeds the 64 megapixel limit.");
    PictureMap pic{file.stem().string().substr(0,240),int(w),int(h)};
    pic.pixels.resize(size_t(w)*h);
    Gdiplus::Rect area(0,0,w,h);Gdiplus::BitmapData bits{};
    demand(src.LockBits(&area,Gdiplus::ImageLockModeRead,PixelFormat32bppARGB,&bits)==Gdiplus::Ok,"Cannot decode bitmap pixels.");
    for(size_t y=0;y<h;y++)
        std::memcpy(pic.pixels.data()+y*w,static_cast<const Byte*>(bits.Scan0)+ptrdiff_t(y)*bits.Stride,4*w);
    src.UnlockBits(&bits);
    return pic;
}
}
Id Scene::addPicture(const fs::path& file){
    auto pic=loadPictureFile(file);
    for(auto& [id,p]:pictures)
        if(p.width==pic.width&&p.height==pic.height&&p.pixels==pic.pixels)return id;
    Buffer meta(80),link(636);
    auto m=meta.data(),p=link.data();
    std::memcpy(m,"imgeiv32",8);put(m+8,4);put(m+12,pic.width);put(m+16,4*pic.width);
    put(m+20,pic.height);put(m+40,pic.width);put(m+44,pic.height);
    Id raster=freshId(),key=freshId();
    std::memcpy(p+8,pic.name.data(),pic.name.size());
    storeLE(p,1);storeLE(p+4,1);storeLE(p+264,1);storeLE(p+268,2);storeLE(p+272,64);
    storeLE(p+352,0x3ff00000);storeLE(p+500,2);storeLE(p+504,raster);
    disk->extras.push_back({raster,key,encodePicture(pic),std::move(meta)});
    disk->extras.push_back({key,key,std::move(link)});
    pictures.emplace(key,std::move(pic));return key;
}
