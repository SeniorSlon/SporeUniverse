#include "../src/galaxy_expedition.h"

#include <cassert>

int main(){
    using namespace galaxy_expedition;
    constexpr uint32_t origin=1,destination=2;

    Flight flight{origin,destination};
    assert(valid(flight));
    assert(progress(flight)==0.f);
    assert(advance(flight,true,true)==Step::Travelling);
    assert(progress(flight)==.25f);
    assert(progress(flight,.5f)==.375f);
    assert(progress(flight)==.25f);

    const auto saved=flight;
    Flight resumed{saved.origin,saved.destination,saved.elapsed};
    assert(advance(resumed,false,true)==Step::Travelling);
    assert(progress(resumed,.5f)==.375f);
    assert(advance(resumed,true,true)==Step::Travelling);
    assert(progress(resumed)==.5f);
    assert(advance(resumed,true,true)==Step::Travelling);

    auto blockedAtArrival=resumed;
    assert(advance(blockedAtArrival,false,false)==Step::Travelling);
    assert(advance(blockedAtArrival,true,false)==Step::Aborted);
    assert(progress(blockedAtArrival)==.75f);

    assert(advance(resumed,true,true)==Step::Arrived);
    assert(progress(resumed)==1.f);
    assert(!valid(resumed));
    assert(advance(resumed,true,true)!=Step::Arrived);

    assert(!valid(Flight{origin,origin}));
    assert(!valid(Flight{0,destination}));
    assert(!valid(Flight{origin,0}));
    assert(!valid(Flight{origin,destination,travelGenerations+1}));
}
