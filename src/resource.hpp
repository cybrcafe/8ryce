#pragma once
// Private x64 port. Independently implemented from the on-disk resource layout.
#include <cstddef>
#include <cstdint>
#include <array>
#include <filesystem>
#include <span>
#include <string>
#include <vector>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace bryce {
static_assert(sizeof(void*) == 8, "This target is x64 only");
using Byte = std::uint8_t;
using Bytes = std::span<const Byte>;
using Id = std::uint32_t;

struct Record {
    Id id;
    std::string name;
    Bytes payload, info;
};

struct Image {
    int width{},height{};
    // 0xAARRGGBB. Little-endian Windows DIBs see BGRA bytes.
    std::vector<std::uint32_t> pixels;
    static Image decode(const Record&);
    void draw(const Image& layer,int x,int y);
};

struct Rect {
    int left{},top{},right{},bottom{};
    int width()const{return right-left;}
    int height()const{return bottom-top;}
    bool contains(int x,int y)const{return left<=x&&x<right&&top<=y&&y<bottom;}
};

struct Element {
    Id id;
    std::string name;
    Rect bounds;
    std::vector<std::string> images;
    std::uint32_t flags;
};

class Composite final {
    std::vector<Byte> file;
    std::vector<std::vector<Byte>> chains;
    std::unordered_map<std::string,std::vector<Record>> types;
public:
    explicit Composite(const std::filesystem::path&);
    Composite(const Composite&)=delete;
    Composite& operator=(const Composite&)=delete;
    const std::vector<Record>& records(const std::string& type)const;
    const Record* find(const std::string& type,Id id)const;
    std::vector<Element> elements(Id group=0)const;
    std::size_t count()const;
};

struct Handle {
    std::string name,hover,pressed;
};
struct Control {
    Id id;
    std::string name;
    Rect bounds;
    std::string normal,highlight,pressed;
    // The first byte plane of a few Edit images is a handle index.
    std::vector<Byte> pickMap;
    std::vector<Handle> handles;
    // Alternative frames for multi-state widgets. Fog uses a 6 by 12 grid.
    std::vector<std::string> frames;
    int columns=0,current=0;
};
struct Action {
    Id id{};
    std::string name,detail;
    int column=0,row=0;
};
class Palette {
    std::unordered_map<std::string,Image> images;
    Image base;
    std::vector<Control> controls;
    int hot=-1,down=-1;
    int hoverPart=-1,downPart=-1;
    int startX=0,startY=0,startFrame=0;
    int hit(int x,int y,int& part)const;
    int draggedFrame(int x,int y)const;
public:
    explicit Palette(const std::filesystem::path&);
    const auto& items()const{return controls;}
    int width()const{return base.width;}
    int height()const{return base.height;}
    bool setFrame(Id element,int column,int row=0);
    std::string_view capturedHandle()const;
    bool move(int x,int y);
    bool press(int x,int y);
    bool cancel();
    bool release(int x,int y,Action& result,bool dragHandles=false);
    Image compose()const;
};
}
