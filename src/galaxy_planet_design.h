#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <istream>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace galaxy_planet_design {
enum class Terrain { Continents, Archipelago, Mountains, Desert };
enum class Tool { Raise, Lower, Smooth };
inline constexpr size_t maxBrushes=96;
inline constexpr float minBrushRadius=.045f,maxBrushRadius=.65f;

struct Brush {
    float x,y,z,radius,strength;
    Tool tool;
};
struct Design {
    std::wstring name;
    Terrain terrain=Terrain::Continents;
    float temperature=.5f,atmosphere=.5f,water=.45f,orbit=.25f;
    std::vector<Brush> brushes;
};

inline bool normalized(float value){return value>=0.f && value<=1.f;}
inline bool valid(const Brush& brush){
    const float length2=brush.x*brush.x+brush.y*brush.y+brush.z*brush.z;
    return std::abs(length2-1.f)<.02f && brush.radius>=minBrushRadius && brush.radius<=maxBrushRadius &&
        normalized(brush.strength) && unsigned(brush.tool)<=unsigned(Tool::Smooth);
}
inline bool valid(const Design& design){
    return unsigned(design.terrain)<=unsigned(Terrain::Desert) && normalized(design.temperature) &&
        normalized(design.atmosphere) && normalized(design.water) && normalized(design.orbit) &&
        design.brushes.size()<=maxBrushes &&
        std::all_of(design.brushes.begin(),design.brushes.end(),[](const auto& brush){return valid(brush);});
}
inline bool addBrush(Design& design,const Brush& brush){
    if(design.brushes.size()>=maxBrushes || !valid(brush))return false;
    design.brushes.push_back(brush);
    return true;
}
inline void write(std::ostream& out,const Design& design){
    out<<' '<<unsigned(design.terrain)<<' '<<design.temperature<<' '<<design.atmosphere<<' '<<design.water<<' '
       <<design.orbit<<' '<<design.brushes.size();
    for(const auto& brush:design.brushes)
        out<<' '<<brush.x<<' '<<brush.y<<' '<<brush.z<<' '<<brush.radius<<' '<<brush.strength<<' '<<unsigned(brush.tool);
}
inline bool read(std::istream& in,Design& design){
    Design loaded;
    unsigned terrain,count;
    if(!(in>>terrain>>loaded.temperature>>loaded.atmosphere>>loaded.water>>loaded.orbit>>count) ||
       terrain>unsigned(Terrain::Desert) || count>maxBrushes)return false;
    loaded.terrain=Terrain(terrain);
    for(unsigned i=0;i<count;++i){
        Brush brush{};
        unsigned tool;
        if(!(in>>brush.x>>brush.y>>brush.z>>brush.radius>>brush.strength>>tool) || tool>unsigned(Tool::Smooth))
            return false;
        brush.tool=Tool(tool);
        if(!addBrush(loaded,brush))return false;
    }
    if(!valid(loaded))return false;
    design=std::move(loaded);
    return true;
}
}
