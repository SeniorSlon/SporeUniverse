#include "../src/galaxy_species_habitat.h"
#include <cassert>
#include <limits>

int main(){
    using namespace galaxy_species_habitat;
    constexpr galaxy_food_web::Conditions temperate{{.50f,.70f},.55f};
    constexpr galaxy_food_web::Conditions coldAndThin{{.22f,.40f},.26f};
    constexpr galaxy_food_web::Conditions barren{{.02f,.02f},.01f};
    constexpr galaxy_food_web::Conditions invalid{{.50f,.70f},std::numeric_limits<float>::quiet_NaN()};

    PlantStocks introduced{};
    assert(valid(introduced) && biomass(introduced)==0);
    assert(advance(introduced,temperate).growth==0);
    introduced[0]={Profile::Standard,introducedPlantBiomass};
    introduced[1]={Profile::Hardy,introducedPlantBiomass};
    introduced[2]={Profile::Synthetic,introducedPlantBiomass};
    assert(biomass(introduced)==3*introducedPlantBiomass);

    auto stock=introduced;
    const auto first=advance(stock,coldAndThin);
    assert(first.deaths>0 && stock[0].biomass<stock[1].biomass);
    assert(biomass(stock)+first.deaths==biomass(introduced)+first.growth);
    assert(quality(Profile::Standard,coldAndThin,Organism::Animal)<
           quality(Profile::Standard,coldAndThin,Organism::Plant));
    assert(quality(Profile::Hardy,coldAndThin,Organism::Animal)>
           quality(Profile::Standard,coldAndThin,Organism::Animal));

    stock=introduced;
    for(unsigned generation=0;generation<24;++generation)advance(stock,barren);
    assert(stock[0].biomass==0 && stock[1].biomass==0 && stock[2].biomass>0);
    assert(quality(Profile::Synthetic,barren,Organism::Animal)>0.f);
    assert(feedsOnMinerals(Profile::Synthetic) && !feedsOnMinerals(Profile::Hardy));
    for(unsigned generation=0;generation<24;++generation)advance(stock,temperate);
    assert(stock[0].biomass==0 && stock[2].biomass==maximumPlantBiomass);

    stock=introduced;
    const auto untouched=advance(stock,invalid);
    assert(!untouched.growth && !untouched.deaths && biomass(stock)==biomass(introduced));

    constexpr unsigned grazeAmount=5;
    assert(graze(stock,grazeAmount)==grazeAmount);
    assert(biomass(stock)==biomass(introduced)-grazeAmount);
    for(unsigned slot=0;slot<3;++slot)assert(stock[slot].biomass<introducedPlantBiomass);
    assert(graze(stock,galaxy_food_web::maximumPlants)==biomass(introduced)-grazeAmount);
    assert(!biomass(stock) && graze(stock,1)==0);

    stock[0].profile=static_cast<Profile>(unsigned(Profile::Synthetic)+1);
    assert(!valid(stock));
    stock[0]={Profile::Standard,galaxy_food_web::maximumPlants+1};
    assert(!valid(stock));
    stock[0]={Profile::Standard,100};
    stock[1]={Profile::Hardy,introducedPlantBiomass};
    assert(valid(stock) && biomass(stock)==118);
    const auto migrationTurn=advance(stock,temperate);
    assert(valid(stock) && biomass(stock)+migrationTurn.deaths==118+migrationTurn.growth);
    PlantStocks planted{};
    planted.front()={Profile::Hardy,galaxy_food_web::maximumPlants};
    std::array<bool,maximumPlantSpecies> restoredSlots;
    restoredSlots.fill(true);
    restoreStaffPlants(planted,restoredSlots);
    assert(valid(planted) && biomass(planted)==galaxy_food_web::maximumPlants);
    assert(planted.front().profile==Profile::Hardy);
    for(const auto& plant:planted)assert(plant.biomass>=introducedPlantBiomass);
}
