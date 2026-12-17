#include "campaign_format.h"
#include "../galaxy_surface.h"
#include <iomanip>

namespace native_galaxy::detail {
std::string utf8(const std::wstring& value){
    if(value.empty())return {};
    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,'\0');
    if(size)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),int(value.size()),result.data(),size,nullptr,nullptr);
    return result;
}
std::wstring fromUtf8(const std::string& value){
    if(value.empty())return {};
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
    std::wstring result(size,L'\0');
    if(size)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),result.data(),size);
    return result;
}
bool readCampaign(std::istream& in,std::map<uint32_t,World>& worlds,
                  std::set<std::pair<uint32_t,uint32_t>>& relations,std::vector<Galaxy>& regions,PlanetDirectory& directory){
    std::map<uint32_t,World> loaded;
    std::string format;
    unsigned count;
    if(!(in>>format>>count))return false;
    using galaxy_stage::CampaignSchema;
    const auto version=galaxy_stage::readCampaignSchema(format);
    if(version==CampaignSchema::Invalid)return false;
    const bool extended=version>=CampaignSchema::Lineages,cosmic=version>=CampaignSchema::Galaxies;
    const bool diverse=version>=CampaignSchema::Ecosystems,hasStaff=version>=CampaignSchema::StaffOfLife;
    const bool spatial=version>=CampaignSchema::Sectors,hasFounder=version>=CampaignSchema::PlayerFounders;
    using wildlife::LifespanEncoding;
    const auto lifespanEncoding=version>=CampaignSchema::WildlifeLifespans?
        LifespanEncoding::Explicit:LifespanEncoding::LegacySpeciesSlot;
    std::set<std::pair<uint32_t,uint32_t>> loadedContacts;
    std::vector<Galaxy> loadedGalaxies;
    std::set<uint32_t> loadedRoots;
    for(unsigned i=0;i<count;++i){
        uint32_t id;
        World world;
        std::string name;
        auto& p=world.population;
        if(!(in>>id>>std::quoted(name)>>world.climate.temperature>>world.climate.atmosphere>>
             world.plants>>world.species.instanceID>>world.species.typeID>>world.species.groupID>>
             p.count>>p.adaptations>>p.traits.temperature>>p.traits.mobility>>p.stress>>world.generation) ||
           name.size()>512 || !ecology::normalized(world.climate.temperature) ||
           !ecology::normalized(world.climate.atmosphere) || !ecology::valid(p,selection::maximumPopulation) ||
           (world.species.instanceID && world.species.typeID!=TypeIDs::crt) ||
           (!world.species.instanceID && (p.count || world.generation)))return false;
        if(extended){
            unsigned stage,cell;
            auto& line=world.lineage;
            if(!(in>>world.water>>stage>>line.progress>>line.turns>>line.fromCell>>line.founder>>
                    line.exchanges>>line.settlements>>cell) ||
               !ecology::normalized(world.water) || cell>unsigned(evolution::Seed::Thermal))return false;
            line.stage=evolution::Stage(stage);
            if(!evolution::valid(line))return false;
            world.cell=evolution::Seed(cell);
        }else world.lineage.founder=id;
        if(cosmic && !(in>>world.galaxy))return false;
        if(diverse){
            auto& ecosystem=world.ecosystem;
            if(!(in>>ecosystem.random))return false;
            const bool edits=version>=CampaignSchema::EditedBranches;
            if(edits){
                unsigned branches;
                if(!(in>>branches) || branches<selection::founderCount || branches>selection::maximumBranches)return false;
                ecosystem.branches.resize(branches);
            }
            for(auto& branch:ecosystem.branches){
                unsigned stage;
                if(!(in>>branch.count>>branch.temperature>>branch.cooperation>>stage>>branch.progress))return false;
                branch.stage=evolution::Stage(stage);
                if(edits){
                    unsigned seed;
                    auto& a=branch.cellModel;
                    auto& b=branch.landModel;
                    if(!(in>>seed>>branch.speed>>branch.attack>>a.instance>>a.type>>a.group>>b.instance>>b.type>>b.group) ||
                       seed>unsigned(evolution::Seed::Thermal) ||
                       (a.instance && a.type!=TypeIDs::cll) || (b.instance && b.type!=TypeIDs::crt))return false;
                    branch.seed=evolution::Seed(seed);
                    if(version>=CampaignSchema::Habitats &&
                       (!(in>>branch.color) || (branch.color && (branch.color>>24)!=0xff)))return false;
                }
            }
            if(!selection::valid(ecosystem) ||
                (world.lineage.fromCell?selection::population(ecosystem)!=p.count:ecosystem.random!=0))return false;
            if(version>=CampaignSchema::PlayerHerd){
                unsigned slot;
                if(!(in>>slot) || slot>ecosystem.branches.size())return false;
                if(slot){
                    if(!world.lineage.fromCell || !ecosystem.branches[slot-1].count)return false;
                    world.playerHerd=slot-1;
                }
            }
            if(const auto lead=world.playerHerd?world.playerHerd:selection::leader(ecosystem);lead &&
               (ecosystem.branches[*lead].seed!=world.cell || ecosystem.branches[*lead].stage!=world.lineage.stage ||
                ecosystem.branches[*lead].progress!=world.lineage.progress))return false;
        }else if(world.lineage.fromCell){
            world.ecosystem.random=id?id:1;
            world.ecosystem.branches[unsigned(world.cell)]={p.count,p.traits.temperature,.5f,
                world.lineage.stage,world.lineage.progress,world.cell};
        }
        if(hasStaff && !(in>>world.staffOfLife))return false;
        if(hasFounder){
            if(!(in>>world.playerFounded))return false;
        }else world.playerFounded=world.lineage.fromCell && world.lineage.founder==id;
        if(version>=CampaignSchema::Habitats && !(in>>world.builtUniverseTribe))return false;
        if(version>=CampaignSchema::Settlements && !(in>>world.builtUniverseCity))return false;
        if(version>=CampaignSchema::DestroyedWorlds && !(in>>world.destroyed))return false;
        if(version>=CampaignSchema::CreatedWorlds){
            bool created;
            if(!(in>>created))return false;
            if(created){
                world.design.emplace();
                if(!planet_design::read(in,*world.design))return false;
            }
        }
        if(version>=CampaignSchema::FoodWebs){
            bool enabled;
            if(!(in>>enabled))return false;
            if(enabled){
                auto& web=world.foodWeb.emplace();
                if(!(in>>web.plants>>web.herbivores>>web.predators>>web.adaptation>>web.supplies) || !food::valid(web))
                    return false;
            }
            unsigned entries;
            std::string report;
            if(!(in>>std::quoted(report)>>entries) || report.size()>512 || entries>journalCapacity)return false;
            world.foodReport=fromUtf8(report);
            for(unsigned j=0;j<entries;++j){
                std::string event;
                if(!(in>>std::quoted(event)) || event.empty() || event.size()>512)return false;
                auto decoded=fromUtf8(event);
                if(decoded.empty())return false;
                world.journal.push_back(std::move(decoded));
            }
            if(!(in>>entries) || entries>wildlifeSightingCapacity)return false;
            for(unsigned j=0;j<entries;++j){
                ResourceKey key;
                unsigned activity;
                if(!(in>>key.instanceID>>key.typeID>>key.groupID>>activity) || !key.instanceID || key.typeID!=TypeIDs::crt ||
                   activity>unsigned(WildlifeActivity::Dead) ||
                   !world.wildlifeSightings.emplace(key,WildlifeActivity(activity)).second)return false;
            }
        }else if(world.staffOfLife)world.foodWeb=food::initial(world.plants,world.plants);
        if(version>=CampaignSchema::WildlifeRoster){
            for(auto* roster:{&world.floraRoster,&world.faunaRoster}){
                unsigned entries;
                if(!(in>>entries) || entries>nativeSpeciesCapacity)return false;
                roster->resize(entries);
                for(auto& key:*roster)
                    if(!(in>>key.instanceID>>key.typeID>>key.groupID))return false;
            }
        }
        if(version>=CampaignSchema::WildlifeIndividuals){
            bool managed;
            if(!(in>>managed))return false;
            if(managed){
                if(!world.foodWeb || world.faunaRoster.empty())return false;
                auto& habitat=world.wildlifeHabitat.emplace();
                auto& center=habitat.center;
                if(!(in>>center.x>>center.y>>center.z) || !std::isfinite(center.Dot(center)) ||
                   std::abs(center.Dot(center)-1.f)>.01f || !wildlife::read(in,habitat.population,lifespanEncoding) ||
                   !wildlife::matches(habitat.population,*world.foodWeb))return false;
                for(const auto& actor:habitat.population.animals)
                    if(actor.species>=world.faunaRoster.size() || !world.faunaRoster[actor.species].instanceID)return false;
            }
        }
        if(version>=CampaignSchema::ObservedEvents){
            std::string sceneEvent,deathReport;
            auto& society=world.society;
            auto& cargo=society.shipment;
            unsigned kind;
            bool flying;
            if(!(in>>std::quoted(sceneEvent)>>std::quoted(deathReport)>>world.oceanFood>>world.oceanMeal>>
               world.landFed>>society.founded) || sceneEvent.size()>512 || deathReport.size()>512 ||
               world.oceanFood>ocean::maximumFood || world.oceanMeal>ocean::maximumFood)return false;
            for(auto& community:society.communities)
                if(!(in>>community.food>>community.materials))return false;
            if(!(in>>kind>>cargo.from>>cargo.amount>>society.foodDeliveries>>society.materialDeliveries>>flying) ||
               kind>unsigned(society::Cargo::Materials))return false;
            cargo.cargo=society::Cargo(kind);
            if(!society::valid(society))return false;
            if(flying){
                auto& flight=world.flight.emplace();
                flight.origin=id;
                if(!(in>>flight.destination>>flight.elapsed) || !expedition::valid(flight))return false;
            }
            bool customPlants;
            if(!(in>>world.provisionalWildlifeGround>>customPlants) ||
               (world.provisionalWildlifeGround && !world.wildlifeHabitat))return false;
            if(customPlants){
                if(!world.foodWeb || world.floraRoster.size()>species_habitat::maximumPlantSpecies)return false;
                auto& stocks=world.plantStocks.emplace();
                for(size_t slot=0;slot<world.floraRoster.size();++slot){
                    auto& stock=stocks[slot];
                    unsigned profile;
                    if(!(in>>profile>>stock.biomass) || profile>unsigned(species_habitat::Profile::Synthetic) ||
                       (stock.biomass && !world.floraRoster[slot].instanceID))return false;
                    stock.profile=species_habitat::Profile(profile);
                }
                if(!species_habitat::valid(stocks) || species_habitat::biomass(stocks)!=world.foodWeb->plants)return false;
            }
            for(size_t slot=0;slot<world.faunaRoster.size();++slot){
                unsigned profile;
                if(!(in>>profile) || profile>unsigned(species_habitat::Profile::Synthetic))return false;
                world.faunaProfiles[slot]=species_habitat::Profile(profile);
            }
            world.sceneEvent=fromUtf8(sceneEvent);
            world.deathReport=fromUtf8(deathReport);
        }
        if(!world.lineage.fromCell && p.count>selection::habitatCapacity)return false;
        if(version<CampaignSchema::EditedBranches && world.lineage.fromCell && world.lineage.stage!=evolution::Stage::Cell){
            if(const auto lead=selection::leader(world.ecosystem);lead && world.species.instanceID){
                auto& branch=world.ecosystem.branches[*lead];
                if(world.species!=galaxy_surface::landModel(branch))
                    branch.landModel={world.species.instanceID,world.species.typeID,world.species.groupID};
            }
        }
        world.name=fromUtf8(name);
        if(world.name.empty())return false;
        if(world.design)world.design->name=world.name;
        if(!loaded.emplace(id,std::move(world)).second)return false;
    }
    if(extended){
        unsigned relations;
        if(!(in>>relations))return false;
        for(unsigned i=0;i<relations;++i){
            uint32_t a,b;
            if(!(in>>a>>b) || a>=b || !loaded.count(a) || !loaded.count(b) ||
               !loadedContacts.emplace(a,b).second)return false;
        }
    }
    if(cosmic){
        unsigned count;
        if(!(in>>count) || !count || count>galaxySaveCapacity)return false;
        for(unsigned i=0;i<count;++i){
            Galaxy galaxy;
            std::string name;
            if(!(in>>galaxy.root>>std::quoted(name)) || name.size()>240 || !loadedRoots.insert(galaxy.root).second)return false;
            if(spatial && (!(in>>galaxy.sector.x>>galaxy.sector.y) ||
               !galaxy_stage::validCampaignSector(galaxy.sector)))return false;
            galaxy.name=fromUtf8(name);
            if(galaxy.name.empty())return false;
            loadedGalaxies.push_back(std::move(galaxy));
        }
        for(const auto& [id,world]:loaded)
            if(!loadedRoots.count(world.galaxy))return false;
    }
    PlanetDirectory loadedDirectory;
    if(version>=CampaignSchema::PlanetDirectory){
        unsigned gasGiants=0,bookmarks=0;
        if(!(in>>gasGiants))return false;
        for(unsigned i=0;i<gasGiants;++i){
            uint32_t id,galaxy;
            std::string encodedName;
            if(!(in>>id>>galaxy>>std::quoted(encodedName)) || encodedName.size()>512 ||
               loaded.count(id) || !loadedRoots.count(galaxy))return false;
            auto name=fromUtf8(encodedName);
            if(name.empty() || !loadedDirectory.gasGiants.emplace(id,GasGiant{std::move(name),galaxy}).second)return false;
        }
        if(!(in>>bookmarks) || bookmarks>loaded.size()+loadedDirectory.gasGiants.size())return false;
        for(unsigned i=0;i<bookmarks;++i){
            uint32_t id;
            if(!(in>>id))return false;
            const auto world=loaded.find(id);
            if((world==loaded.end()? !loadedDirectory.gasGiants.count(id): world->second.destroyed) ||
               !loadedDirectory.bookmarks.insert(id).second)return false;
        }
    }
    if(in>>format)return false;
    std::set<uint32_t> destinations;
    for(const auto& [id,world]:loaded)
        if(world.flight && (!loaded.count(world.flight->destination) || !destinations.insert(world.flight->destination).second))
            return false;
    worlds=std::move(loaded);
    relations=std::move(loadedContacts);
    regions=std::move(loadedGalaxies);
    directory=std::move(loadedDirectory);
    return true;
}

void writeCampaign(std::ostream& out,const std::map<uint32_t,World>& worldsByPlanetId,
                   const std::set<std::pair<uint32_t,uint32_t>>& contacts,const std::vector<Galaxy>& galaxies,const PlanetDirectory& directory){
    if(std::any_of(galaxies.begin(),galaxies.end(),[](const Galaxy& galaxy){
        return !galaxy_stage::validCampaignSector(galaxy.sector);
    })){
        out.setstate(std::ios::failbit);
        return;
    }
    const bool hasDirectory=!directory.gasGiants.empty() || !directory.bookmarks.empty();
    using galaxy_stage::CampaignSchema;
    const bool hasWildlife=std::any_of(worldsByPlanetId.begin(),worldsByPlanetId.end(),[](const auto& entry){
        return entry.second.wildlifeHabitat.has_value();
    });
    const auto schema=hasWildlife?CampaignSchema::WildlifeLifespans:
        hasDirectory?CampaignSchema::PlanetDirectory:CampaignSchema::PlayerHerd;
    out<<galaxy_stage::campaignMagic<<unsigned(schema)<<' '<<worldsByPlanetId.size()<<'\n'<<std::setprecision(9);
    for(const auto& [id,world]:worldsByPlanetId){
        const auto& p=world.population;
        out<<id<<' '<<std::quoted(utf8(world.name))<<' '<<world.climate.temperature<<' '<<world.climate.atmosphere<<' '
           <<world.plants<<' '<<world.species.instanceID<<' '<<world.species.typeID<<' '<<world.species.groupID
           <<' '<<p.count<<' '<<p.adaptations<<' '<<p.traits.temperature<<' '<<p.traits.mobility<<' '
           <<p.stress<<' '<<world.generation<<' '<<world.water<<' '<<unsigned(world.lineage.stage)
           <<' '<<world.lineage.progress<<' '<<world.lineage.turns<<' '<<world.lineage.fromCell<<' '<<world.lineage.founder
           <<' '<<world.lineage.exchanges<<' '<<world.lineage.settlements<<' '<<unsigned(world.cell)<<' '<<world.galaxy
           <<' '<<world.ecosystem.random<<' '<<world.ecosystem.branches.size();
        for(const auto& branch:world.ecosystem.branches){
            out<<' '<<branch.count<<' '<<branch.temperature<<' '<<branch.cooperation
               <<' '<<unsigned(branch.stage)<<' '<<branch.progress<<' '<<unsigned(branch.seed)
               <<' '<<branch.speed<<' '<<branch.attack;
            for(const auto& asset:{branch.cellModel,branch.landModel})out<<' '<<asset.instance<<' '<<asset.type<<' '<<asset.group;
            out<<' '<<branch.color;
        }
        out<<' '<<(world.playerHerd?*world.playerHerd+1:0);
        out<<' '<<world.staffOfLife<<' '<<world.playerFounded<<' '<<world.builtUniverseTribe<<' '<<world.builtUniverseCity
           <<' '<<world.destroyed<<' '<<world.design.has_value();
        if(world.design)planet_design::write(out,*world.design);
        out<<' '<<world.foodWeb.has_value();
        if(world.foodWeb){
            const auto& web=*world.foodWeb;
            out<<' '<<web.plants<<' '<<web.herbivores<<' '<<web.predators<<' '<<web.adaptation<<' '<<web.supplies;
        }
        out<<' '<<std::quoted(utf8(world.foodReport))<<' '<<world.journal.size();
        for(const auto& event:world.journal)out<<' '<<std::quoted(utf8(event));
        out<<' '<<world.wildlifeSightings.size();
        for(const auto& [key,activity]:world.wildlifeSightings)
            out<<' '<<key.instanceID<<' '<<key.typeID<<' '<<key.groupID<<' '<<unsigned(activity);
        for(const auto* roster:{&world.floraRoster,&world.faunaRoster}){
            out<<' '<<roster->size();
            for(const auto& key:*roster)out<<' '<<key.instanceID<<' '<<key.typeID<<' '<<key.groupID;
        }
        out<<' '<<world.wildlifeHabitat.has_value();
        if(world.wildlifeHabitat){
            const auto& habitat=*world.wildlifeHabitat;
            out<<' '<<habitat.center.x<<' '<<habitat.center.y<<' '<<habitat.center.z<<' ';
            if(!world.foodWeb || !wildlife::matches(habitat.population,*world.foodWeb) ||
               std::any_of(habitat.population.animals.begin(),habitat.population.animals.end(),[&](const auto& actor){
                   return actor.species>=world.faunaRoster.size() || !world.faunaRoster[actor.species].instanceID;
               }) || !wildlife::write(out,habitat.population))out.setstate(std::ios::failbit);
        }
        const auto& society=world.society;
        const auto& cargo=society.shipment;
        out<<' '<<std::quoted(utf8(world.sceneEvent))<<' '<<std::quoted(utf8(world.deathReport))<<' '<<world.oceanFood
           <<' '<<world.oceanMeal<<' '<<world.landFed<<' '<<society.founded;
        for(const auto& community:society.communities)out<<' '<<community.food<<' '<<community.materials;
        out<<' '<<unsigned(cargo.cargo)<<' '<<cargo.from<<' '<<cargo.amount<<' '<<society.foodDeliveries
           <<' '<<society.materialDeliveries<<' '<<world.flight.has_value();
        if(world.flight)out<<' '<<world.flight->destination<<' '<<world.flight->elapsed;
        out<<' '<<world.provisionalWildlifeGround<<' '<<world.plantStocks.has_value();
        if(world.plantStocks){
            if(world.floraRoster.size()>world.plantStocks->size() || !world.foodWeb ||
               species_habitat::biomass(*world.plantStocks)!=world.foodWeb->plants)out.setstate(std::ios::failbit);
            else for(size_t slot=0;slot<world.floraRoster.size();++slot){
                const auto& stock=(*world.plantStocks)[slot];
                out<<' '<<unsigned(stock.profile)<<' '<<stock.biomass;
            }
        }
        for(size_t slot=0;slot<world.faunaRoster.size();++slot)out<<' '<<unsigned(world.faunaProfiles[slot]);
        out<<'\n';
    }
    out<<contacts.size()<<'\n';
    for(const auto& [a,b]:contacts)out<<a<<' '<<b<<'\n';
    out<<galaxies.size()<<'\n';
    for(const auto& galaxy:galaxies)
        out<<galaxy.root<<' '<<std::quoted(utf8(galaxy.name))<<' '<<galaxy.sector.x<<' '<<galaxy.sector.y<<'\n';
    if(schema<CampaignSchema::PlanetDirectory)return;
    std::set<uint32_t> roots;
    if(!directory.gasGiants.empty())
        for(const auto& galaxy:galaxies)roots.insert(galaxy.root);
    out<<directory.gasGiants.size()<<'\n';
    for(const auto& [id,giant]:directory.gasGiants){
        const auto name=utf8(giant.name);
        if(name.empty() || name.size()>512 || worldsByPlanetId.count(id) ||
           !roots.count(giant.galaxy)){
            out.setstate(std::ios::failbit);
            return;
        }
        out<<id<<' '<<giant.galaxy<<' '<<std::quoted(name)<<'\n';
    }
    out<<directory.bookmarks.size()<<'\n';
    for(const auto id:directory.bookmarks){
        const auto world=worldsByPlanetId.find(id);
        if(world==worldsByPlanetId.end()? !directory.gasGiants.count(id): world->second.destroyed){
            out.setstate(std::ios::failbit);
            return;
        }
        out<<id<<'\n';
    }
}
}
