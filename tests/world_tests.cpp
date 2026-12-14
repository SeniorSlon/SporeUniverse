#include "../src/world.h"
#include <cassert>
#include <iostream>
#include <sstream>
using namespace living;

static void advance(World& w,float seconds){
    for(;seconds>=.25f;seconds-=.25f)w.tick(.25f);
    if(seconds>0)w.tick(seconds);
}
static std::string saved(const World& w){
    std::ostringstream out;assert(w.save(out));return out.str();
}
static World restored(const std::string& s){
    std::istringstream in(s);World w;assert(w.load(in));return w;
}
template<typename Predicate> static void until(World& w,float limit,Predicate done){
    for(float t=0;t<limit;t+=.25f){if(done())return;w.tick(.25f);}
    bool reached=done();if(!reached)std::cerr<<saved(w);assert(reached);
}
static void settle(World& w,int form){
    assert(w.objective()==0);
    auto ocean=w.position(1),quarry=w.position(2);
    // Sun on the highland melts real ice and drains into the dry estuary.
    w.select(2);float before=w.snow(0,2),river=w.water(0,0);
    w.climate(true);assert(w.snow(0,2)<before && w.water(0,0)>river);
    w.select(0);w.climate(false);assert(w.communities[0].destination==0);
    until(w,180,[&]{return w.dna==25;});
    assert(w.communities[0].roads==3 && w.communities[0].shore==0);
    assert(w.communities[1].loads && w.communities[2].loads);
    assert(w.position(1)!=ocean && w.position(2)!=quarry);
    assert(w.evolve(form) && !w.evolve(form));
}
static void approach(World& w){
    w.select(w.communities[0].shore);
    for(int i=0;i<6000 && !w.docked;i++){
        float heading=w.targetBearing();
        if(w.withinContactRange())heading-=w.selected*pi/2;
        w.turn(wrap(heading-w.angle));
        if(!w.withinContactRange())w.stroke();else w.bridge();
        w.tick(.25f);
    }
    assert(w.docked && w.routes[w.target].known);
}
static void trip(World& w,int kind){
    until(w,300,[&]{return w.expedition(kind);});
    assert(w.party.active);assert(!w.separate() && !w.expedition(kind));
    int from=w.party.from,to=w.party.to,amount=w.party.amount;
    advance(w,3);
    auto original=saved(w);
    auto copy=restored(original);assert(saved(copy)==original);
    until(w,25,[&]{return !w.party.active;});until(copy,25,[&]{return !copy.party.active;});assert(saved(w)==saved(copy));
    assert(!w.party.active && (w.routes[w.target].missions&(1<<kind)));
    assert(std::any_of(w.history.begin(),w.history.end(),[&](const Record& e){
        return e.type==Exchange && e.kind==kind && e.from==from && e.to==to && e.amount==amount;}));
}
static void establishHighland(World& w){
    if(w.communities[0].roads&4)return;
    w.select(2);w.climate(true);w.climate(false);
    assert(w.call(2));
    until(w,180,[&]{return (w.communities[0].roads&4)!=0;});
}
static void mapOrbit(World& w){
    assert(w.separate());assert(!w.survey());
    int peer=w.target;w.select(w.surveyShore(peer));
    for(int i=0;i<1200 && !w.surveyReady(peer);i++){
        if(w.targetDistance()<6.6f || w.targetDistance()>11.f){
            float a=w.targetBearing()+(w.targetDistance()<6.6f?pi:0.f);
            w.turn(wrap(a-w.angle));w.stroke();
        }else{
            w.turn(wrap(w.surveyCourse(peer)-w.angle));w.bridge();
        }
        w.tick(.25f);
    }
    assert(w.routes[peer].charted);
}
static void refugeAndRepair(World& w,int site,bool sequential=false,bool otherRecipient=false){
    assert(w.storm.active && !w.storm.restored);
    if(w.docked)assert(w.separate());
    w.select(site);w.climate(false);w.climate(true);
    for(int i=0;i<12 && !w.refugeSafe(site);i++)w.climate(w.heat(0,site)<.40f);
    assert(w.call(site));
    assert(!w.relief(0));
    if(sequential){
        for(int j=0;j<1000 && !w.storm.evacuated;j++){
            if(!w.refugeSafe(site)){w.select(site);w.climate(w.heat(0,site)<.40f);}
            w.tick(.25f);
        }
        assert(w.storm.evacuated);
    }
    // Rescue material actually leaves the local forge at the skiff, not remotely.
    float t0=w.clock;
    for(int i=0;i<3000 && !w.storm.shielded;i++){
        auto heading=w.rescueBearing();
        w.turn(std::clamp(wrap(heading-w.angle),-.45f,.45f));
        if(w.rescueDistance()>1.85f && std::abs(wrap(heading-w.angle))<.2f)w.stroke();
        else if(w.rescueDistance()<=2.2f){
            float ore=w.communities[0].ore;
            if(w.relief(2))assert(std::abs(w.communities[0].ore-(ore-4))<.0001f);
        }
        w.tick(.25f);
    }
    assert(w.storm.shielded);
    auto snapshot=saved(w);auto copy=restored(snapshot);assert(saved(copy)==snapshot);
    advance(copy,1);advance(w,1);assert(saved(copy)==saved(w));
    for(int i=0;i<3000 && (!w.storm.evacuated || w.sunwardDistance()>2.9f || w.storm.skiffTravel<1);i++){
        auto heading=w.sunwardBearing();w.turn(std::clamp(wrap(heading-w.angle),-.45f,.45f));
        if(w.sunwardDistance()>2.8f && std::abs(wrap(heading-w.angle))<.2f)w.stroke();
        if(!w.storm.evacuated && !w.refugeSafe(site)){w.select(site);w.climate(false);w.climate(true);}
        w.tick(.25f);
    }
    assert(w.storm.evacuated && w.sunwardDistance()<=3.5f);
    w.select(w.storm.coast);w.climate(false);w.climate(true);
    for(int i=0;i<12 && !w.refugeSafe(w.storm.coast);i++)w.climate(w.heat(0,w.storm.coast)<.40f);
    until(w,100,[&]{return w.relief(0);});
    assert(w.storm.seeded && !w.relief(0));
    until(w,180,[&]{return w.storm.seedLoads==2;});
    if(otherRecipient)w.cycleTarget();
    approach(w);
    assert(w.relief(0));
    auto aid=saved(w);assert(saved(restored(aid))==aid);
    until(w,35,[&]{return w.storm.restored;});
    assert(!w.storm.active && w.storm.recovery==1 && w.storm.seedLoads==2);
    assert(w.clock>t0);
}
static void assistNeighbour(World& w){
    int peer=w.target;
    int homePopulation=w.communities[0].population, awayPopulation=w.communities[peer].population;
    assert(w.objective()==15 && !w.expedition(0) && !w.separate());
    float before=w.assistance.progress;
    advance(w,3);
    assert(w.assistance.progress==before);
    w.select(w.dockHome);w.climate(true);w.climate(false);
    auto away=w.position(peer);
    for(int i=0;i<25;i++){w.driveAssistance(.25f);advance(w,.25f);}
    assert(w.assistance.progress>0 && !w.charter(peer));
    if(w.adaptation==1)assert(std::abs(w.assistance.towX)+std::abs(w.assistance.towY)>0);
    auto snapshot=saved(w);auto copy=restored(snapshot);
    assert(saved(copy)==snapshot);
    for(int i=0;i<600 && !w.charter(peer);i++){
        if(!w.assistanceReady()){
            bool sun=w.adaptation==1 || w.heat(0,w.dockHome)<.34f;
            w.climate(sun);copy.climate(sun);
        }
        w.driveAssistance(.25f);copy.driveAssistance(.25f);
        advance(w,.25f);advance(copy,.25f);
    }
    assert(w.charter(peer) && w.storm.active && saved(copy)==saved(w));
    assert(w.position(peer)!=away);
    if(w.adaptation==2){
        assert(w.communities[0].population>=homePopulation+3 && w.communities[peer].population<=awayPopulation-2);
    }
    assert(w.routes[peer].importsHome==0 && w.routes[peer].importsAway==0);
}
static void voyage(int peer,int form){
    World w;settle(w,form);w.target=3-peer;
    if(w.target==2)establishHighland(w);
    approach(w);
    trip(w,0);
    while(w.routes[w.target].importsHome<10)trip(w,3-World::homeExport(w.target));
    while(w.routes[w.target].importsAway<8)trip(w,World::homeExport(w.target));
    if(!w.routes[w.target].sampleHome){
        until(w,200,[&]{return w.routes[w.target].sampleReady;});trip(w,3-World::homeExport(w.target));
    }
    assert(w.charter(w.target));mapOrbit(w);assert(!w.flight.active && !w.complete());
    w.cycleTarget();assert(w.target==peer);
    if(peer==2)establishHighland(w);
    approach(w);assistNeighbour(w);assert(w.networkReady() && !w.complete());
    refugeAndRepair(w,form==1?2:3);approach(w);mapOrbit(w);
    until(w,150,[&]{return w.flight.active;});
    assert(!w.docked && w.separation(w.target)>4.19f);
    advance(w,1);auto snapshot=saved(w);World copy=restored(snapshot);assert(saved(copy)==snapshot);
    int arrivedBefore=w.routes[peer].deliveries,recipient=w.flight.to,kind=w.flight.kind;
    float practice=kind==1?w.communities[recipient].nutrition:w.communities[recipient].industry;
    until(w,110,[&]{return w.complete();});until(copy,110,[&]{return copy.complete();});
    assert(saved(copy)==saved(w) && copy.routes[peer].deliveries==arrivedBefore+1);
    auto& c=w.communities[recipient];
    assert((kind==1?c.nutrition:c.industry)>practice);
    assert(w.history.back().type==Arrival);
    auto final=saved(w);auto frozen=restored(final);
    assert(frozen.complete() && !frozen.flight.active && saved(frozen)==final);
    std::cout<<"Completed "<<peer<<"/"<<form<<" after "<<w.clock<<" s, "<<w.history.size()<<" events.\n";
}
static void pilot(World& w,float desired){
    w.turn(std::clamp(wrap(desired-w.angle),-.45f,.45f));
}
static void rendezvous(World& w){
    for(int i=0;i<2000 && !w.docked;i++){
        w.select(w.communities[0].shore);
        if(w.withinContactRange()){
            pilot(w,w.targetBearing()-w.selected*pi/2);
            w.bridge();
        }else{
            pilot(w,w.targetBearing());
            if(std::abs(wrap(w.angle-w.targetBearing()))<.22f)w.stroke();
        }
        w.tick(.25f);
    }
    assert(w.docked);
}
static void provision(World& w,int kind,int amount){
    auto& r=w.routes[w.target];
    int& delivered=w.expeditionSource(kind)==0?r.importsAway:r.importsHome;
    for(int i=0;i<20 && delivered<amount;i++)trip(w,kind);
    assert(delivered>=amount);
}
// Two active survey teams, a sheltered highland settlement and a return call
// at the original port. This itinerary uses turn rates available on the keyboard.
static void itinerary(){
    World w;settle(w,2);
    rendezvous(w);trip(w,0);provision(w,2,8);
    // Take available pelagic food home. The offshore collectors may still be
    // surveying their first species, so an early boat can return without it.
    trip(w,1);assert(w.separate());w.cycleTarget();
    establishHighland(w);rendezvous(w);trip(w,0);provision(w,1,8);
    trip(w,2);
    // Use the first basalt cargo on another call at the ocean dockyards while
    // the nomads map their sheltered valley.
    assert(w.separate());w.cycleTarget();rendezvous(w);
    provision(w,2,w.requiredImports(1,1));
    provision(w,1,w.requiredImports(0,1));
    if(!w.routes[1].sampleHome)trip(w,1);
    assert(w.charter(1));mapOrbit(w);
    w.cycleTarget();rendezvous(w);
    for(int step=0;step<600 && w.assistancePending();step++){
        if(!w.assistanceReady())w.climate(w.heat(0,w.dockHome)<.34f);
        w.driveAssistance(.25f);w.tick(.25f);
    }
    assert(w.charter(2));
    refugeAndRepair(w,3);rendezvous(w);
    // Reheating the original estuary dries its waterway. Survey the other
    // coast while the wetland is closed, then recover this exact route.
    int port=w.communities[0].portShore;assert(port>=0);
    w.select(port);for(int i=0;i<20;i++)w.climate(true);
    assert(!w.habitat(0,port));mapOrbit(w);
    assert(!w.flight.active);
    w.select(port);w.climate(false);w.climate(false);w.climate(false);
    until(w,400,[&]{return w.flight.active;});
    until(w,100,[&]{return w.complete();});
    int voyages=0;for(auto& e:w.history)if(e.type==Exchange)voyages++;
    std::cout<<"Field itinerary "<<w.clock<<" seconds; "<<voyages<<" crew/cargo crossings; "
             <<w.communities[1].loads<<" pelagic harvests; "<<w.communities[2].loads<<" nomad harvests.\n";
}
static void firstSector(int form,int refuge,int first){
    World w;int actions=0;w.target=first;w.select(0);w.climate(false);
    for(int i=0;i<400 && !w.complete();i++){
        int peer=w.target;auto& r=w.routes[peer];
        switch(w.objective()){
        case 0:until(w,180,[&]{return w.dna>=25;});break;
        case 1:assert(w.evolve(form));break;
        case 2:rendezvous(w);break;
        case 3:
            if(!w.docked)rendezvous(w);
            else if(!(r.missions&1))trip(w,0);
            else if(w.fieldStatus(peer)==2 && r.importsAway>=8 && r.importsHome>=10)
                until(w,240,[&]{return r.sampleReady;});
            else if(w.fieldStatus(peer)==3 || (r.importsHome<10 && r.importsAway>=4))trip(w,3-World::homeExport(peer));
            else trip(w,World::homeExport(peer));
            break;
        case 4:
            if(!w.docked && (r.importsHome<w.requiredImports(0,peer) || r.importsAway<w.requiredImports(peer,peer)))rendezvous(w);
            else if(r.importsHome<w.requiredImports(0,peer))trip(w,3-World::homeExport(peer));
            else if(r.importsAway<w.requiredImports(peer,peer))trip(w,World::homeExport(peer));
            else until(w,240,[&]{return w.communities[0].port && w.communities[peer].port;});
            break;
        case 5:
            if(!r.charted)mapOrbit(w);else assert(w.separate());
            break;
        case 6:
            if(!w.flight.active && w.targetDistance()<6.f){pilot(w,w.targetBearing()+pi);w.stroke();}
            advance(w,2);
            break;
        case 8:w.cycleTarget();break;
        case 9:establishHighland(w);break;
        case 15:
            w.select(w.dockHome);
            for(int step=0;step<600 && w.assistancePending();step++){
                if(!w.assistanceReady())w.climate(w.adaptation==1 || w.heat(0,w.dockHome)<.34f);
                w.driveAssistance(.25f);w.tick(.25f);
            }
            assert(w.charter(peer));break;
        case 11:refugeAndRepair(w,refuge,true,true);break;
        case 10:rendezvous(w);mapOrbit(w);break;
        default:assert(false);
        }
        actions++;
    }
    assert(w.complete());std::cout<<"HUD-guided sector "<<form<<"/"<<refuge<<"/"<<first<<": "<<w.clock<<" s ("<<actions<<" decisions).\n";
}
static void malformed(){
    World w;std::string s=saved(w);World prior=w;prior.select(3);auto initial=saved(prior);
    World corrupt=w;
    corrupt.history.push_back({Arrival,1,0,4,3,0});
    std::istringstream cargo(saved(corrupt));
    assert(!prior.load(cargo) && saved(prior)==initial);
    for(auto bad:{s.substr(0,s.size()/2),s+"garbage",std::string("LivingSector 2\n"),std::string("NaN")}){
        std::istringstream in(bad);assert(!prior.load(in));assert(saved(prior)==initial);
    }
}
int main(int argc,char** argv){
    if(argc==2 && std::string(argv[1])=="--itinerary"){itinerary();for(int first:{1,2})for(int form:{1,2})for(int refuge:{2,3})firstSector(form,refuge,first);return 0;}
    malformed();
    voyage(1,1);voyage(1,2);voyage(2,1);voyage(2,2);
}