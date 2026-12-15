#include "../src/universe/campaign_format.h"
#include <sstream>
#include <iostream>

using namespace native_galaxy::detail;

namespace {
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
