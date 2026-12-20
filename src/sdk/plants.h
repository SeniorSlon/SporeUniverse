#pragma once

namespace spore_sdk {
// An in-progress bake may be owned by another caller. Only remember requests
// accepted here, so the next plant lookup can retry a rejected request.
template<class Requests,class Key,class Baker,class Parameters>
void requestPlantBake(Requests& requested,const Key& source,Baker& baker,const Parameters& parameters){
    if(requested.count(source) || baker.IsBakingOrBaked(source))return;
    if(baker.BakeModel(source,parameters))requested.insert(source);
}
}
