#pragma once
#include "resource.hpp"
#include <memory>
namespace bryce::preview {
struct F { float x,y,z,w; };
static_assert(sizeof(F)==16);
inline constexpr size_t mediumStride=96;
struct Packets {
    // Four float4 values per surface sample and blocker, eight per light.
    std::vector<F> samples,lights,blocks;
    std::vector<F> optics; // ten records per primitive with world and material data
    int reflectivePlanes=0,mirrors=0,objectCount=0,groups=0,booleans=0,meshes=0;
    size_t triangles=0,uvFaces=0,pictures=0;
    bool smoothMaps=false;
    std::vector<Id> pathColors; // Three resolved colors and the specular swatch
    // Each terrain is a center and three rows of its inverse transform.
    using Grid=std::vector<std::uint16_t>;
    std::vector<F> fields;
    std::vector<std::shared_ptr<const Grid>> maps;
    std::array<F,3> daylight{};
    std::vector<F> sky; // camera, atmosphere and two procedural layers
    std::vector<float> ranges; // primary depth after compositing all geometry
    bool firstBand=true;
    int hitStride=2; // 2 for base geometry, 18 for multi-bounce optics
    std::vector<F> trace(const std::array<F,6>& camera,int width,int height,bool hardware)const;
    void apply(std::span<Id> rgb,bool hardware,std::span<const F> hits)const;
};
std::string info();
// A replay handle expires as soon as another pass uses the GPU.
std::uint64_t playbackHandle();
bool playback(std::uint64_t handle,double seconds,std::span<Id> frame);
}
