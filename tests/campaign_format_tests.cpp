#include "../src/universe/campaign_format.h"
#include "../src/sdk/star_grid.h"
#include <Spore/Simulator/StarID.h>
#include <sstream>
#include <iostream>

using namespace native_galaxy::detail;

namespace {
bool checkTerraformReload(){
    const Simulator::StarID star(4,42);
    const auto planet=Simulator::PlanetID(star,7).internalValue;
    if(spore_sdk::planetIndex(planet)!=7 || Simulator::PlanetID(planet).GetStarID()!=star)return false;
    std::map<uint32_t,World> worlds;
    auto& world=worlds[planet];
    world.galaxy=17;
    world.lineage.founder=planet;
    world.name=L"Segeld";
    world.staffOfLife=true;
    world.climate={.625f,.75f};
    world.water=.375f;
    auto& design=world.design.emplace();
    design.name=world.name;
    design.orbit=.875f;
    design.terrain=planet_design::Terrain::Archipelago;
    design.brushes.push_back({0.f,1.f,0.f,.125f,.75f,planet_design::Tool::Lower});

    // A missing score must leave the last valid climate intact across a save.
    if(galaxy_stage::applyTerraformStep(world.climate.temperature,true,world.staffOfLife,
        []() -> std::optional<bool>{return std::nullopt;}))return false;
    std::ostringstream saved;
    writeCampaign(saved,worlds,{},{{17,L"Home"}});
    std::istringstream input(saved.str());
    std::map<uint32_t,World> restored;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies;
    if(!saved || !readCampaign(input,restored,contacts,galaxies) || !restored.count(planet))return false;
    const auto& loaded=restored.at(planet);
    return loaded.staffOfLife && loaded.climate.temperature==.625f && loaded.climate.atmosphere==.75f &&
        loaded.water==.375f && loaded.design && loaded.design->orbit==design.orbit &&
        loaded.design->terrain==design.terrain && loaded.design->brushes.size()==1 &&
        loaded.design->brushes.front().tool==planet_design::Tool::Lower;
}

bool checkSectorBounds(){
    std::vector<Galaxy> galaxies{{17,L"East",{10001,10001}},{18,L"West",{-10001,-10001}}};
    std::ostringstream current;
    writeCampaign(current,{},{},galaxies);
    std::map<uint32_t,World> worlds;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> loaded;
    std::istringstream reload(current.str());
    if(!current || !readCampaign(reload,worlds,contacts,loaded) || loaded.size()!=2 ||
       loaded[0].sector.x!=10001 || loaded[0].sector.y!=10001 ||
       loaded[1].sector.x!=-10001 || loaded[1].sector.y!=-10001)return false;

    using galaxy_stage::Sector;
    for(const auto sector: {Sector{10002,0},Sector{-10002,0},Sector{0,10002},Sector{0,-10002}}){
        galaxies.back().sector=sector;
        std::ostringstream rejected;
        writeCampaign(rejected,{},{},galaxies);
        if(!rejected.fail() || !rejected.str().empty())return false;
    }
    return true;
}

bool checkMigration(const std::string& archive,uint32_t planet,uint32_t founder,unsigned population,bool playerFounded){
    std::map<uint32_t,World> worlds;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies;
    std::istringstream legacy(archive);
    if(!readCampaign(legacy,worlds,contacts,galaxies) || worlds.size()!=1 || !worlds.count(planet))return false;
    const auto matches=[&]{
        const auto& world=worlds.at(planet);
        return world.name==L"Segeld" && world.lineage.founder==founder && world.population.count==population &&
            world.playerFounded==playerFounded && !world.playerHerd;
    };
    if(!matches())return false;
    // The campaign assigns a home galaxy on first entry for pre-galaxy saves.
    if(galaxies.empty()){
        galaxies.push_back({17,L"Home"});
        worlds.at(planet).galaxy=17;
    }
    std::ostringstream current;
    writeCampaign(current,worlds,contacts,galaxies);
    std::istringstream reload(current.str());
    if(!current || !readCampaign(reload,worlds,contacts,galaxies) || !matches())return false;

    const auto before=current.str();
    std::istringstream damaged("GALAXY1 2 9 \"Other\" .5 .5 0 0 0 0 0 0 .5 1 0 0 10 \"Truncated\"");
    if(readCampaign(damaged,worlds,contacts,galaxies))return false;
    std::ostringstream after;
    writeCampaign(after,worlds,contacts,galaxies);
    return after && after.str()==before;
}
}
int main(){
    if(!checkTerraformReload()){
        std::cerr<<"Cancelled terraforming must preserve climate, staff, terrain and orbit on reload\n";
        return 1;
    }
    if(!checkSectorBounds()){
        std::cerr<<"Campaign must round-trip edge sectors and reject out-of-range sectors before writing\n";
        return 1;
    }
    const std::string empty="42 \"Segeld\" .5 .5 0 0 0 0 0 0 .5 1 0 0";
    const std::string populated="42 \"Segeld\" .5 .5 0 123 "+std::to_string(TypeIDs::crt)+" 0 12 0 .5 1 0 1";
    const std::string founders=" 12 .5 .5 0 0 0 .5 .5 0 0 0 .5 .5 0 0";
    if(!checkMigration("GALAXY1 1 "+empty,42,42,0,false) ||
       !checkMigration("GALAXY2 1 "+populated+" .5 0 0 0 1 42 0 0 0 0",42,42,12,true) ||
       !checkMigration("GALAXY3 1 "+populated+" .5 0 0 0 0 21 0 0 0 17 0 1 17 \"Home\"",42,21,12,false) ||
       !checkMigration("GALAXY7 1 "+populated+" .5 0 0 0 1 21 0 0 0 17 42"+founders+
                       " 0 1 0 1 17 \"Home\" 0 0",42,21,12,true)){
        std::cerr<<"Campaign format migration or transactional load failed\n";
        return 1;
    }
}
