#include "../src/galaxy_society.h"
#include <cassert>

int main(){
    using namespace galaxy_society;

    State tribe;
    assert(valid(tribe));
    const auto creatures=advance(tribe,Stage::Creature,64,4,.65f,.71f);
    assert(!creatures.founded && !creatures.progressReady && !tribe.founded);
    const auto extinct=advance(tribe,Stage::Tribe,0,4,.65f,.71f);
    assert(!extinct.founded && !tribe.founded);

    const auto first=advance(tribe,Stage::Tribe,64,4,.65f,.71f);
    assert(first.founded && tribe.founded && !first.progressReady);
    assert(first.dispatched.cargo==Cargo::Food && first.dispatched.from==granary);
    assert(first.dispatched.amount>0 && first.delivered.cargo==Cargo::None);
    assert(tribe.foodDeliveries==0 && valid(tribe));

    State reloaded=tribe;
    const auto arrived=advance(reloaded,Stage::Tribe,64,4,.65f,.71f);
    assert(!arrived.founded && arrived.delivered.cargo==Cargo::Food);
    assert(arrived.delivered.amount==first.dispatched.amount);
    assert(reloaded.foodDeliveries==1 && arrived.progressReady && !arrived.populationLoss);

    State rich;
    bool sharedSurplus=false;
    for(unsigned turn=0;turn<12;++turn)
        sharedSurplus=advance(rich,Stage::Tribe,72,9,.65f,.71f).progressReady || sharedSurplus;
    assert(sharedSurplus);

    auto relief=reloaded;
    relief.shipment={};
    relief.communities[granary].food=12;
    relief.communities[workshop].food=0;
    const auto emergency=advance(relief,Stage::Tribe,64,0,.04f,.71f);
    assert(emergency.populationLoss>0 && !emergency.progressReady);
    assert(emergency.dispatched.cargo==Cargo::Food && emergency.dispatched.amount==4);
    const auto reliefArrives=advance(relief,Stage::Tribe,64,0,.04f,.71f);
    assert(reliefArrives.delivered.cargo==Cargo::Food && !reliefArrives.populationLoss);
    assert(!reliefArrives.progressReady);

    State drought=reloaded;
    unsigned droughtLoss=0;
    for(unsigned turn=0;turn<12;++turn){
        const auto failed=advance(drought,Stage::Tribe,64,0,.04f,.71f);
        droughtLoss+=failed.populationLoss;
        if(failed.populationLoss)assert(!failed.progressReady);
    }
    assert(droughtLoss>0 && drought.communities[0].food==0 && drought.communities[1].food==0);
    bool recovered=false;
    for(unsigned turn=0;turn<12;++turn){
        const auto repair=advance(drought,Stage::Tribe,52,5,.65f,.71f);
        recovered=recovered || repair.progressReady;
    }
    assert(recovered && valid(drought));

    State city=reloaded;
    bool industryDelivered=false;
    for(unsigned turn=0;turn<16;++turn){
        const auto industrial=advance(city,Stage::Civilization,72,4,.65f,.76f);
        if(!industryDelivered && industrial.delivered.cargo!=Cargo::Materials)
            assert(!industrial.progressReady);
        if(industrial.delivered.cargo==Cargo::Materials){
            assert(industrial.delivered.from==workshop && industrial.delivered.amount>0);
            assert(city.communities[granary].materials>0 && city.materialDeliveries>0);
            assert(industrial.progressReady && !industrial.populationLoss);
            industryDelivered=true;
        }
    }
    assert(industryDelivered && valid(city));

    const auto deliveries=city.foodDeliveries+city.materialDeliveries;
    const auto shipment=city.shipment;
    const auto orbit=advance(city,Stage::Space,72,4,.65f,.76f);
    assert(orbit.delivered.cargo==Cargo::None && !orbit.populationLoss);
    assert(city.foodDeliveries+city.materialDeliveries==deliveries);
    assert(city.shipment.cargo==shipment.cargo && city.shipment.amount==shipment.amount);

    const auto invalidSender=unsigned(city.communities.size());
    city.shipment={Cargo::Food,invalidSender,1};
    assert(!valid(city));
    city.shipment={Cargo::Food,granary,0};
    assert(!valid(city));
    city.shipment={};
    city.communities[workshop].materials=storageCapacity+1;
    assert(!valid(city));
}
