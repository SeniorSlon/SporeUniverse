#include "../src/universe/campaign_format.h"
#include "../src/sdk/star_grid.h"
#include "../src/galaxy_routes.h"
#include <Spore/Simulator/StarID.h>
#include <optional>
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
    world.deathReport=L"Клетки · погибло 2 · нехватка воды.";
    world.sceneEvent=L"Растения · прирост +4.";
    world.oceanEvent=L"Клетки · прирост +3.";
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
    if(loaded.sceneEvent!=world.sceneEvent || loaded.deathReport!=world.deathReport || !loaded.oceanEvent.empty()){
        std::cerr<<"Campaign lost a planet event or restored a transient watched-cell event\n";
        return false;
    }
    return loaded.staffOfLife && loaded.climate.temperature==.625f && loaded.climate.atmosphere==.75f &&
        loaded.water==.375f && loaded.design && loaded.design->orbit==design.orbit &&
        loaded.design->terrain==design.terrain && loaded.design->brushes.size()==1 &&
        loaded.design->brushes.front().tool==planet_design::Tool::Lower;
}

bool checkColonyHistory(bool foreign){
    constexpr uint32_t home=42,child=11,other=55;
    constexpr unsigned crew=evolution::settlementPopulation;
    std::map<uint32_t,World> worlds;
    for(auto id:{home,child,other}){
        auto& w=worlds[id];
        w.name=id==home?L"Home":id==child?L"Second":L"Other";
        w.galaxy=17;
        w.climate={.5f,.8f};
        w.population.traits={.5f,3};
        w.population.count=id==child?0:crew;
        w.species.instanceID=id;
        w.species.typeID=TypeIDs::crt;
        w.lineage.founder=id;
        w.lineage.stage=evolution::Stage::Space;
        w.playerFounded=id==home;
    }
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies{{17,L"Home"}};
    const auto save=[&]{
        std::ostringstream out;
        writeCampaign(out,worlds,contacts,galaxies);
        return out?out.str():std::string{};
    };
    const auto load=[&](const std::string& data){
        std::istringstream input(data);
        return readCampaign(input,worlds,contacts,galaxies);
    };
    const auto settle=[&](uint32_t from,uint32_t to){
        const auto flora=[](const World&){return 6u;};
        const auto distance=[](uint32_t,uint32_t){return 1.f;};
        if(expedition::Routes{}.launch(from,worlds.at(from),crew,worlds,flora,distance)!=to)return false;
        for(unsigned i=1;i<=expedition::travelGenerations;++i){
            if(!load(save()))return false;
            auto& source=worlds.at(from);
            if(!source.flight || source.flight->destination!=to)return false;
            auto& target=worlds.at(to);
            const auto expected=i==expedition::travelGenerations?expedition::Outcome::Settled:expedition::Outcome::Travelling;
            if(expedition::Routes{}.resume(source,source.population.count,&target,flora)!=expected)return false;
        }
        return load(save());
    };
    constexpr auto seed=evolution::Seed::Frost;
    const ecology::Asset model{home,TypeIDs::crt,0};
    {
        auto& founder=worlds.at(home);
        founder.cell=seed;
        founder.lineage.fromCell=true;
        founder.ecosystem.random=home;
        auto& team=founder.ecosystem.branches[unsigned(seed)];
        team.stage=founder.lineage.stage;
        team.count=crew;
        team.landModel=model;
    }
    if(!settle(home,child) || !worlds.at(home).playerExpansion || !worlds.at(child).playerColony)return false;
    const auto frostColony=[&](uint32_t id){
        const auto& world=worlds.at(id);
        const auto lead=selection::leader(world.ecosystem);
        return world.cell==seed && world.lineage.fromCell && lead==unsigned(seed) &&
            world.ecosystem.branches[*lead].landModel==model;
    };
    if(!frostColony(child))return false;
    // These streams contain only legal boolean tokens. The combinations must still be rejected.
    const auto firstColony=save();
    const auto history=firstColony.find(" 0 1 0 1 0 0 0 0 0 \"\"");
    if(history==std::string::npos)return false;
    for(auto offset:{5,7}){
        auto invalid=firstColony;
        invalid[history+offset]=offset==5?'1':'0';
        if(load(invalid) || save()!=firstColony)return false;
    }
    worlds.at(home).playerExpansion=false;
    std::ostringstream missingGoal;
    writeCampaign(missingGoal,worlds,contacts,galaxies);
    if(!missingGoal.fail() || !load(firstColony) || save()!=firstColony)return false;
    // Restore the GALAXY17 layout of the three fixed, unedited worlds. The colony precedes its origin.
    std::istringstream current(save());
    std::string row;
    std::getline(current,row);
    std::string legacy="GALAXY17 3\n";
    for(auto id:{child,home,other}){
        if(!std::getline(current,row))return false;
        const auto& w=worlds.at(id);
        const auto flags=std::string(" 0 ")+(w.playerFounded?"1":"0")+(w.playerColony?" 1":" 0")+
            (w.playerExpansion?" 1":" 0")+" 0 0 0 0 0 \"\"";
        const auto pos=row.find(flags);
        if(pos==std::string::npos)return false;
        legacy+=row.erase(pos+4,4)+"\n";
    }
    std::ostringstream footer;
    footer<<current.rdbuf();
    if(!load(legacy+footer.str()) || !worlds.at(home).playerExpansion || !worlds.at(child).playerColony ||
       worlds.at(other).playerExpansion || worlds.at(other).playerColony)return false;
    if(!frostColony(child))return false;
    worlds.at(home).population.count=0;
    worlds.at(home).ecosystem.branches[unsigned(seed)].count=0;
    worlds.at(child).population.count=crew;
    worlds.at(child).ecosystem.branches[unsigned(seed)].count=crew;
    if(!settle(foreign?other:child,home))return false;
    const auto& origin=worlds.at(home);
    const auto& colony=worlds.at(child);
    if(!origin.playerExpansion || origin.playerFounded || origin.playerColony==foreign ||
       origin.lineage.founder!=(foreign?other:home) || origin.lineage.settlements || origin.population.count!=12 ||
       colony.playerFounded || !colony.playerColony || colony.playerExpansion || colony.lineage.founder!=home ||
       colony.population.count!=crew || worlds.at(other).playerExpansion)return false;
    if(!foreign && !frostColony(home))return false;
    // A missing or invalid field must not replace the last valid campaign.
    const auto before=save();
    auto damaged=before;
    const auto pos=damaged.find(" 0 0 1 0 0 0 0 0 0 \"\"");
    if(pos==std::string::npos)return false;
    damaged[pos+5]='2';
    if(load(damaged) || load(before.substr(0,pos+6)) || save()!=before)return false;
    worlds.at(child).playerFounded=true;
    std::ostringstream rejected;
    writeCampaign(rejected,worlds,contacts,galaxies);
    if(!rejected.fail() || !load(before))return false;
    if(!foreign){
        // An unrelated species replaces an extinct colony, not the player's founding world.
        worlds.at(child).population.count=0;
        worlds.at(child).ecosystem.branches[unsigned(seed)].count=0;
        if(!settle(other,child) || worlds.at(child).playerColony || worlds.at(child).playerFounded ||
           worlds.at(child).lineage.founder!=other || !worlds.at(home).playerExpansion)return false;
    }
    return true;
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

bool checkMigration(const std::string& archive,uint32_t planet,uint32_t founder,unsigned population,bool playerFounded,
                    unsigned firstBranch,unsigned secondBranch=0,std::optional<unsigned> herd=std::nullopt){
    std::map<uint32_t,World> worlds;
    std::set<std::pair<uint32_t,uint32_t>> contacts;
    std::vector<Galaxy> galaxies;
    std::istringstream legacy(archive);
    const auto fail=[&](const char* step){
        std::cerr<<archive.substr(0,archive.find(' '))<<": "<<step<<" for planet "<<planet<<'\n';
        return false;
    };
    if(!readCampaign(legacy,worlds,contacts,galaxies))return fail("cannot read fixture");
    const auto matches=[&]{
        if(worlds.size()!=1 || !worlds.count(planet))return false;
        const auto& world=worlds.at(planet);
        const auto& branches=world.ecosystem.branches;
        if(branches.size()!=selection::founderCount || branches[0].count!=firstBranch ||
           branches[1].count!=secondBranch || branches[2].count)return false;
        return world.name==L"Segeld" && world.lineage.founder==founder && world.population.count==population &&
            world.playerFounded==playerFounded && world.playerHerd==herd;
    };
    if(!matches())return fail("unexpected migrated world");
    // The campaign assigns a home galaxy on first entry for pre-galaxy saves.
    if(galaxies.empty()){
        galaxies.push_back({17,L"Home"});
        worlds.at(planet).galaxy=17;
    }
    std::ostringstream current;
    writeCampaign(current,worlds,contacts,galaxies);
    std::istringstream reload(current.str());
    const auto header=std::string(galaxy_stage::campaignMagic)+
        std::to_string(unsigned(galaxy_stage::currentCampaignSchema))+" 1\n";
    worlds.clear();
    contacts.clear();
    galaxies.clear();
    if(!current || current.str().find(header)!=0)return fail("expected current campaign header");
    if(!readCampaign(reload,worlds,contacts,galaxies))return fail("cannot reload current format");
    if(!matches())return fail("world changed on reload");

    const auto before=current.str();
    std::istringstream damaged("GALAXY1 2 9 \"Other\" .5 .5 0 0 0 0 0 0 .5 1 0 0 10 \"Truncated\"");
    if(readCampaign(damaged,worlds,contacts,galaxies))return fail("accepted incomplete archive");
    std::ostringstream after;
    writeCampaign(after,worlds,contacts,galaxies);
    if(!after || after.str()!=before)return fail("failed load changed the campaign");
    return true;
}
}
int main(){
    if(!checkColonyHistory(false) || !checkColonyHistory(true)){
        std::cerr<<"Recolonization must preserve the original campaign goal and the ancestry of surviving colonies\n";
        return 1;
    }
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
    const std::string founders=" 9 .5 .5 0 0 3 .5 .5 0 0 0 .5 .5 0 0";
    // The first branch leads by population. In GALAXY17 the player chose the smaller second herd.
    const std::string branches=" 17 42 3"
        " 9 .5 .5 0 0 0 0 0 0 0 0 0 0 0 0"
        " 3 .5 .5 0 0 1 0 0 0 0 0 0 0 0 0"
        " 0 .5 .5 0 0 2 0 0 0 0 0 0 0 0 0";
    const std::string tail=" 0 1 0 0 0 0 0 \"\" 0 0 0 0 0" // world flags, food and wildlife
        " \"\" \"\" 100 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0" // events, society and flight
        " 0 1 17 \"Home\" 0 0";
    if(!checkMigration("GALAXY16 1 "+populated+" .5 0 0 0 1 21 0 0 0"+branches+tail,42,21,12,true,9,3) ||
       !checkMigration("GALAXY17 1 "+populated+" .5 0 0 0 1 21 0 0 1"+branches+" 2"+tail,42,21,12,true,9,3,1)){
        std::cerr<<"Campaign migration lost branch counts or changed the selected herd\n";
        return 1;
    }
    if(!checkMigration("GALAXY1 1 "+empty,42,42,0,false,0) ||
       !checkMigration("GALAXY2 1 "+populated+" .5 0 0 0 1 42 0 0 0 0",42,42,12,true,12) ||
       !checkMigration("GALAXY2 1 "+populated+" .5 0 0 0 1 21 0 0 1 0",42,21,12,false,0,12) ||
       !checkMigration("GALAXY3 1 "+populated+" .5 0 0 0 0 21 0 0 0 17 0 1 17 \"Home\"",42,21,12,false,0) ||
       !checkMigration("GALAXY4 1 "+populated+" .5 0 0 0 1 42 0 0 0 17 42"+founders+
                       " 0 1 17 \"Home\"",42,42,12,true,9,3) ||
       !checkMigration("GALAXY6 1 "+populated+" .5 0 0 0 1 21 0 0 0 17 42"+founders+
                       " 0 0 1 17 \"Home\" 0 0",42,21,12,false,9,3) ||
       !checkMigration("GALAXY7 1 "+populated+" .5 0 0 0 1 21 0 0 0 17 42"+founders+
                       " 0 1 0 1 17 \"Home\" 0 0",42,21,12,true,9,3)){
        std::cerr<<"Campaign format migration or transactional load failed\n";
        return 1;
    }
}
