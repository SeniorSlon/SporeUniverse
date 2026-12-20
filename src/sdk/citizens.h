#pragma once

namespace Simulator { class cStarRecord; }
namespace spore_sdk {
// The pinned SDK exposes the citizen key but no resolver for a missing profile.
bool resolveCitizenProfile(Simulator::cStarRecord& star);

template<class Star,class Manager,class Level,class Resolve>
bool prepareNativeCitizens(Star& star,Manager& manager,Level firstSettlement,Resolve resolve){
    if(star.mCitizenSpeciesKey.instanceID){
        if(auto* profile=manager.GetSpeciesProfile(star.mCitizenSpeciesKey)){
            star.mpSpeciesProfile=profile;
            return true;
        }
    }
    return star.mTechLevel>=firstSettlement && resolve(star);
}
}
