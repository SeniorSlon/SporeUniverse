#include "../src/sdk/terraforming.h"
#include "../src/galaxy_stage.h"
#include <cassert>
#include <vector>

struct Species {
    unsigned instanceID=0;
    bool operator==(const Species& other) const{return instanceID==other.instanceID;}
};

int __cdecl calculate(float atmosphere,float temperature){
    assert(atmosphere==.25f);
    return int(temperature*4);
}

int main(){
    using Roster=std::vector<Species>;
    const Roster original{{0},{42}};
    auto draft=original;
    constexpr unsigned required=3;
    assert(!spore_sdk::completeRoster(draft,Roster{{0},{42},{9},{9}},required));
    assert(original.size()==2 && !original[0].instanceID);
    assert(spore_sdk::completeRoster(draft,Roster{{9},{17},{18}},required));
    assert((draft==Roster{{9},{42},{17}}));

    using spore_sdk::tScore;
    assert(!tScore(.25f,.75f,nullptr).has_value());
    assert(tScore(.25f,0.f,calculate)==0);
    assert(tScore(.25f,.5f,calculate)==2);
    assert(tScore(.25f,.75f,calculate)==3);
    assert(tScore(.25f,1.f,calculate)==3);

    bool active=true;
    float temperature=.65f;
    const auto apply=[&](spore_sdk::CalculateTScore method){
        return galaxy_stage::applyTerraformStep(temperature,true,active,[&]() -> std::optional<bool>{
            auto level=tScore(.25f,temperature,method);
            if(!level)return std::nullopt;
            return *level>=3;
        });
    };
    assert(!apply(nullptr));
    assert(active && temperature==.65f);
    assert(apply(calculate));
    assert(active && temperature==.75f);
    temperature=0.f;
    assert(apply(calculate));
    assert(!active && temperature==.1f);
    assert(apply(nullptr));
    assert(!active && temperature==.2f);
}
