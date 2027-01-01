#pragma once
#include "galaxy_evolution.h"
#include <optional>

namespace galaxy_selection {
using galaxy_evolution::Seed;
using galaxy_evolution::Stage;

struct Branch {
    unsigned count=0;
    float temperature=.5f;
    float cooperation=.5f;
    Stage stage=Stage::Cell;
    unsigned progress=0;
    Seed seed=Seed::Ocean;
    galaxy_ecology::Asset cellModel, landModel;
    unsigned speed=0, attack=0;
    uint32_t color=0;
};
constexpr unsigned founderCount=3, maximumBranches=100, maximumTrait=5;
constexpr unsigned habitatCapacity=100, introductionSize=12, introductionCapacity=habitatCapacity+introductionSize;
constexpr unsigned maximumPopulation=2*introductionCapacity;
struct Ecosystem {
    std::vector<Branch> branches=std::vector<Branch>(founderCount);
    uint32_t random=0;
    Ecosystem(){for(unsigned i=0;i<founderCount;++i)branches[i].seed=Seed(i);}
};

enum class LossCause { ResourceCompetition, Climate, OceanLoss };
struct BranchChange {
    // The model tracks net headcount per branch, without individual turnover.
    unsigned births=0, deaths=0;
    LossCause cause=LossCause::ResourceCompetition;
};
struct GenerationChanges {
    std::array<BranchChange,maximumBranches> branches{};
};

inline unsigned population(const Ecosystem& world){
    unsigned total=0;
    for(const auto& branch:world.branches)total+=branch.count;
    return total;
}
inline unsigned population(const Ecosystem& world,bool aquatic){
    unsigned total=0;
    for(const auto& branch:world.branches)if((branch.stage==Stage::Cell)==aquatic)total+=branch.count;
    return total;
}
inline unsigned living(const Ecosystem& world){
    unsigned total=0;
    for(const auto& branch:world.branches)total+=unsigned(branch.count!=0);
    return total;
}
inline unsigned living(const Ecosystem& world,bool aquatic){
    return unsigned(std::count_if(world.branches.begin(),world.branches.end(),[aquatic](const Branch& branch){
        return branch.count && (branch.stage==Stage::Cell)==aquatic;
    }));
}
inline unsigned winner(const Ecosystem& world){
    return unsigned(std::max_element(world.branches.begin(),world.branches.end(),
        [](const Branch& a,const Branch& b){return a.count<b.count;})-world.branches.begin());
}
inline std::optional<unsigned> leader(const Ecosystem& world,bool aquatic=false){
    std::optional<unsigned> best;
    for(unsigned i=0;i<world.branches.size();++i){
        const auto& branch=world.branches[i];
        if(!branch.count || (aquatic && branch.stage!=Stage::Cell))continue;
        if(!best){best=i;continue;}
        const auto& incumbent=world.branches[*best];
        if(branch.stage>incumbent.stage || (branch.stage==incumbent.stage && branch.count>incumbent.count))best=i;
    }
    return best;
}
inline galaxy_ecology::Traits traits(const Branch& branch){
    auto result=galaxy_evolution::traits(branch.seed);
    result.temperature=branch.temperature;
    result.mobility=std::max(result.mobility,1u+(branch.speed>0)+(branch.speed>=4));
    return result;
}
// A transplanted land creature has no cell ancestor. The founder supplies base
// mobility, while the saved animal supplies its own temperature and appearance.
inline Ecosystem residentEcosystem(const galaxy_ecology::Population& population,
                                   const galaxy_evolution::Lineage& lineage,galaxy_ecology::Asset model,
                                   Seed cell,uint32_t planet){
    Ecosystem world;
    world.random=planet?planet:1;
    if(lineage.stage!=Stage::Cell){
        for(const auto& founder:world.branches){
            if(traits(founder).mobility==population.traits.mobility){
                cell=founder.seed;
                break;
            }
        }
    }
    auto& resident=world.branches[unsigned(cell)];
    resident.count=population.count;
    resident.temperature=population.traits.temperature;
    resident.stage=lineage.stage;
    resident.progress=lineage.progress;
    resident.landModel=model;
    return world;
}
inline bool addBranch(Ecosystem& world,const Branch& branch){
    const auto free=std::find_if(world.branches.begin()+founderCount,world.branches.end(),
        [](const Branch& candidate){return !candidate.count;});
    if(free!=world.branches.end())*free=branch;
    else if(world.branches.size()<maximumBranches)world.branches.push_back(branch);
    else return false;
    return true;
}
inline bool canIntroduce(const Ecosystem& world,bool aquatic){
    return population(world,aquatic)<=habitatCapacity &&
        (world.branches.size()<maximumBranches ||
         std::any_of(world.branches.begin()+founderCount,world.branches.end(),[](const Branch& branch){return !branch.count;}));
}
inline bool introduce(Ecosystem& world,Branch branch){
    const bool aquatic=branch.stage==Stage::Cell;
    if(!canIntroduce(world,aquatic))return false;
    branch.count=introductionSize;
    return addBranch(world,branch);
}
inline Seed oceanIntroduction(const Ecosystem& world,Seed likely){
    std::array<unsigned,founderCount> census{};
    for(const auto& branch:world.branches)
        if(branch.stage==Stage::Cell)census[unsigned(branch.seed)]+=branch.count;
    unsigned candidate=unsigned(likely);
    for(unsigned i=0;i<census.size();++i)if(census[i]<census[candidate])candidate=i;
    return Seed(candidate);
}
inline bool edit(Ecosystem& world,unsigned index,galaxy_ecology::Asset asset,unsigned speed,unsigned attack,uint32_t color=0){
    if(index>=world.branches.size() || !world.branches[index].count || !asset.instance ||
       speed>maximumTrait || attack>maximumTrait)return false;
    auto child=world.branches[index];
    child.count=1;
    if(child.stage==Stage::Cell){child.cellModel=asset;child.color=color;}
    else child.landModel=asset;
    child.speed=speed;
    child.attack=attack;
    if(!addBranch(world,child))return false;
    --world.branches[index].count;
    return true;
}
inline bool valid(const Ecosystem& world){
    if(world.branches.size()<founderCount || world.branches.size()>maximumBranches)return false;
    for(const auto& branch:world.branches)
        if(branch.count>100 || !galaxy_ecology::normalized(branch.temperature) ||
           !galaxy_ecology::normalized(branch.cooperation) || branch.stage>Stage::Space || branch.progress>100 ||
           branch.seed>Seed::Thermal || branch.speed>maximumTrait || branch.attack>maximumTrait)return false;
    return population(world,true)<=introductionCapacity && population(world,false)<=introductionCapacity &&
        (world.random || !population(world));
}
inline Ecosystem found(Seed seed,uint32_t random,unsigned count=12){
    Ecosystem world;
    world.random=random?random:1;
    const auto others=count/4;
    for(unsigned i=0;i<world.branches.size();++i){
        const auto recipe=Seed(i);
        const auto size=recipe==seed?count-others*2:others;
        auto& branch=world.branches[i];
        branch.count=size;
        branch.temperature=galaxy_evolution::traits(recipe).temperature;
        branch.cooperation=.38f+.12f*float(i);
    }
    return world;
}
inline bool introduceOcean(Ecosystem& world,Seed likely){
    if(!canIntroduce(world,true))return false;
    if(!population(world,true)){
        auto candidate=world;
        const auto founders=found(likely,world.random,introductionSize);
        bool complete=true;
        for(const auto& branch:founders.branches)
            if(!addBranch(candidate,branch)){complete=false;break;}
        if(complete){world=std::move(candidate);return true;}
    }
    Branch cells;
    cells.seed=oceanIntroduction(world,likely);
    cells.temperature=galaxy_evolution::traits(cells.seed).temperature;
    return introduce(world,cells);
}
inline float draw(uint32_t& state){
    state=1664525u*state+1013904223u;
    if(!state)state=1;
    return float(state>>8)/16777216.f;
}
template <class Include>
std::optional<unsigned> modelSample(const Ecosystem& world,unsigned index,unsigned slots,Stage stage,Include include){
    if(index>=slots)return {};
    unsigned size=0,living=0;
    const auto matches=[&](const Branch& branch){
        return branch.count && (branch.stage==Stage::Cell)==(stage==Stage::Cell) && include(branch);
    };
    // Show distinct lineages, including a newly edited founder, before repeating abundant models.
    for(unsigned i=unsigned(world.branches.size());i>0;--i){
        const auto& branch=world.branches[i-1];
        if(!matches(branch))continue;
        if(index==living++)return i-1;
        size+=branch.count-1;
    }
    const auto repeatIndex=index-living;
    if(repeatIndex>=size)return {};
    const auto repeatSlots=std::min(size,slots-living);
    auto rank=repeatIndex*size/repeatSlots;
    for(unsigned i=0;i<world.branches.size();++i){
        if(!matches(world.branches[i]))continue;
        const auto count=world.branches[i].count-1;
        if(rank<count)return i;
        rank-=count;
    }
    return {};
}
inline std::optional<unsigned> modelSample(const Ecosystem& world,unsigned index,unsigned slots,Stage stage){
    return modelSample(world,index,slots,stage,[](const Branch&){return true;});
}
constexpr float collapseFitness=.28f;
struct Competition {
    std::array<float,maximumBranches> weights{};
    float sum=0.f;
};
inline float meanFitness(const Ecosystem& world,unsigned size,galaxy_ecology::Climate habitat,
                         unsigned food,bool aquatic,float waterFitness,Competition* competition){
    if(!size)return 0.f;
    float average=0.f;
    for(unsigned i=0;i<world.branches.size();++i){
        const auto& branch=world.branches[i];
        if(!branch.count || (branch.stage==Stage::Cell)!=aquatic)continue;
        float fitness=galaxy_ecology::habitat(habitat,traits(branch),food);
        if(aquatic)fitness*=waterFitness;
        if(branch.stage>=Stage::Tribe)fitness=std::clamp(fitness*(.83f+.28f*branch.cooperation),0.f,1.f);
        average+=fitness*float(branch.count)/float(size);
        if(!competition)continue;
        const float resourceBonus=.09f*float(branch.speed)+
            (branch.stage==Stage::Cell?.04f:.12f)*float(branch.attack);
        const float upkeep=(food<2?.075f:.025f)*float(branch.speed+branch.attack);
        competition->weights[i]=float(branch.count)*(.20f+fitness*fitness)*std::max(.20f,1.f+resourceBonus-upkeep);
        competition->sum+=competition->weights[i];
    }
    return average;
}
inline float waterFactor(float water){
    constexpr float fullWaterSupply=.25f;
    return std::min(1.f,water/fullWaterSupply);
}
inline float oceanFitness(const Ecosystem& world,galaxy_ecology::Climate climate,float water,unsigned food){
    return meanFitness(world,population(world,true),galaxy_evolution::populationClimate(Stage::Cell,climate),
                       food,true,waterFactor(water),nullptr);
}
inline void advanceHabitat(Ecosystem& world,galaxy_ecology::Climate climate,unsigned flora,float water,bool aquatic,
                           uint32_t random,GenerationChanges& changes,std::optional<unsigned> aquaticFood={},
                           std::optional<unsigned> playerHerd={}){
    const auto size=population(world,aquatic);
    if(!size)return;
    const auto habitat=aquatic?galaxy_evolution::populationClimate(Stage::Cell,climate):climate;
    const auto food=aquatic?aquaticFood.value_or(unsigned(water*6.f)):flora;
    const float waterFitness=waterFactor(water);
    Competition competition;
    const float average=meanFitness(world,size,habitat,food,aquatic,waterFitness,&competition);
    auto& [weights,sum]=competition;
    const int capacity=int(average*float(habitatCapacity));
    const int change=average<collapseFitness?-std::max(3,int(size)/3):std::clamp((capacity-int(size))/5,-12,8);
    const unsigned next=unsigned(std::clamp(int(size)+change,0,int(habitatCapacity)));
    // The player herd occupies a breeding territory of its own. Other land species
    // compete for the remaining capacity instead of replacing the player's lineage.
    unsigned reserved=0;
    if(!aquatic && playerHerd && *playerHerd<world.branches.size()){
        const auto& herd=world.branches[*playerHerd];
        if(herd.count && herd.stage!=Stage::Cell && water>=galaxy_evolution::emergenceWater && flora &&
           galaxy_ecology::habitat(climate,traits(herd),flora)>=galaxy_evolution::viableHabitat){
            reserved=std::min(next,herd.count+2);
            sum-=weights[*playerHerd];
            if(sum<=.0001f){reserved=next;sum=0.f;}
        }
    }
    // Systematic sampling shares the available habitat and lets rare branches go extinct.
    const float offset=draw(random);
    float cumulative=0.f;
    unsigned allocated=0;
    for(unsigned i=0;i<world.branches.size();++i){
        auto& branch=world.branches[i];
        if(!branch.count || (branch.stage==Stage::Cell)!=aquatic)continue;
        const auto before=branch.count;
        if(reserved && playerHerd==i)branch.count=reserved;
        else{
            cumulative+=weights[i];
            const unsigned available=next-reserved;
            const unsigned upper=sum>0.f?std::min(available,unsigned(float(available)*cumulative/sum+offset)):0u;
            branch.count=upper-allocated;
            allocated=upper;
        }
        auto& outcome=changes.branches[i];
        if(branch.count>before)outcome.births=branch.count-before;
        else if(branch.count<before){
            outcome.deaths=before-branch.count;
            // Attribute a loss to climate or water only when it can cause severe stress with ample food.
            constexpr unsigned abundantFood=6;
            const float bestClimateFitness=galaxy_ecology::habitat(habitat,traits(branch),abundantFood);
            if(aquatic && (water<=0.f ||
               (bestClimateFitness>=collapseFitness && bestClimateFitness*waterFitness<collapseFitness)))
                outcome.cause=LossCause::OceanLoss;
            else if(bestClimateFitness<collapseFitness)outcome.cause=LossCause::Climate;
        }
        if(branch.count){
            const float mutation=.10f/std::sqrt(float(branch.count));
            branch.temperature=std::clamp(branch.temperature+(draw(random)-.5f)*mutation,0.f,1.f);
            branch.cooperation=std::clamp(branch.cooperation+(draw(random)-.5f)*mutation,0.f,1.f);
        }
    }
}
inline GenerationChanges advance(Ecosystem& world,galaxy_ecology::Climate climate,unsigned flora,float water,
                                 std::optional<unsigned> aquaticFood={},std::optional<unsigned> playerHerd={}){
    GenerationChanges changes;
    if(!population(world))return changes;
    draw(world.random);
    advanceHabitat(world,climate,flora,water,true,world.random,changes,aquaticFood);
    advanceHabitat(world,climate,flora,water,false,world.random^0x9e3779b9u,changes,{},playerHerd);
    return changes;
}
inline bool develop(Ecosystem& world,galaxy_ecology::Climate climate,unsigned flora,float water,unsigned exchanges,
                    bool settlementProgressReady=true,std::optional<bool> industrialProgressReady={}){
    unsigned land=population(world,false);
    const unsigned landingLimit=std::min(introductionCapacity,std::max(habitatCapacity,land+introductionSize));
    bool emerged=false;
    for(unsigned i=0;i<world.branches.size();++i){
        auto& branch=world.branches[i];
        if(!branch.count){branch.progress=0;continue;}
        if((branch.stage==Stage::Tribe && !settlementProgressReady) ||
           (branch.stage==Stage::Civilization && !industrialProgressReady.value_or(settlementProgressReady)))continue;
        galaxy_ecology::Population census{branch.count,0,traits(branch),0};
        galaxy_evolution::Lineage history{branch.stage,branch.progress,0,true,0,
            branch.stage>=Stage::Civilization?exchanges:0,0};
        if(branch.stage==Stage::Cell)galaxy_evolution::advanceProgress(history,census,climate,flora,water);
        else galaxy_evolution::advance(history,census,climate,flora,water);
        if(branch.stage==Stage::Cell && history.stage!=Stage::Cell){
            if(land>=landingLimit){
                branch.progress=galaxy_evolution::emergenceProgress-1;
                continue;
            }
            branch.count=std::min(branch.count,landingLimit-land);
            land+=branch.count;
            emerged=true;
        }
        branch.stage=history.stage;
        branch.progress=history.progress;
    }
    return emerged;
}
}
