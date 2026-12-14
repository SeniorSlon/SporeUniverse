#pragma once
#include <algorithm>
#include <cmath>

namespace work_party {
// Three gatherers leave, pick up the load and reach town together. Between
// those stops they walk in staggered file; porters use the same formation.
inline float lane(int member){return (member%3-1)*.043f;}
inline float distance(float progress,int member){
    progress=std::clamp(progress,0.f,1.f);
    return progress+.063f*float(member%3-1)*std::sin(3.14159265f*progress);
}
}
