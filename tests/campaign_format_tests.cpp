#include "../src/universe/campaign_format.h"
#include "../src/universe/planet_search.h"
#include <sstream>
#include <iostream>

using namespace native_galaxy::detail;

namespace {
bool checkSectorBounds(){
    std::vector<Galaxy> galaxies{{17,L"East",{10001,10001}},{18,L"West",{-10001,-10001}}};
    std::ostringstream current;
    writeCampaign(current,{},{},galaxies,{});
    std::map<uint32_t,World> worlds;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> loaded;
    PlanetDirectory directory;
    std::istringstream reload(current.str());
    if(!current || !readCampaign(reload,worlds,contacts,loaded,directory) || loaded.size()!=2 ||
       loaded[0].sector.x!=10001 || loaded[0].sector.y!=10001 ||
       loaded[1].sector.x!=-10001 || loaded[1].sector.y!=-10001)return false;

    using galaxy_stage::Sector;
    for(const auto sector: {Sector{10002,0},Sector{-10002,0},Sector{0,10002},Sector{0,-10002}}){
        galaxies.back().sector=sector;
        std::ostringstream rejected;
        writeCampaign(rejected,{},{},galaxies,{});
        if(!rejected.fail() || !rejected.str().empty())return false;
    }
    return true;
}

bool checkMigration(const std::string& archive,uint32_t planet,uint32_t founder,unsigned population,bool playerFounded){
    std::map<uint32_t,World> worlds;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies;
    PlanetDirectory directory;
    directory.bookmarks.insert(99);
    std::istringstream legacy(archive);
    if(!readCampaign(legacy,worlds,contacts,galaxies,directory) ||
       !directory.bookmarks.empty() || !directory.gasGiants.empty() || worlds.size()!=1 || !worlds.count(planet))return false;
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
    writeCampaign(current,worlds,contacts,galaxies,directory);
    std::istringstream reload(current.str());
    if(!current || !readCampaign(reload,worlds,contacts,galaxies,directory) || !matches())return false;

    const auto before=current.str();
    std::istringstream damaged("GALAXY1 2 9 \"Other\" .5 .5 0 0 0 0 0 0 .5 1 0 0 10 \"Truncated\"");
    if(readCampaign(damaged,worlds,contacts,galaxies,directory))return false;
    std::ostringstream after;
    writeCampaign(after,worlds,contacts,galaxies,directory);
    return after && after.str()==before;
}

bool checkPreviousWildlifeFormat(unsigned version){
    // One managed animal from a pre-lifespan save, with age 241 in species slot 2.
    const std::string row=
        "42 \"Habitat\" 0.5 0.5 0 0 0 0 0 0 0.5 1 0 0 0.5 1 0 0 0 0 0 0 0 17 0 3 0 0.5 0.5 0 0 "
        "0 0 0 0 0 0 0 0 0 0 0 0.5 0.5 0 0 1 0 0 0 0 0 0 0 0 0 0 0.5 0.5 0 0 2 0 0 0 0 0 0 0 "
        "0 0 0 0 0 0 0 0 0 1 20 1 0 0 8 \"\" 0 0 0 3 0 0 0 0 0 0 123 731352134 0 1 0 0 1 2 1 0 "
        "0 1 1 0 2 0 0 0 0 1 241 0 0 0 \"\" \"\" 100 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n";
    const std::string directorySection=version==18?"1\n16777259 17 \"Giant\"\n2\n42\n16777259\n":"";
    std::istringstream old("GALAXY"+std::to_string(version)+" 1\n"+row+"0\n1\n17 \"Home\" 0 0\n"+directorySection);
    std::map<uint32_t,World> worlds;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies;
    PlanetDirectory directory;
    if(!readCampaign(old,worlds,contacts,galaxies,directory))return false;
    const auto population=[&]() -> wildlife::State& {return worlds.at(42).wildlifeHabitat->population;};
    if(population().animals.size()!=1)return false;
    const auto& legacy=population().animals.front();
    if(legacy.species!=2 || legacy.age!=241.f || legacy.lifespanSeconds!=248)return false;

    wildlife::State arrivals;
    if(!wildlife::transplantHerbivores(population(),arrivals,1,[](unsigned){return std::optional<unsigned>{0};}))return false;
    auto& world=worlds.at(42);
    world.faunaRoster.front()=world.faunaRoster.back();
    population()=std::move(arrivals);
    std::ostringstream upgraded;
    writeCampaign(upgraded,worlds,contacts,galaxies,directory);
    if(!upgraded || upgraded.str().find("GALAXY19 ")!=0)return false;

    std::istringstream reload(upgraded.str());
    directory={};
    if(!readCampaign(reload,worlds,contacts,galaxies,directory) || population().animals.size()!=1)return false;
    const auto& relocated=population().animals.front();
    const auto expectedBookmarks=version==18?std::set<uint32_t>{42,16777259}:std::set<uint32_t>{};
    return relocated.species==0 && relocated.age==241.f && relocated.lifespanSeconds==248 &&
        directory.bookmarks==expectedBookmarks && directory.gasGiants.size()==(version==18?1:0);
}

bool checkPlanetDirectory(){
    constexpr uint32_t first=0x0100002a, second=0x0100002b, gasGiant=0x0200002b;
    std::map<uint32_t,World> worlds;
    worlds[first].name=worlds[second].name=L"Сегельд";
    worlds[first].galaxy=worlds[second].galaxy=17;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies{{17,L"Галактика"}};
    PlanetDirectory directory;
    directory.bookmarks={first,second,gasGiant};
    directory.gasGiants.emplace(gasGiant,GasGiant{L"Сегельд",17});
    std::ostringstream saved;
    writeCampaign(saved,worlds,contacts,galaxies,directory);
    if(!saved || saved.str().find("GALAXY18 ")!=0)return false;

    directory={};
    std::istringstream reload(saved.str());
    if(!readCampaign(reload,worlds,contacts,galaxies,directory) ||
       directory.bookmarks!=std::set<uint32_t>{first,second,gasGiant} ||
       directory.gasGiants.at(gasGiant).name!=L"Сегельд" ||
       directory.gasGiants.at(gasGiant).galaxy!=17)return false;

    std::istringstream truncated(saved.str().substr(0,saved.str().find_last_not_of("\n 0123456789")+1));
    if(readCampaign(truncated,worlds,contacts,galaxies,directory) ||
       directory.bookmarks.size()!=3)return false;
    for(const auto& [planet,world]:worlds){
        if(!directory.bookmarks.count(planet) || foldPlanetName(world.name).find(foldPlanetName(L"гЕЛЬ"))==std::wstring::npos ||
           foldPlanetName(world.name).find(foldPlanetName(L"Орион"))!=std::wstring::npos)return false;
    }
    directory.bookmarks.erase(first);
    std::ostringstream unpinned;
    writeCampaign(unpinned,worlds,contacts,galaxies,directory);
    std::istringstream reloadUnpinned(unpinned.str());
    if(!unpinned || !readCampaign(reloadUnpinned,worlds,contacts,galaxies,directory) ||
       directory.bookmarks!=std::set<uint32_t>{second,gasGiant})return false;

    directory.bookmarks.insert(99);
    std::ostringstream invalid;
    writeCampaign(invalid,worlds,contacts,galaxies,directory);
    return !invalid && foldPlanetName(L"ВЁГА")==L"вёга" && foldPlanetName(L"Albion")==L"albion";
}
}
int main(){
    if(!checkSectorBounds()){
        std::cerr<<"Campaign must round-trip edge sectors and reject out-of-range sectors before writing\n";
        return 1;
    }
    if(!checkPreviousWildlifeFormat(17) || !checkPreviousWildlifeFormat(18)){
        std::cerr<<"Wildlife lifespan migration or directory round-trip failed\n";
        return 1;
    }
    if(!checkPlanetDirectory()){
        std::cerr<<"Planet directory persistence or case-insensitive search failed\n";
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
