#include "../src/galaxy_evolution.h"
#include "../src/galaxy_stage.h"
#include "../src/galaxy_planet_design.h"
#include "../src/galaxy_ocean.h"
#include <sstream>
#include "../src/galaxy_selection.h"
#include <cassert>
#include <limits>
#include <string>
using namespace galaxy_evolution;
int main(){
    using galaxy_stage::ExpeditionNotice;
    const std::wstring shortName=L"Новый мир 2";
    const auto orbit=ExpeditionNotice::Orbit,journal=ExpeditionNotice::Journal;
    assert(occupiedNotice(shortName,orbit)==L"Экспедиция отменена · на планете Новый мир 2 уже есть жители.");
    assert(occupiedNotice(shortName,journal)==occupiedNotice(shortName,orbit));
    const std::wstring suns(14,L'☀'),longName(36,L'Ю');
    assert(occupiedNotice(suns,orbit)==L"Экспедиция отменена · уже есть жители ("+suns+L").");
    assert(occupiedNotice(longName,journal)==L"Экспедиция отменена · уже есть жители ("+longName+L").");
    assert(occupiedNotice(longName,orbit)==L"Экспедиция отменена · на планете "+longName.substr(0,14)+L"… уже есть жители.");
    const std::wstring prefix(13,L'Я');
    assert(occupiedNotice(prefix+L"\U0001f30d",orbit)==L"Экспедиция отменена · уже есть жители ("+prefix+L"…).");
    static_assert(progressPercent(Stage::Cell,0)==0);
    static_assert(progressPercent(Stage::Creature,stageProgress[unsigned(Stage::Creature)]/2)==50);
    static_assert(progressPercent(Stage::Tribe,100)==100);
    static_assert(progressPercent(Stage::Space,100)==0);
    static_assert(habitatRequirement(Stage::Cell,.24f,.50f,2,.90f)==Requirement::Water);
    static_assert(habitatRequirement(Stage::Creature,.40f,.50f,0,.65f)==Requirement::Flora);
    static_assert(habitatRequirement(Stage::Tribe,.17f,.80f,8,.95f)==Requirement::Water);
    static_assert(habitatRequirement(Stage::Civilization,.40f,.44f,8,.80f)==Requirement::Atmosphere);
    static_assert(habitatRequirement(Stage::Tribe,.18f,.36f,1,.52f)==Requirement::Met);
    using galaxy_planet_design::Brush;
    using galaxy_planet_design::Design;
    using galaxy_planet_design::Tool;
    Design blueprint;
    assert(galaxy_planet_design::valid(blueprint));
    const Brush hill{0.f,1.f,0.f,.2f,.75f,Tool::Raise};
    assert(galaxy_planet_design::addBrush(blueprint,hill));
    assert(!galaxy_planet_design::addBrush(blueprint,{0.f,0.f,0.f,.2f,.75f,Tool::Raise}));
    std::stringstream blueprintStream;
    galaxy_planet_design::write(blueprintStream,blueprint);
    Design restored;
    assert(galaxy_planet_design::read(blueprintStream,restored));
    assert(restored.brushes.size()==1 && restored.brushes.front().strength==hill.strength);
    std::stringstream malformed("0 0.5 0.5 0.5 0.5 1 0 0 0 0.2 0.75 0");
    assert(!galaxy_planet_design::read(malformed,restored));
    assert(restored.brushes.size()==1);

    using galaxy_stage::CityLanding;
    using galaxy_stage::cityLanding;
    assert(cityLanding(false,false,false)==CityLanding::Surface);
    assert(cityLanding(false,true,false)==CityLanding::Surface);
    assert(cityLanding(false,true,true)==CityLanding::City);
    assert(cityLanding(true,false,true)==CityLanding::City);
    assert(cityLanding(true,false,false)==CityLanding::Unavailable);

    using galaxy_stage::CampaignSchema;
    using galaxy_stage::readCampaignSchema;
    for(unsigned i=1;i<=unsigned(galaxy_stage::currentCampaignSchema);++i)
        assert(readCampaignSchema("GALAXY"+std::to_string(i))==CampaignSchema(i));
    assert(readCampaignSchema("GALAXY")==CampaignSchema::Invalid);
    assert(readCampaignSchema("GALAXY07")==CampaignSchema::Invalid);
    assert(readCampaignSchema("GALAXY7abc")==CampaignSchema::Invalid);
    assert(readCampaignSchema("GALAXY"+std::to_string(unsigned(galaxy_stage::currentCampaignSchema)+1))==CampaignSchema::Invalid);
    using galaxy_stage::EscapeAction;
    struct SaveFrame { uint64_t now; bool cancelled,busy,expected; };
    const SaveFrame frames[]={
        {99,false,false,false}, {399,false,false,false}, {400,true,false,false},
        {400,false,true,false}, {400,false,false,true}, {401,false,false,true}
    };
    for(const auto& frame:frames)
        assert(galaxy_stage::readyToWrite(100,frame.now,frame.cancelled,frame.busy)==frame.expected);
    assert(std::wstring(galaxy_stage::interruptedExitMessage(true))==L"Выход прервался. Запись отключена.");
    assert(std::wstring(galaxy_stage::interruptedExitMessage(false))==L"Выход прервался. Вселенная сохранена.");
    assert(galaxy_stage::escapeAction(false,true,true)==EscapeAction::CloseMenu);
    assert(galaxy_stage::escapeAction(false,false,true)==EscapeAction::OpenMenu);
    assert(galaxy_stage::escapeAction(false,false,false)==EscapeAction::Back);
    assert(galaxy_stage::escapeAction(false,true,false)==EscapeAction::CloseMenu);
    assert(galaxy_stage::escapeAction(true,true,true)==EscapeAction::None);
    unsigned galaxyCounts=0;
    for(uint32_t seed=1;seed<=64;++seed)galaxyCounts|=1u<<galaxy_stage::generatedGalaxyCount(seed);
    assert(galaxyCounts==((1u<<5)|(1u<<6)|(1u<<7)|(1u<<8)));
    galaxy_stage::MapCamera universe{galaxy_stage::universeTravel};
    universe.move(-12.f,3.f);
    assert(universe.x==12.f);
    const auto sector=galaxy_stage::sectorAt(universe.x,universe.y);
    assert(sector.x>6 && sector.y<0);
    const auto nearby=galaxy_stage::sectorAt(0.f,0.f);
    const auto limit=galaxy_stage::campaignSectorLimit;
    assert(galaxy_stage::validCampaignSector({limit,-limit}));
    assert(galaxy_stage::validCampaignSector({-limit,limit}));
    assert(!galaxy_stage::validCampaignSector({limit+1,0}));
    assert(!galaxy_stage::validCampaignSector({-limit-1,0}));
    assert(!galaxy_stage::validCampaignSector({0,limit+1}));
    assert(!galaxy_stage::validCampaignSector({0,-limit-1}));
    assert(galaxy_stage::sectorGalaxyCount(42,nearby)==galaxy_stage::generatedGalaxyCount(42));
    const auto distantCount=galaxy_stage::sectorGalaxyCount(42,sector);
    assert(distantCount>=2 && distantCount<=4);
    const auto first=galaxy_stage::galaxyPlace(42,nearby,0);
    const auto again=galaxy_stage::galaxyPlace(42,nearby,0);
    const auto different=galaxy_stage::galaxyPlace(43,nearby,0);
    const auto distant=galaxy_stage::galaxyPlace(42,sector,0);
    assert(first.x==again.x && first.depth==again.depth && first.x!=different.x);
    assert(distant.x>8.f);
    assert(galaxy_stage::galaxyParallax(.2f)>galaxy_stage::galaxyParallax(1.3f));
    namespace selection=galaxy_selection;
    using selection::LossCause;
    const galaxy_ecology::Climate oceanClimate{.5f,.65f};
    constexpr float oceanWater=.6f;
    for(unsigned mobility:{1u,2u,3u}){
        galaxy_ecology::Population animals;
        galaxy_ecology::found(animals,{.42f,mobility});
        const Lineage resident{Stage::Creature,7};
        const galaxy_ecology::Asset model{42,17,9};
        auto habitat=selection::residentEcosystem(animals,resident,model,Seed::Ocean,19);
        assert(selection::introduceOcean(habitat,Seed::Ocean));
        assert(selection::valid(habitat) && selection::population(habitat,true)==selection::introductionSize);
        const auto lead=selection::leader(habitat);
        assert(lead);
        const auto& branch=habitat.branches[*lead];
        assert(branch.count==animals.count && branch.landModel==model);
        assert(branch.stage==resident.stage && branch.progress==resident.progress);
        const auto after=selection::traits(branch);
        assert(after.mobility==mobility && after.temperature==animals.traits.temperature);
        assert(galaxy_ecology::habitat(oceanClimate,after,0)==galaxy_ecology::habitat(oceanClimate,animals.traits,0));
    }
    {
        galaxy_ecology::Population cells;
        galaxy_ecology::found(cells,traits(Seed::Ocean));
        auto legacy=selection::residentEcosystem(cells,{Stage::Cell},{},Seed::Frost,0);
        assert(legacy.random==1 && legacy.branches[unsigned(Seed::Frost)].count==cells.count);
        auto& branch=legacy.branches[unsigned(Seed::Frost)];
        branch.count=selection::habitatCapacity;
        assert(selection::introduceOcean(legacy,Seed::Ocean));
        const auto countBefore=selection::population(legacy);
        assert(!selection::introduceOcean(legacy,Seed::Ocean));
        assert(selection::population(legacy)==countBefore && selection::valid(legacy));
    }
    const galaxy_ecology::Climate airless{.5f,0.f};
    assert(galaxy_ecology::habitat(airless,traits(Seed::Ocean),0)<selection::collapseFitness);
    for(unsigned seed=1;seed<=5;++seed){
        auto cells=selection::found(Seed::Ocean,seed);
        auto stock=galaxy_ocean::initialFood;
        for(unsigned turn=0;turn<5;++turn){
            galaxy_ocean::advance(stock,selection::population(cells,true),oceanWater,airless.temperature);
            const auto food=galaxy_ocean::selectionFood(stock,oceanWater);
            const auto quality=selection::oceanFitness(cells,airless,oceanWater,food);
            assert(quality>=selection::collapseFitness);
            assert(habitatRequirement(Stage::Cell,oceanWater,airless.atmosphere,0,quality)==Requirement::Atmosphere);
            selection::advance(cells,airless,0,oceanWater,food);
            assert(!selection::develop(cells,airless,0,oceanWater,0));
        }
        assert(selection::population(cells,true)==52);
        assert(selection::oceanFitness(cells,airless,oceanWater,galaxy_ocean::selectionFood(stock,oceanWater))
               >=selection::collapseFitness);
        for(const auto& line:cells.branches)assert(!line.progress);
    }
    auto mixedOcean=selection::found(Seed::Ocean,1);
    const auto fed=selection::oceanFitness(mixedOcean,airless,oceanWater,3);
    assert(fed>selection::oceanFitness(mixedOcean,airless,oceanWater,0));
    assert(selection::oceanFitness(mixedOcean,airless,.05f,0)<selection::collapseFitness);
    assert(selection::oceanFitness(mixedOcean,airless,.2f,0)>=selection::collapseFitness);
    selection::Branch animal;
    animal.stage=Stage::Creature;
    assert(selection::introduce(mixedOcean,animal));
    assert(selection::oceanFitness(mixedOcean,airless,oceanWater,3)==fed);
    assert(!selection::oceanFitness(selection::Ecosystem{},airless,oceanWater,3));

    auto earlyCells=selection::found(Seed::Ocean,1);
    auto oceanStock=galaxy_ocean::initialFood;
    for(unsigned generation=0;generation<2;++generation){
        galaxy_ocean::advance(oceanStock,selection::population(earlyCells,true),oceanWater,oceanClimate.temperature);
        selection::advance(earlyCells,oceanClimate,4,oceanWater,galaxy_ocean::selectionFood(oceanStock,oceanWater));
        assert(!selection::develop(earlyCells,oceanClimate,4,oceanWater,0));
    }
    const auto leadingCell=selection::leader(earlyCells,true);
    assert(leadingCell && earlyCells.branches[*leadingCell].count==24);
    assert(earlyCells.branches[*leadingCell].progress==0);

    auto thresholdCells=selection::found(Seed::Ocean,1);
    auto& thresholdCell=thresholdCells.branches.front();
    thresholdCell.count=emergencePopulation-1;
    thresholdCell.progress=emergenceProgress-1;
    assert(!selection::develop(thresholdCells,oceanClimate,4,oceanWater,0));
    assert(thresholdCell.stage==Stage::Cell && thresholdCell.progress==emergenceProgress-3);
    thresholdCell.count=emergencePopulation;
    assert(selection::develop(thresholdCells,oceanClimate,4,oceanWater,0));
    assert(thresholdCell.stage==Stage::Creature && thresholdCell.count==emergencePopulation);

    const auto reconcile=[](const selection::Ecosystem& before,const selection::Ecosystem& after,
                            const selection::GenerationChanges& changes){
        assert(before.branches.size()==after.branches.size());
        for(unsigned index=0;index<before.branches.size();++index){
            const auto& change=changes.branches[index];
            assert(change.deaths<=before.branches[index].count);
            assert(before.branches[index].count+change.births-change.deaths==after.branches[index].count);
        }
    };
    auto stressed=selection::found(Seed::Ocean,42,0);
    stressed.branches[0].count=1;
    stressed.branches[1].stage=Stage::Creature;
    stressed.branches[1].count=2;
    const auto beforeLoss=stressed;
    const auto losses=selection::advance(stressed,{.98f,.15f},0,0.f);
    reconcile(beforeLoss,stressed,losses);
    assert(losses.branches[0].deaths==1 && losses.branches[0].cause==LossCause::OceanLoss);
    assert(losses.branches[1].deaths==2 && losses.branches[1].cause==LossCause::Climate);
    assert(selection::population(stressed)==0);
    const auto extinctRandom=stressed.random;
    const auto extinct=selection::advance(stressed,{.5f,.82f},6,.65f);
    reconcile(stressed,stressed,extinct);
    assert(extinct.branches[0].births==0 && extinct.branches[0].deaths==0 && stressed.random==extinctRandom);

    auto limited=selection::found(Seed::Ocean,42,0);
    limited.branches[0].count=12;
    limited.branches[1].stage=Stage::Creature;
    limited.branches[1].temperature=.6f;
    limited.branches[1].count=selection::habitatCapacity;
    const auto beforeGrowth=limited;
    const auto growth=selection::advance(limited,{.5f,.82f},0,.65f);
    reconcile(beforeGrowth,limited,growth);
    assert(growth.branches[0].births==8 && growth.branches[0].deaths==0);
    assert(growth.branches[1].deaths>0 && growth.branches[1].cause==LossCause::ResourceCompetition);

    const galaxy_ecology::Climate favorableClimate{.5f,.82f};
    const auto readyBranch=[](Stage stage,unsigned progress){
        auto world=selection::found(Seed::Ocean,42,0);
        auto& branch=world.branches[0];
        branch.stage=stage;
        branch.progress=progress;
        branch.count=85;
        return world;
    };
    for(const auto stage:{Stage::Tribe,Stage::Civilization}){
        const auto progress=stageProgress[unsigned(stage)]-1;
        auto gated=readyBranch(stage,progress),supplied=gated;
        selection::develop(gated,favorableClimate,6,.65f,0,false);
        assert(gated.branches[0].stage==stage && gated.branches[0].progress==progress);
        selection::develop(supplied,favorableClimate,6,.65f,0);
        assert(supplied.branches[0].stage==Stage(unsigned(stage)+1));
    }
    auto creatureReady=readyBranch(Stage::Creature,stageProgress[unsigned(Stage::Creature)]-1);
    selection::develop(creatureReady,favorableClimate,6,.65f,0,false);
    assert(creatureReady.branches[0].stage==Stage::Tribe);
    auto spaceReady=readyBranch(Stage::Space,40);
    selection::develop(spaceReady,favorableClimate,6,.65f,0,false);
    assert(spaceReady.branches[0].progress>40);

    auto cold=selection::found(Seed::Ocean,42),warm=cold;
    const auto initial=cold;
    assert(selection::population(cold)==12 && selection::living(cold)==3);
    auto inhabited=selection::found(Seed::Ocean,42,0);
    inhabited.branches[0].count=100;
    inhabited.branches[0].stage=Stage::Space;
    assert(selection::introduceOcean(inhabited,Seed::Frost));
    assert(selection::population(inhabited,true)==12 && selection::living(inhabited,true)==3);
    assert(selection::population(inhabited,false)==100 && selection::leader(inhabited)==0u);
    assert(selection::valid(inhabited));
    for(auto& branch:inhabited.branches)
        if(branch.stage==Stage::Cell){branch.count=0;branch.progress=0;}
    auto& ready=inhabited.branches[3];
    ready.count=48;
    ready.temperature=.5f;
    ready.progress=emergenceProgress-1;
    auto coastalArrival=inhabited;
    assert(selection::develop(coastalArrival,{.5f,.82f},6,.65f,0));
    assert(coastalArrival.branches[3].count==12 && coastalArrival.branches[0].count==100 && selection::valid(coastalArrival));
    auto full=coastalArrival;
    assert(selection::introduceOcean(full,Seed::Frost));
    full.branches[4].count=50;
    full.branches[4].temperature=.5f;
    full.branches[4].progress=emergenceProgress-1;
    assert(!selection::develop(full,{.5f,.82f},6,.65f,0));
    assert(full.branches[4].stage==Stage::Cell && selection::valid(full));
    inhabited.branches[0].count=85;
    assert(selection::develop(inhabited,{.5f,.82f},6,.65f,0));
    assert(ready.stage==Stage::Creature && ready.count==15 && selection::leader(inhabited)==0u);
    for(unsigned i=0;i<20;++i){
        selection::advance(cold,{.22f,.78f},5,.65f);
        selection::advance(warm,{.78f,.78f},5,.65f);
    }
    assert(cold.branches[selection::winner(cold)].seed==Seed::Frost);
    assert(warm.branches[selection::winner(warm)].seed==Seed::Thermal);
    assert(selection::population(cold)<=100 && selection::valid(cold));
    assert(cold.random!=initial.random);
    auto frozen=cold;
    for(unsigned i=0;i<24;++i)selection::advance(frozen,{.98f,.02f},0,0.f);
    assert(selection::population(frozen)==0);
    selection::advance(frozen,{.22f,.78f},5,.65f);
    assert(selection::population(frozen)==0);
    auto original=selection::found(Seed::Ocean,42),repeat=original;
    selection::advance(original,{.5f,.72f},5,.65f);
    selection::advance(repeat,{.5f,.72f},5,.65f);
    assert(original.random==repeat.random && original.branches[0].count==repeat.branches[0].count);
    assert(original.branches[0].temperature==repeat.branches[0].temperature);
    assert(original.branches[0].temperature!=initial.branches[0].temperature);
    const auto observed=selection::modelSample(cold,0,12,Stage::Cell);
    assert(observed && cold.branches[*observed].count>0);
    auto temperate=selection::found(Seed::Ocean,921);
    for(unsigned i=0;i<130;++i){
        selection::advance(temperate,{.50f,.82f},5,.65f);
        selection::develop(temperate,{.50f,.82f},5,.65f,0);
    }
    const auto leading=selection::leader(temperate);
    assert(leading && temperate.branches[unsigned(*leading)].stage==Stage::Space);
    assert(temperate.branches[unsigned(*leading)].progress>=40);
    {
        selection::Ecosystem pool;
        pool.random=1;
        pool.branches[0].count=pool.branches[1].count=2;
        for(const unsigned slots:{4u,5u,12u}){
            unsigned shown[2]{};
            for(unsigned i=0;i<slots;++i){
                const auto sample=selection::modelSample(pool,i,slots,Stage::Cell);
                if(i>=4){assert(!sample);continue;}
                assert(sample && *sample<2);
                ++shown[*sample];
            }
            assert(shown[0]==2 && shown[1]==2);
        }
        // Too many individuals: each lineage gets one place before repeats.
        pool.branches[0].count=8;
        pool.branches[1].count=4;
        const unsigned expected[]={1,0,0,0,0,1};
        for(unsigned i=0;i<std::size(expected);++i)
            assert(selection::modelSample(pool,i,6,Stage::Cell)==expected[i]);
        assert(!selection::modelSample(pool,6,6,Stage::Cell));
        // Even the distinct lineages cannot all fit.
        assert(selection::modelSample(pool,0,1,Stage::Cell)==1u);
        assert(!selection::modelSample(pool,1,1,Stage::Cell));
        assert(!selection::modelSample(pool,0,0,Stage::Cell));
        for(auto& branch:pool.branches)branch.stage=Stage::Creature;
        pool.branches[0].count=pool.branches[1].count=2;
        pool.branches[2].count=7;
        const auto visible=[&](const selection::Branch& branch){return &branch!=&pool.branches[2];};
        const unsigned land[]={1,0,0,1};
        for(unsigned i=0;i<std::size(land);++i)
            assert(selection::modelSample(pool,i,5,Stage::Creature,visible)==land[i]);
        assert(!selection::modelSample(pool,4,5,Stage::Creature,visible));
        // Put the native resident before the visible branches to exercise the repeat filter.
        std::swap(pool.branches[0].count,pool.branches[2].count);
        assert(selection::valid(pool));
        const auto skipFirst=[&](const selection::Branch& branch){return &branch!=&pool.branches[0];};
        const unsigned filtered[]={2,1,1,2};
        for(unsigned i=0;i<std::size(filtered);++i)
            assert(selection::modelSample(pool,i,5,Stage::Creature,skipFirst)==filtered[i]);
        assert(!selection::modelSample(pool,4,5,Stage::Creature,skipFirst));
        assert(!selection::modelSample(pool,0,12,Stage::Cell));
    }
    auto laboratory=selection::found(Seed::Ocean,41,80);
    const galaxy_ecology::Asset cellAsset{11,22,33},landAsset{44,55,66};
    auto& parent=laboratory.branches[0];
    parent.progress=22;
    assert(!selection::edit(laboratory,8,cellAsset,5,1));
    assert(!selection::edit(laboratory,0,cellAsset,6,1));
    assert(selection::edit(laboratory,0,cellAsset,5,1,0xff77cc33u));
    assert(selection::population(laboratory)==80 && laboratory.branches.size()==4);
    assert(laboratory.branches[0].count==39 && laboratory.branches[3].count==1);
    assert(selection::modelSample(laboratory,0,12,Stage::Cell)==3u);
    for(unsigned i=0;i<80;++i){
        selection::advance(laboratory,{.5f,.82f},5,.65f);
        selection::develop(laboratory,{.5f,.82f},5,.65f,0);
    }
    const auto& edited=laboratory.branches[3];
    assert(edited.count>1 && edited.stage>=Stage::Creature);
    assert(edited.cellModel==cellAsset && edited.speed==5);
    assert(edited.color==0xff77cc33u);
    assert(selection::edit(laboratory,3,landAsset,4,5));
    const auto descendant=selection::modelSample(laboratory,0,5,Stage::Creature);
    assert(descendant && laboratory.branches[*descendant].landModel==landAsset);
    assert(laboratory.branches[*descendant].cellModel==cellAsset && laboratory.branches[*descendant].attack==5);
    auto contest=selection::found(Seed::Ocean,11,80);
    for(auto& branch:contest.branches){
        branch.stage=Stage::Creature;
        branch.temperature=.5f;
    }
    assert(!selection::leader(contest,true));
    auto control=contest;
    contest.branches[1].attack=5;
    for(unsigned i=0;i<16;++i){
        selection::advance(contest,{.5f,.82f},5,.65f);
        selection::advance(control,{.5f,.82f},5,.65f);
    }
    assert(selection::winner(contest)==1 && selection::winner(control)==0);
    auto playerWorld=selection::found(Seed::Ocean,11,80);
    constexpr unsigned playerSlot=0,rivalSlot=1;
    for(auto& branch:playerWorld.branches){
        branch.stage=Stage::Creature;
        branch.temperature=.5f;
        branch.count=0;
    }
    playerWorld.branches[playerSlot].count=12;
    playerWorld.branches[rivalSlot].count=68;
    playerWorld.branches[rivalSlot].attack=5;
    for(unsigned turn=0;turn<130;++turn){
        selection::advance(playerWorld,{.5f,.82f},5,.65f,{},playerSlot);
        selection::develop(playerWorld,{.5f,.82f},5,.65f,0);
        assert(selection::valid(playerWorld));
    }
    assert(playerWorld.branches[playerSlot].stage==Stage::Space);
    auto mixed=selection::found(Seed::Ocean,15,100);
    assert(selection::oceanIntroduction(mixed,Seed::Ocean)!=Seed::Ocean);
    selection::Branch immigrant;
    immigrant.stage=Stage::Creature;
    immigrant.landModel=landAsset;
    assert(selection::introduce(mixed,immigrant));
    assert(selection::population(mixed,true)==100 && selection::population(mixed,false)==12);
    mixed.branches.back().count=100;
    assert(selection::introduce(mixed,immigrant));
    assert(selection::population(mixed,false)==112 && selection::valid(mixed));
    assert(!selection::introduce(mixed,immigrant));
    auto dryMixed=mixed;
    selection::advance(mixed,{.5f,.85f},5,.75f);
    selection::advance(dryMixed,{.5f,.85f},5,.01f);
    assert(selection::population(mixed,true)>selection::population(dryMixed,true));
    assert(selection::population(mixed,false)==selection::population(dryMixed,false));
    assert(mixed.branches[3].count==dryMixed.branches[3].count);
    assert(selection::valid(mixed) && selection::valid(dryMixed));
    auto crowded=selection::found(Seed::Ocean,13,84);
    assert(selection::introduce(crowded,immigrant));
    crowded.branches[0].progress=emergenceProgress-1;
    crowded.branches.back().count=100;
    assert(selection::introduce(crowded,immigrant));
    selection::develop(crowded,{.5f,.85f},5,.65f,0);
    assert(crowded.branches[0].stage==Stage::Cell);
    crowded.branches[3].count=99;
    crowded.branches.back().count=0;
    selection::develop(crowded,{.5f,.85f},5,.65f,0);
    assert(crowded.branches[0].stage==Stage::Creature && crowded.branches[0].count==12);
    assert(selection::population(crowded,false)==111 && selection::valid(crowded));
    Lineage ocean, neighbour, desert, ice;
    galaxy_ecology::Population waterLife, otherLife, dryLife, coldLife;
    found(ocean,waterLife,Seed::Ocean,1);
    found(neighbour,otherLife,Seed::Thermal,2);
    found(desert,dryLife,Seed::Ocean,3);
    found(ice,coldLife,Seed::Ocean,4);
    assert(!contact(ocean,neighbour,100,100,1,2));
    unsigned advances=0;
    for(int i=0;i<100;++i){
        advances+=unsigned(advance(ocean,waterLife,{.5f,.71f},4,.62f));
        advance(neighbour,otherLife,{.76f,.76f},3,.52f);
        assert(!advance(desert,dryLife,{.97f,.09f},0,.02f));
        assert(!advance(ice,coldLife,{.05f,.12f},2,.6f));
    }
    assert(advances==4 && ocean.stage==Stage::Space && neighbour.stage==Stage::Space);
    assert(dryLife.count==0 && ice.stage==Stage::Cell);
    assert(contact(ocean,neighbour,waterLife.count,otherLife.count,1,2));
    assert(!contact(ocean,neighbour,waterLife.count,otherLife.count,1,1));
    auto descendants=ocean;
    assert(!contact(ocean,descendants,80,80,1,2));
    Lineage existingEmpire{Stage::Space,40,0,false,5,0,0};
    assert(contact(ocean,existingEmpire,80,80,1,5));
    assert(canSettle(ocean,waterLife.count,.87f));
    assert(!canSettle(ocean,waterLife.count,.52f));
    constexpr uint32_t newWorldId=124715012;
    constexpr unsigned newWorldPopulation=78;
    const Lineage firstExpedition{Stage::Space,expeditionReadiness,46,true,newWorldId,5,0};
    const galaxy_ecology::Traits newWorldTraits{.541961432f,3};
    const galaxy_ecology::Climate lawkis{.53f,.15f};
    const auto prepared=settlementPlan(firstExpedition,newWorldPopulation,newWorldTraits,lawkis,0,true);
    assert(prepared && prepared->temperature==lawkis.temperature && prepared->atmosphere>lawkis.atmosphere);
    assert(canSettle(firstExpedition,newWorldPopulation,galaxy_ecology::habitat(*prepared,newWorldTraits,0)));
    assert(!settlementPlan(firstExpedition,newWorldPopulation,newWorldTraits,lawkis,0,false));
    assert(!settlementPlan(firstExpedition,settlementPopulation-1,newWorldTraits,lawkis,0,true));
    auto unready=firstExpedition;
    --unready.progress;
    assert(!settlementPlan(unready,newWorldPopulation,newWorldTraits,lawkis,0,true));
    unready=firstExpedition;
    ++unready.settlements;
    const galaxy_ecology::Climate hospitable{.54f,settlementAtmosphere};
    assert(!settlementPlan(unready,newWorldPopulation,newWorldTraits,lawkis,0,true));
    assert(!settlementPlan(unready,newWorldPopulation,newWorldTraits,hospitable,0,false));
    assert(!settlementPlan(firstExpedition,newWorldPopulation,newWorldTraits,{1,1},0,true));
    const auto natural=settlementPlan(firstExpedition,newWorldPopulation,newWorldTraits,hospitable,0,false);
    assert(natural && natural->atmosphere==hospitable.atmosphere);
    assert(valid(ocean));
    assert(seedForClimate(.22f)==Seed::Frost);
    assert(seedForClimate(.50f)==Seed::Ocean);
    assert(seedForClimate(.82f)==Seed::Thermal);
    assert(simulationDue(true,4.f));
    assert(!simulationDue(false,4.f));
    assert(!simulationDue(true,3.f));

    using galaxy_stage::HabitatSite;
    HabitatSite coast(500.f,false);
    assert(!coast.consider(491.f));
    assert(!coast.consider(500.f));
    assert(coast.consider(532.f));
    assert(coast.consider(507.f));
    assert(!coast.consider(505.f));
    assert(coast.found());

    HabitatSite underwater(500.f,true);
    assert(!underwater.consider(512.f));
    assert(underwater.consider(480.f));
    assert(underwater.consider(492.f));
    assert(!underwater.consider(498.f));

    HabitatSite flooded(500.f,false);
    assert(!flooded.consider(495.f));
    assert(!flooded.consider(std::numeric_limits<float>::infinity()));
    assert(!flooded.found() && flooded.hasTerrain());
    HabitatSite invalid(500.f,false);
    assert(!invalid.consider(0.f) && !invalid.consider(std::numeric_limits<float>::quiet_NaN()));
    assert(!invalid.hasTerrain());
    HabitatSite dry(0.f,false);
    assert(dry.consider(500.f));
    assert(!dry.consider(496.f));
    HabitatSite noOcean(0.f,true);
    assert(!noOcean.consider(500.f) && !noOcean.found());
    const std::array<float,10> basin{.01f,.02f,.03f,.04f,.05f,.06f,.07f,.08f,.09f,.9f};
    for(int tenth=0;tenth<=10;++tenth){
        const float tide=galaxy_stage::shorelineHeight(basin,float(tenth)/10.f);
        assert(std::count_if(basin.begin(),basin.end(),[tide](float h){return h<tide;})==tenth);
    }
    assert(galaxy_stage::wildlifeZoom(26.f,1.f)<26.f);
    assert(galaxy_stage::wildlifeZoom(26.f,-60.f)==72.f);
    assert(galaxy_stage::wildlifeZoom(26.f,60.f)==9.f);
    assert(galaxy_stage::wildlifeZoom(26.f,0.f)==26.f);
    assert(galaxy_stage::needsPopulationView(Stage::Tribe, Stage::Creature, 60, true));
    assert(galaxy_stage::needsPopulationView(Stage::Creature, Stage::Creature, 12, false));
    assert(!galaxy_stage::needsPopulationView(Stage::Tribe, Stage::Tribe, 60, true));
    assert(!galaxy_stage::needsPopulationView(Stage::Space, Stage::Tribe, 86, false));
    assert(!galaxy_stage::needsPopulationView(Stage::Space, Stage::Space, 86, false));
    assert(!galaxy_stage::needsPopulationView(Stage::Space, Stage::Creature, 0, false));
    assert(!galaxy_stage::needsPopulationView(Stage::Cell, Stage::Creature, 12, false));
    assert(galaxy_stage::systemCameraDistance(7.5f,.42f)>12.f);
    assert(galaxy_stage::systemCameraDistance(7.5f,1.f)>20.f);
    assert(galaxy_stage::systemCameraDistance(100.f,1.f)==275.f);
    using galaxy_stage::StaffPhase;
    constexpr uint32_t staffTarget=81, differentSurface=82, missingSurface=0;
    constexpr uint64_t requestedAt=1000, applyAt=3400;
    assert(galaxy_stage::staffPhase(staffTarget,staffTarget,requestedAt,applyAt)==StaffPhase::Preparing);
    assert(galaxy_stage::staffPhase(staffTarget,staffTarget,applyAt,applyAt)==StaffPhase::Applying);
    assert(galaxy_stage::staffPhase(staffTarget,differentSurface,applyAt,applyAt)==StaffPhase::Interrupted);
    assert(galaxy_stage::staffPhase(staffTarget,missingSurface,applyAt,applyAt)==StaffPhase::Interrupted);
    assert(galaxy_stage::staffProgress(requestedAt,requestedAt,applyAt)==0u);
    assert(galaxy_stage::staffProgress(2200,requestedAt,applyAt)==50u);
    assert(galaxy_stage::staffProgress(applyAt+700,requestedAt,applyAt)==100u);
    using galaxy_stage::SettlementRefresh;
    const SettlementRefresh cityRefresh{staffTarget,Stage::Civilization};
    const SettlementRefresh tribeRefresh{staffTarget,Stage::Tribe};
    assert(!galaxy_stage::needsSettlementRefresh(cityRefresh,differentSurface,{}));
    assert(galaxy_stage::needsSettlementRefresh(cityRefresh,staffTarget,{}));
    assert(!galaxy_stage::needsSettlementRefresh(cityRefresh,staffTarget,cityRefresh));
    assert(galaxy_stage::needsSettlementRefresh(cityRefresh,staffTarget,tribeRefresh));
    assert(galaxy_stage::canResumeSettlementRefresh(tribeRefresh,cityRefresh));
    assert(!galaxy_stage::canResumeSettlementRefresh(cityRefresh,tribeRefresh));
    assert(!galaxy_stage::canResumeSettlementRefresh(tribeRefresh,{staffTarget,Stage::Cell}));
    assert(!galaxy_stage::canResumeSettlementRefresh(cityRefresh,{differentSurface,Stage::Civilization}));
    using galaxy_stage::SettlementBuild;
    bool owned=false,builderCalled=false,saveCalled=false;
    const auto build=[&]{builderCalled=true;return true;};
    const auto fail=[&]{assert(owned && !builderCalled);saveCalled=true;return false;};
    assert(galaxy_stage::buildUniverseSettlement(owned,fail,build)==SettlementBuild::SaveRejected);
    assert(!owned && saveCalled && !builderCalled);
    const auto persist=[&]{assert(owned && !builderCalled);saveCalled=true;return true;};
    const auto noNativeData=[&]{builderCalled=true;return false;};
    assert(galaxy_stage::buildUniverseSettlement(owned,persist,noNativeData)==SettlementBuild::Unavailable);
    assert(owned && builderCalled);
    saveCalled=builderCalled=false;
    assert(galaxy_stage::buildUniverseSettlement(owned,fail,build)==SettlementBuild::Built);
    assert(owned && !saveCalled && builderCalled);
    assert(galaxy_stage::settlementAbandoned(true,0,Stage::Civilization,Stage::Civilization));
    assert(galaxy_stage::settlementAbandoned(true,12,Stage::Creature,Stage::Civilization));
    assert(!galaxy_stage::settlementAbandoned(true,12,Stage::Space,Stage::Civilization));
    assert(!galaxy_stage::settlementAbandoned(false,0,Stage::Space,Stage::Civilization));
    assert(galaxy_stage::settlementAbandoned(true,12,Stage::Cell,Stage::Tribe));
    assert(!galaxy_stage::settlementAbandoned(true,12,Stage::Tribe,Stage::Tribe));
    auto land=selection::found(Seed::Ocean,17,80);
    land.branches[0].stage=Stage::Creature;
    assert(selection::leader(land)==0u && selection::modelSample(land,0,5,Stage::Creature)==0u);
    land.branches[1].stage=Stage::Creature;
    assert(selection::leader(land)==0u && selection::modelSample(land,0,5,Stage::Creature)==1u);
    const auto excludeNative=[&](const selection::Branch& branch){return &branch!=&land.branches[1];};
    for(unsigned slot=0;slot<5;++slot)
        assert(selection::modelSample(land,slot,5,Stage::Creature,excludeNative)==0u);
    land.branches[0].count=0;
    assert(!selection::modelSample(land,0,5,Stage::Creature,excludeNative));
    assert(selection::modelSample(land,0,5,Stage::Creature)==1u);
    assert(galaxy_stage::nearerSurfaceHit(8.f,12.f));
    assert(!galaxy_stage::nearerSurfaceHit(12.f,8.f));
    assert(!galaxy_stage::nearerSurfaceHit(8.f,8.f));
    assert(!galaxy_stage::nearerSurfaceHit(-1.f,8.f));
    assert(!galaxy_stage::nearerSurfaceHit(std::numeric_limits<float>::quiet_NaN(),8.f));
    assert(galaxy_stage::terraformStep(.95f, true)==1.f);
    assert(galaxy_stage::terraformStep(.05f, false)==0.f);
    assert(galaxy_stage::terraformStep(.30f, true)>.30f);
    assert(galaxy_stage::canObserveCells(.50f,12));
    assert(!galaxy_stage::canObserveCells(.17f,12));
    assert(!galaxy_stage::canObserveCells(.50f,0));
    std::vector<galaxy_stage::ProjectedStar> stars{{42,{100,80},3},{12,{100,80},2},{1,{101,80},0}};
    const auto pick=[&](float x){return galaxy_stage::pickStar(x,80,1280,720,stars);};
    assert(galaxy_stage::chartIndex(stars,12)==1);
    auto reordered=stars;
    std::swap(reordered[1],reordered[2]);
    assert(galaxy_stage::chartIndex(reordered,12)==2);
    assert(galaxy_stage::chartIndex(reordered,99)==0);
    assert(!stars[2].project({1400,360},1280,720));
    assert(stars[2].projected && stars[2].point.x==1400 && !stars[2].depth);
    assert(stars[2].project({101,80},1280,720));
    assert(stars[2].projected && pick(101)==1u); // route endpoint, not a click target
    stars[2].resetProjection();
    assert(!stars[2].projected && pick(101)==1u);
    stars[0].point.x=121;
    assert(pick(121)==0u && pick(100)==1u && !pick(-1) && !pick(300));
    std::reverse(stars.begin(),stars.end());
    assert(stars[*pick(121)].id==42);
    galaxy_stage::MapCamera camera;
    camera.zoomAt(.20f,-.13f,2.f);
    const auto fixed=camera.project(.20f,-.13f);
    assert(std::abs(fixed.x-.20f)<.0001f && std::abs(fixed.y+.13f)<.0001f);
    camera.move(.30f,0.f);
    assert(camera.project(.20f,-.13f).x>fixed.x);
    camera.zoomAt(0.f,0.f,999.f);
    assert(camera.zoom==galaxy_stage::MapCamera::maximumZoom);
    ocean.progress=neighbour.progress=existingEmpire.progress=40;
    assert(localContact(ocean,existingEmpire,90,90,1,2,true));
    assert(!localContact(ocean,neighbour,90,90,1,2,false));
    assert(!localContact(ocean,existingEmpire,90,90,1,1,true));
    assert(!independentColony(ocean,true));
    ocean.settlements=1;
    assert(independentColony(ocean,true) && !independentColony(ocean,false));
    using galaxy_stage::LandingResult;
    using galaxy_stage::LandingOverview;
    constexpr uint32_t targetPlanet=42,differentPlanet=43,noSurface=0;
    assert(galaxy_stage::landingResult(targetPlanet,noSurface,false,LandingOverview::Pending)==LandingResult::Waiting);
    assert(galaxy_stage::landingResult(targetPlanet,targetPlanet,false,LandingOverview::Pending)==LandingResult::Preparing);
    assert(galaxy_stage::landingResult(targetPlanet,targetPlanet,false,LandingOverview::Ready)==LandingResult::Arrived);
    assert(galaxy_stage::landingResult(targetPlanet,differentPlanet,false,LandingOverview::Pending)==LandingResult::WrongWorld);
    assert(galaxy_stage::landingResult(targetPlanet,noSurface,true,LandingOverview::Pending)==LandingResult::TimedOut);
    assert(galaxy_stage::landingResult(targetPlanet,targetPlanet,true,LandingOverview::Pending)==LandingResult::OverviewUnavailable);
    assert(galaxy_stage::landingResult(targetPlanet,targetPlanet,true,LandingOverview::Ready)==LandingResult::Arrived);
}
