#include "../src/galaxy_ocean.h"
#include "../src/galaxy_selection.h"
#include <cassert>

int main(){
    namespace ocean=galaxy_ocean;
    namespace selection=galaxy_selection;
    constexpr float water=.8f,temperate=.5f;
    auto stock=ocean::initialFood;
    const auto consumed=ocean::advance(stock,100,water,temperate);
    assert(consumed>0 && stock+consumed==ocean::initialFood);
    const auto crowdedStock=stock;
    assert(ocean::patchStrength(stock,0)<ocean::patchStrength(ocean::initialFood,0));
    assert(ocean::patchStrength(stock,0)>ocean::patchStrength(stock,ocean::patchCount-1));
    assert(ocean::advance(stock,0,water,temperate)==0);
    assert(stock>crowdedStock);
    auto cold=crowdedStock;
    ocean::advance(cold,0,water,0.f);
    assert(cold<stock);
    assert(ocean::advance(stock,100,0.f,temperate)==0);
    assert(stock==0 && ocean::patchStrength(stock,0)==0.f);
    ocean::advance(stock,0,water,temperate);
    assert(stock>0 && ocean::patchStrength(stock,0)>0.f);
    auto scantFood=1u;
    constexpr float barelyWet=.01f;
    assert(ocean::advance(scantFood,100,barelyWet,temperate)==1 && scantFood==0);
    assert(ocean::selectionFood(ocean::initialFood,water)==unsigned(water*6.f));
    assert(ocean::selectionFood(0,water)==0);

    auto starved=selection::found(selection::Seed::Ocean,42,0);
    starved.branches[0].count=80;
    starved.branches[0].temperature=.6f;
    starved.branches[1].count=25;
    starved.branches[1].stage=selection::Stage::Creature;
    auto fed=starved,baseline=starved;
    const galaxy_ecology::Climate climate{temperate,.8f};
    selection::advance(starved,climate,6,water,ocean::selectionFood(0,water));
    selection::advance(fed,climate,6,water,ocean::selectionFood(ocean::initialFood,water));
    selection::advance(baseline,climate,6,water);
    assert(fed.branches[0].count>starved.branches[0].count);
    assert(fed.branches[0].count==baseline.branches[0].count);
    assert(fed.branches[1].count==starved.branches[1].count);
}
