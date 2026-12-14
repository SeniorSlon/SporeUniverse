#pragma once
// Included after World so the simulation and file format can evolve independently.
namespace living {
inline bool World::save(std::ostream& o)const{
    auto precision=o.precision();
    auto flags=o.flags();
    o<<std::defaultfloat<<std::noboolalpha<<std::setprecision(std::numeric_limits<float>::max_digits10);
    o<<"LivingSector 4\n";
    o<<target<<' '<<selected<<' '<<adaptation<<' '<<dna<<' '<<x<<' '<<y<<' '<<angle<<' '<<vx<<' '<<vy<<' '
     <<clock<<' '<<cooldown<<' '<<blink<<' '<<endingTime<<' '<<docked<<' '<<dockHome<<' '<<dockAway<<' '<<weatherPulse<<' '<<weatherShore<<' '<<sunny<<'\n';
    auto row=[&](auto& a){for(auto v:a)o<<v<<' ';o<<'\n';};
    row(warmth);row(moisture);row(spinAngle);
    for(const auto& r:ice)row(r);
    for(const auto& r:streams)row(r);
    for(const auto& c:communities){
        o<<c.population<<' '<<c.shore<<' '<<c.roads<<' '<<c.portShore<<' '<<c.destination<<' '<<c.sourceShore<<' '<<c.port
         <<' '<<c.food<<' '<<c.ore<<' '<<c.portWork<<' '<<c.construction<<' '<<c.migration<<' '<<c.gathering
         <<' '<<c.loads<<' '<<c.workKind<<' '<<c.builders<<' '<<c.nutrition<<' '<<c.industry<<'\n';
    }
    o<<assistance.peer<<' '<<assistance.progress<<' '<<assistance.towX<<' '<<assistance.towY<<'\n';
    for(const auto& r:routes)o<<r.known<<' '<<r.charted<<' '<<r.sampleReady<<' '<<r.sampleHome<<' '<<r.missions<<' '<<r.deliveries<<' '<<r.importsHome<<' '<<r.importsAway<<'\n';
    auto crossing=[&](const Crossing& t){
        o<<t.active<<' '<<t.from<<' '<<t.to<<' '<<t.kind<<' '<<t.amount<<' '<<t.fromShore<<' '<<t.toShore<<' '<<t.progress<<' '<<t.specimen<<'\n';
    };
    crossing(party);crossing(flight);
    o<<storm.active<<' '<<storm.evacuated<<' '<<storm.shielded<<' '<<storm.seeded<<' '<<storm.restored<<' '
     <<storm.coast<<' '<<storm.refuge<<' '<<storm.displaced<<' '<<storm.seedLoads<<' '<<storm.evacuation<<' '
     <<storm.recovery<<' '<<storm.started<<' '<<storm.skiffTravel<<' '<<storm.originX<<' '<<storm.originY<<' '
     <<storm.skiffX<<' '<<storm.skiffY<<' '<<storm.aidInTransit<<'\n';
    o<<history.size()<<'\n';
    for(const auto& r:history)o<<r.type<<' '<<r.from<<' '<<r.to<<' '<<r.amount<<' '<<r.kind<<' '<<r.time<<'\n';
    o<<"EndSector\n";o.precision(precision);o.flags(flags);return bool(o);
}
inline bool World::load(std::istream& in){
    std::string tag;int version;
    if(!(in>>tag>>version) || tag!="LivingSector" || (version<1 || version>4))return false;
    auto range=[](auto v,auto low,auto high){return v>=low && v<=high;};
    auto fraction=[&](float v){return range(v,0.f,1.f);};
    auto slot=[&](int n){return range(n,0,3);};
    auto id=[&](int n){return range(n,0,2);};
    World w;
    if(!(in>>w.target>>w.selected>>w.adaptation>>w.dna>>w.x>>w.y>>w.angle>>w.vx>>w.vy
           >>w.clock>>w.cooldown>>w.blink>>w.endingTime>>w.docked>>w.dockHome>>w.dockAway>>w.weatherPulse>>w.weatherShore>>w.sunny)
        || !range(w.target,1,2) || !slot(w.selected) || !id(w.adaptation) || (w.dna!=0 && w.dna!=25)
        || (w.adaptation && w.dna) || (w.docked && !w.adaptation) || !range(w.x,-50.f,50.f) || !range(w.y,-50.f,50.f)
        || !range(w.vx,-10.f,10.f) || !range(w.vy,-10.f,10.f) || !range(w.angle,-pi,pi) || !range(w.clock,0.f,1.e8f)
        || !fraction(w.cooldown) || !fraction(w.blink) || !range(w.endingTime,0.f,w.clock) || !fraction(w.weatherPulse)
        || !slot(w.weatherShore) || !slot(w.dockHome) || !slot(w.dockAway))return false;
    auto readRow=[&](auto& a,float lo,float hi){
        for(auto& v:a)if(!(in>>v) || !range(v,lo,hi))return false;
        return true;
    };
    if(!readRow(w.warmth,0,1) || !readRow(w.moisture,0,1) || !readRow(w.spinAngle,-pi,pi))return false;
    for(auto& a:w.ice)if(!readRow(a,0,1))return false;
    for(auto& a:w.streams)if(!readRow(a,0,1))return false;
    for(auto& c:w.communities){
        if(!(in>>c.population>>c.shore>>c.roads>>c.portShore>>c.destination>>c.sourceShore>>c.port
               >>c.food>>c.ore>>c.portWork>>c.construction>>c.migration>>c.gathering
               >>c.loads>>c.workKind>>c.builders>>c.nutrition>>c.industry)
            || !range(c.population,1,100000000) || !slot(c.shore) || !range(c.roads,1,15) || !(c.roads&(1<<c.shore))
            || !range(c.portShore,-1,3) || !range(c.destination,-1,3) || !slot(c.sourceShore)
            || (c.portWork>0)!=(c.portShore>=0) || c.port!=(c.portWork==1.f) || (c.port && !(c.roads&(1<<c.portShore)))
            || !range(c.food,0.f,150.f) || !range(c.ore,0.f,150.f) || !fraction(c.portWork) || !fraction(c.construction)
            || !fraction(c.migration) || !fraction(c.gathering) || !range(c.loads,0,100000000) || !range(c.workKind,1,2)
            || !range(c.builders,0,100000000) || !range(c.nutrition,0.f,1.e8f) || !range(c.industry,0.f,1.e8f))return false;
    }
    auto& a=w.assistance;
    if(version>=4 && (!(in>>a.peer>>a.progress>>a.towX>>a.towY) || !id(a.peer) || !fraction(a.progress) ||
       !range(a.towX,0.f,4.4f) || !range(a.towY,-1.9f,0.f) ||
       (!a.peer && a.progress!=0) || (w.adaptation!=1 && (a.towX!=0 || a.towY!=0))))return false;
    for(int i=0;i<3;i++){
        auto& r=w.routes[i];
        if(!(in>>r.known>>r.charted>>r.sampleReady>>r.sampleHome>>r.missions>>r.deliveries>>r.importsHome>>r.importsAway) || !range(r.missions,0,7)
            || !range(r.deliveries,0,100000000) || !range(r.importsHome,0,100000000) || !range(r.importsAway,0,100000000)
            || (!r.known && (r.missions || r.deliveries || r.importsHome || r.importsAway || r.sampleReady || r.sampleHome))
            || (r.sampleHome && r.sampleReady) || ((r.sampleHome || r.sampleReady) && !(r.missions&1)) || (r.charted && !w.charter(i)) || (r.known && (!w.adaptation || i==0))
            || (r.deliveries && (!w.charter(i) || !w.communities[0].port || !w.communities[i].port)))return false;
    }
    if(w.docked && !w.routes[w.target].known)return false;
    if(a.peer && (!w.adaptation || !w.routes[a.peer].known || !w.charter(3-a.peer) ||
        (a.progress<1 && (!w.docked || w.target!=a.peer))))return false;
    auto readTrip=[&](Crossing& t,bool freight){
        if(!(in>>t.active>>t.from>>t.to>>t.kind>>t.amount>>t.fromShore>>t.toShore>>t.progress>>t.specimen)
          || !id(t.from) || !id(t.to) || !id(t.kind) || !slot(t.fromShore) || !slot(t.toShore)
          || !fraction(t.progress))return false;
        if(!t.active)return t.amount==0 && t.progress==0 && !t.specimen;
        int p=std::max(t.from,t.to);
        if(t.from==t.to || std::min(t.from,t.to)!=0 || !w.routes[p].known || t.progress>=1 ||
           !range(t.amount,1,freight?8:w.hold()))return false;
        if(freight)return w.networkReady() && w.surveyReady(1) && w.surveyReady(2) && !t.specimen && t.kind!=0 && w.communities[t.from].port && w.communities[t.to].port &&
            w.charter(p) && t.fromShore==w.communities[t.from].portShore && t.toShore==w.communities[t.to].portShore;
        if(t.specimen && (t.from==0 || t.kind==homeExport(p) || w.routes[p].sampleReady || w.routes[p].sampleHome))return false;
        if(t.kind==0 && t.amount>(w.adaptation==2?3:2))return false;
        return w.docked && p==w.target;
    };
    if(!readTrip(w.party,false) || !readTrip(w.flight,true))return false;
    if(version>=2){
        auto& z=w.storm;
        if(!(in>>z.active>>z.evacuated>>z.shielded>>z.seeded>>z.restored
             >>z.coast>>z.refuge>>z.displaced>>z.seedLoads>>z.evacuation>>z.recovery
             >>z.started>>z.skiffTravel>>z.originX>>z.originY>>z.skiffX>>z.skiffY)
           || !slot(z.coast) || (z.refuge!=-1 && z.refuge!=2 && z.refuge!=3) || !range(z.displaced,0,100000000)
           || !range(z.seedLoads,0,2) || !fraction(z.evacuation) || !fraction(z.recovery) || !fraction(z.skiffTravel)
           || !range(z.started,0.f,w.clock) || !range(z.originX,-50.f,50.f) || !range(z.originY,-50.f,50.f)
           || !range(z.skiffX,-50.f,50.f) || !range(z.skiffY,-50.f,50.f)
           || (z.active && z.restored) || (z.active && (!w.charter(1) || !w.charter(2)))
           || (z.evacuated && (z.refuge<0 || z.evacuation!=1.f)) || (z.seeded && (!z.evacuated || !z.shielded))
           || (z.skiffTravel>0 && !z.shielded) || (z.seedLoads>0 && !z.seeded)
           || ((w.flight.active || w.complete()) && !z.restored))return false;
    }
    if(version>=3 && !(in>>w.storm.aidInTransit))return false;
    if(w.storm.aidInTransit){
        if(!w.storm.active || !w.storm.seeded || w.storm.seedLoads!=2 || !w.party.active ||
           w.party.from!=0 || w.party.kind!=1 || w.party.amount!=4 || w.party.specimen)return false;
    }else if(w.party.active && w.party.from!=w.expeditionSource(w.party.kind))return false;
    int n=0;if(!(in>>n) || !range(n,1,256))return false;
    w.history.clear();
    for(int j=0;j<n;j++){
        Record r{};
        if(!(in>>r.type>>r.from>>r.to>>r.amount>>r.kind>>r.time) || !range(r.type,int(Landing),int(Assistance))
            || !id(r.from) || !id(r.to) || !range(r.amount,0,100000000) || !slot(r.kind)
            || !range(r.time,0.f,w.clock) || (j==0 && r.type!=Landing) || (j>0 && r.time<w.history.back().time))return false;
        if(r.type==Exchange && !range(r.kind,0,2))return false;
        if((r.type==Departure || r.type==Arrival) && !range(r.kind,1,2))return false;
        w.history.push_back(r);
    }
    if(!(in>>tag) || tag!="EndSector" || (in>>tag))return false;
    if(version==1 && w.charter(1) && w.charter(2)){
        if(w.complete() || w.flight.active)w.storm.restored=true;
        else w.beginStorm();
    }
    *this=std::move(w);return true;
}
}