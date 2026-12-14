#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <istream>
#include <limits>
#include <ostream>
#include <string>
#include <utility>
#include <vector>

namespace living {
constexpr float pi=3.14159265359f;
inline float wrap(float a){return std::remainder(a,2*pi);}
inline float unit(float a){return std::clamp(a,0.f,1.f);}
struct Community {
    int population=8,shore=1,roads=2,portShore=-1,destination=-1,sourceShore=0;
    bool port=false;
    float food=12,ore=6,portWork=0,construction=0,migration=0,gathering=0;
    int loads=0,workKind=1,builders=0;
    float nutrition=0,industry=0;
};
struct Route {
    bool known=false,charted=false,sampleReady=false,sampleHome=false;
    int missions=0,deliveries=0;
    // Imported supplies certified by the other community for its two dockyards.
    int importsHome=0,importsAway=0;
};
struct Crossing {
    bool active=false;
    int from=0,to=1,kind=0,amount=0,fromShore=0,toShore=0;
    float progress=0;
    bool specimen=false;
};
struct FrostStorm {
    bool active=false,evacuated=false,shielded=false,seeded=false,restored=false,aidInTransit=false;
    int coast=0,refuge=-1,displaced=0,seedLoads=0;
    float evacuation=0,recovery=0,started=0,skiffTravel=0;
    float originX=0,originY=0,skiffX=0,skiffY=0;
};
struct NeighbourAssistance {
    int peer=0;
    float progress=0,towX=0,towY=0;
};
enum Event { Landing, Road, Evolution, Contact, Exchange, Harbour, Departure, Arrival, Discovery, Survey, Frostfall, Evacuation, Rescue, Reseeding, Reopening, Assistance };
struct Record {int type,from,to,amount,kind;float time;};
struct World {
    std::array<Community,3> communities{};
    std::array<Route,3> routes{};
    Crossing party{},flight{};
    FrostStorm storm{};
    NeighbourAssistance assistance{};
    std::vector<Record> history;
    int target=1,selected=0,adaptation=0,dna=0;
    float x=0,y=0,angle=0,vx=0,vy=0,clock=0,cooldown=0,blink=0,endingTime=0;
    bool docked=false;
    int dockHome=0,dockAway=0;
    float weatherPulse=0;
    int weatherShore=0;
    bool sunny=false;
    std::array<float,4> warmth{.41f,.45f,.18f,.58f},moisture{.25f,.21f,.28f,.20f};
    std::array<std::array<float,4>,3> ice{},streams{};
    std::array<float,3> spinAngle{0,.7f,-.4f};

    World(){
        auto& sea=communities[1];sea.shore=0;sea.roads=1;sea.population=13;sea.food=25;sea.ore=3;
        auto& rock=communities[2];rock.shore=0;rock.roads=1;rock.population=10;rock.food=7;rock.ore=23;
        ice[0][2]=.90f;ice[1][2]=.24f;ice[2][2]=.62f;
        for(int i=0;i<3;++i) chooseWork(i);
        record(Landing,0,0,8,0);
    }
    static float radius(int id){return id==0?1.f:(id==1?.82f:.69f);}
    std::array<float,2> position(int id)const{
        if(id==0)return {x,y};
        const float offsetX=assistance.peer==id?assistance.towX:0.f;
        const float offsetY=assistance.peer==id?assistance.towY:0.f;
        if(id==1)return {9.f*std::cos(clock*.0038f)+offsetX,6.2f*std::sin(clock*.0038f)+offsetY};
        return {14.f*std::cos(clock*.007f+2.6f)+offsetX,8.7f*std::sin(clock*.007f+2.6f)+offsetY};
    }
    float angleOf(int body,int slot) const {return (body==0?angle:spinAngle[body])+slot*pi/2;}
    float shoreAngle(int slot)const{return angleOf(0,slot);}
    float separation(int id)const{auto p=position(id);return std::hypot(p[0]-x,p[1]-y);}
    float targetDistance()const{return separation(target);}
    float targetBearing()const{auto p=position(target);return std::atan2(p[1]-y,p[0]-x);}
    float contactRange()const{return adaptation==2?3.35f:2.95f;}
    bool withinContactRange()const{return targetDistance()<=contactRange();}
    bool complete()const{return routes[1].deliveries+routes[2].deliveries>0;}
    float heat(int body,int slot)const{
        if(!body)return warmth[slot];
        constexpr float temperatures[2][4]={{.58f,.44f,.34f,.63f},{.39f,.62f,.22f,.47f}};
        return unit(temperatures[body-1][slot]+.10f*std::cos(angleOf(body,slot)));
    }
    float water(int body,int slot)const{
        if(!body)return moisture[slot];
        constexpr float supplies[2][4]={{.68f,.84f,.58f,.73f},{.50f,.23f,.20f,.60f}};
        return supplies[body-1][slot];
    }
    float snow(int body,int slot)const{return ice[body][slot];}
    float runoff(int body,int slot)const{return streams[body][slot];}
    float suitability(int body,int s)const{
        return unit(water(body,s)*1.15f-std::abs(.52f-heat(body,s))*.8f+.11f*(s==0));
    }
    bool habitat(int,int slot)const{return suitability(0,slot)>=.40f;}
    void select(int slot){if(slot>=0 && slot<4)selected=slot;}
    void cycleTarget(){if(!docked)target=3-target;}
    void turn(float a){if(!docked && std::isfinite(a))angle=wrap(angle+a);}
    void climate(bool sun){
        int s=selected,down=(s==2?0:(s+1)%4);
        sunny=sun;weatherShore=s;weatherPulse=1;blink=1;
        warmth[s]=std::clamp(warmth[s]+(sun?.16f:-.035f),.08f,.94f);
        if(sun){
            float melt=std::min(.28f,ice[0][s]);ice[0][s]-=melt;
            streams[0][down]=unit(streams[0][down]+melt);
            moisture[down]=unit(moisture[down]+melt*.97f);
            moisture[s]=unit(moisture[s]+melt*.48f-.055f);
        }else{
            moisture[s]=unit(moisture[s]+.29f);streams[0][s]=unit(streams[0][s]+.20f);
            moisture[down]=unit(moisture[down]-.045f);
            if(warmth[s]<.4f)ice[0][s]=unit(ice[0][s]+.15f);
        }
        planSettlement(0);
    }
    bool call(int slot){
        if(slot<0 || slot>3)return false;
        select(slot);
        auto& c=communities[0];
        if(storm.active && !storm.evacuated){
            if((slot!=2 && slot!=3) || !refugeSafe(slot))return false;
            if(storm.refuge==slot)return true;
            storm.refuge=slot;storm.evacuation=0;
            c.destination=slot;c.construction=(c.roads&(1<<slot))?1.f:0.f;c.migration=0;
            return true;
        }
        if(storm.active || slot==c.shore || !habitat(0,slot))return false;
        if(c.destination==slot)return true;
        startRoad(c,slot);return true;
    }
    bool evolve(int form){
        if(adaptation || dna<25 || (form!=1 && form!=2))return false;
        adaptation=form;dna-=25;record(Evolution,0,0,0,form);return true;
    }
    bool stroke(){
        if(docked || cooldown>0)return false;
        float push=adaptation==1?.22f:(adaptation==2?.15f:.10f);
        vx+=push*std::cos(angle);vy+=push*std::sin(angle);cooldown=.85f;return true;
    }
    bool contactAligned()const{
        float bearing=targetBearing();
        return selected==communities[0].shore &&
          std::abs(wrap(shoreAngle(selected)-bearing))<.60f &&
          std::abs(wrap(angleOf(target,communities[target].shore)-bearing-pi))<.77f;
    }
    bool bridge(){
        if(!withinContactRange())return survey();
        if(docked || !adaptation || !contactAligned())return false;
        dockHome=selected;dockAway=communities[target].shore;docked=true;vx=vy=0;
        if(!routes[target].known){routes[target].known=true;record(Contact,0,target,0,adaptation);}
        if(!assistance.peer && !charter(target) && charter(3-target)){
            assistance.peer=target;
            ice[target][dockAway]=std::max(ice[target][dockAway],.72f);
        }
        return true;
    }
    // The mineral valleys buy provisions; the ocean settlements buy stone.
    static int homeExport(int neighbor){return neighbor==1?2:1;}
    static int fieldSite(int peer){return peer==1?1:3;}
    int fieldStatus(int peer)const{
        const auto& r=routes[peer];
        if(r.sampleHome)return 4;
        if(r.sampleReady || (party.active && party.from==peer && party.specimen))return 3;
        if(!(r.missions&1))return 0;
        return r.importsAway<4?1:2;
    }
    static int surveyShore(int peer){return peer==1?0:2;}
    bool assisted(int peer)const{return assistance.peer==peer && assistance.progress>=1;}
    bool assistancePending()const{
        return docked && assistance.peer==target && assistance.progress<1 && !storm.active;
    }
    bool assistanceReady()const{
        return adaptation==1?heat(0,dockHome)>=.48f:refugeSafe(dockHome);
    }
    void driveAssistance(float dt){
        if(!assistancePending() || !assistanceReady() || party.active || dt<=0)return;
        int peer=assistance.peer;
        auto& home=communities[0];auto& neighbour=communities[peer];
        float previous=assistance.progress;
        assistance.progress=unit(previous+dt/(adaptation==1?36.f:46.f));
        float moved=assistance.progress-previous;
        if(adaptation==1){
            // Tow the other world toward the light and warm its port along the way.
            assistance.towX+=4.3f*moved;assistance.towY-=1.8f*moved;
            warmth[dockHome]=std::max(.08f,warmth[dockHome]-.24f*moved);
            ice[peer][dockAway]=std::max(0.f,ice[peer][dockAway]-moved);
        }else{
            // Arrivals travel in three groups. Each completed crossing changes the population.
            int arrivals=int(3*assistance.progress)-int(3*previous);
            home.population+=arrivals;neighbour.population-=arrivals;
            moisture[dockHome]=std::max(0.f,moisture[dockHome]-.27f*moved);
            streams[0][dockHome]=std::max(streams[0][dockHome],moved*80);
        }
        if(assistance.progress>=1){
            // Local engineers open their shipyard and share what they already know.
            home.builders+=2;neighbour.builders+=2;
            if(!neighbour.port){
                neighbour.port=true;neighbour.portWork=1;
                neighbour.portShore=dockAway;neighbour.roads|=1<<dockAway;
                record(Harbour,peer,0,neighbour.population,dockAway);
            }
            if(peer==1)home.nutrition+=4;else home.industry+=4;
            record(Assistance,peer,0,adaptation==1?0:3,adaptation);
            record(Discovery,peer,0,0,peer==1?1:2);
            beginStorm();
        }
    }
    bool charter(int peer)const{
        if(assisted(peer))return true;
        const auto& r=routes[peer];
        return r.sampleHome && r.missions==7 && r.importsHome>=10 && r.importsAway>=8;
    }
    bool networkReady()const{
        return charter(1) && charter(2) && (communities[0].roads&5)==5;
    }
    bool surveyReady(int peer)const{return routes[peer].charted;}
    float surveyCourse(int peer)const{
        auto p=position(peer);return std::atan2(p[1]-y,p[0]-x)-surveyShore(peer)*pi/2;
    }
    bool survey(){
        auto& r=routes[target];int s=surveyShore(target);float d=targetDistance();
        if(docked || !charter(target) || r.charted || !(communities[0].roads&(1<<s)) ||
           selected!=s || d<6.f || d>12.f || std::abs(wrap(angle-surveyCourse(target)))>.55f)return false;
        r.charted=true;record(Survey,0,target,0,s);return true;
    }
    int portSite(int body,int partner)const{
        const auto& c=communities[body];
        return c.portShore>=0?c.portShore:(body==0?surveyShore(partner):c.shore);
    }
    int expeditionSource(int kind)const{return kind==0 || kind==homeExport(target)?0:target;}
    static float& stock(Community& c,int kind){return kind==1?c.food:c.ore;}
    static float stock(const Community& c,int kind){return kind==1?c.food:c.ore;}
    int hold()const{return adaptation==2?7:5;}
    bool expedition(int kind){
        if(!docked || party.active || assistancePending() || kind<0 || kind>2)return false;
        int src=expeditionSource(kind),dst=target-src;
        auto& sender=communities[src];
        int n=kind==0?std::min(adaptation==2?3:2,sender.population-4):
            std::min(hold(),int(stock(sender,kind))-(kind==1?4:1));
        if(n<=0)return false;
        if(kind==0)sender.population-=n;else stock(sender,kind)-=n;
        party={true,src,dst,kind,n,src==0?dockHome:dockAway,dst==0?dockHome:dockAway,0};
        if(src!=0 && routes[src].sampleReady){
            routes[src].sampleReady=false;party.specimen=true;
        }
        return true;
    }
    bool separate(){
        if(!docked || party.active || assistancePending())return false;
        float a=targetBearing()+pi;docked=false;angle=wrap(a);
        vx=.70f*std::cos(a);vy=.70f*std::sin(a);return true;
    }
    std::array<float,2> sunwardPosition()const{
        float t=clock-storm.started;
        return {storm.originX+2.f+.7f*std::sin(t*.012f),storm.originY+.8f*std::sin(t*.016f)};
    }
    std::array<float,2> rescuePosition()const{
        float t=clock-storm.started;
        float sx=storm.skiffX+1.1f*std::sin(t*.014f),sy=storm.skiffY+.85f*std::sin(t*.021f);
        float a=shoreAngle(storm.coast),u=storm.skiffTravel;
        return {sx*(1-u)+(x+1.22f*std::cos(a))*u,sy*(1-u)+(y+1.22f*std::sin(a))*u};
    }
    float rescueDistance()const{auto p=rescuePosition();return std::hypot(p[0]-x,p[1]-y);}
    float rescueBearing()const{auto p=rescuePosition();return std::atan2(p[1]-y,p[0]-x);}
    float sunwardDistance()const{auto p=sunwardPosition();return std::hypot(p[0]-x,p[1]-y);}
    float sunwardBearing()const{auto p=sunwardPosition();return std::atan2(p[1]-y,p[0]-x);}
    float frostLongitude()const{return wrap(storm.coast*pi/2+(clock-storm.started)*.017f-angle*.38f);}
    float frost(int body,int s)const{
        if(!storm.active || body!=0)return 0;
        return (.30f+.70f*unit(.5f+.5f*std::cos(s*pi/2-frostLongitude())))*
               (.30f+.70f*unit(sunwardDistance()/10.f));
    }
    bool refugeSafe(int s)const{
        return habitat(0,s) && warmth[s]>=.34f && moisture[s]>=.37f;
    }
    bool relief(int kind){
        if(!storm.active || party.active)return false;
        auto& c=communities[0];
        if(kind==0 && docked && storm.seedLoads>=2 && c.food>=4){
            c.food-=4;storm.aidInTransit=true;
            party={true,0,target,1,4,dockHome,dockAway,0};
            return true;
        }
        if(docked)return false;
        if(kind==2 && !storm.shielded && rescueDistance()<=2.2f && c.ore>=4.f){
            c.ore-=4;storm.shielded=true;record(Rescue,2,0,4,2);return true;
        }
        if(kind==0 && !storm.seeded && storm.evacuated && storm.shielded && storm.skiffTravel>=1 &&
           selected==storm.coast && sunwardDistance()<=3.5f && refugeSafe(selected) && c.food>=4){
            c.food-=4;storm.seeded=true;c.sourceShore=storm.coast;c.workKind=1;c.gathering=0;
            streams[0][selected]=unit(streams[0][selected]+.35f);
            record(Reseeding,1,0,4,1);return true;
        }
        return false;
    }
    int objective()const{
        if(complete())return 7;
        if(storm.active){
            if(!storm.evacuated)return 11;
            if(!storm.shielded)return 12;
            if(!storm.seeded)return 13;
            return 14;
        }
        if(!adaptation)return dna>=25?1:0;
        const auto& r=routes[target];
        if(!r.known)return 2;
        if(assistancePending())return 15;
        if(!charter(target))return 3;
        int s=surveyShore(target);
        if(!(communities[0].roads&(1<<s)))return 9;
        if(!r.charted)return docked?5:10;
        if(!charter(3-target) || !surveyReady(3-target))return docked?5:8;
        if(!communities[0].port || !communities[target].port)return 4;
        return docked?5:6;
    }
    int requiredImports(int body,int partner)const{
        // Cliff docks require additional beams, while the shallow ocean yards
        // require more ballast. A second landing road reduces the earthwork.
        int base=body==2 || (body==0 && partner==1)?15:12;
        return base-((communities[body].roads&4)?3:0);
    }
    void tick(float dt){
        if(!std::isfinite(dt) || dt<=0)return;
        while(dt>0){float step=std::min(dt,.25f);stepWorld(step);dt-=step;}
    }
    bool save(std::ostream&)const;
    bool load(std::istream&);
private:
    void record(int type,int from,int to,int amount,int kind){
        if(history.size()>=256){
            // Preserve the first occurrence of each milestone and route. Evict
            // an older repeated entry so the continuing society keeps a recent log.
            auto prior=history.end();
            for(auto it=history.begin();it!=history.end();++it){
                auto same=[&](const Record& e){return e.type==it->type && e.from==it->from && e.to==it->to && e.kind==it->kind;};
                if(std::find_if(history.begin(),it,same)!=it){prior=it;break;}
            }
            if(prior!=history.end())history.erase(prior);else return;
        }
        history.push_back({type,from,to,amount,kind,clock});
    }
    void beginStorm(){
        auto& c=communities[0];storm.active=true;storm.started=clock;
        storm.coast=c.portShore>=0?c.portShore:0;
        storm.displaced=std::min(c.population,4+c.population/3);
        storm.originX=x;storm.originY=y;
        // The disabled glider is swept across the sector, toward the opposite orbit.
        float a=std::hypot(x,y)>1.f?std::atan2(-y,-x):pi;
        storm.skiffX=x+16.f*std::cos(a+.32f);storm.skiffY=y+16.f*std::sin(a+.32f);
        int site=storm.coast;
        ice[0][site]=unit(ice[0][site]+.60f);moisture[site]*=.46f;
        warmth[site]=std::max(.08f,warmth[site]-.26f);
        c.destination=-1;c.construction=c.migration=0;
        record(Frostfall,0,0,storm.displaced,site);
    }
    void stormWork(float dt){
        if(!storm.active)return;
        auto& c=communities[0];int s=storm.refuge;
        for(int j=0;j<4;j++){
            float belt=frost(0,j);
            warmth[j]=unit(warmth[j]-(.00042f*belt*dt));
            float freezing=std::min(moisture[j],belt*dt*.00023f);
            ice[0][j]=unit(ice[0][j]+freezing);moisture[j]-=freezing;
        }
        if(s>=0 && !storm.evacuated && refugeSafe(s) && c.food>=1){
            if(c.construction<1)c.construction=unit(c.construction+dt*c.population/400.f);
            else{
                float rescued=std::min(1.f-storm.evacuation,dt*(.7f+.08f*c.builders)/float(8*storm.displaced));
                storm.evacuation=unit(storm.evacuation+rescued);c.migration=storm.evacuation;
                c.food-=rescued*.15f*storm.displaced;
                if(storm.evacuation>=1){
                    storm.evacuated=true;c.roads|=1<<s;c.shore=s;c.destination=-1;c.migration=c.construction=0;
                    record(Evacuation,0,0,storm.displaced,s);
                }
            }
        }
        if(storm.shielded && storm.skiffTravel<1)
            storm.skiffTravel=unit(storm.skiffTravel+dt/(10.f+2.f*rescueDistance()));
        if(storm.seeded){
            storm.recovery=.40f*std::min(2.f,storm.seedLoads+c.gathering);
            if(storm.seedLoads>=2)storm.recovery=storm.aidInTransit?.80f+party.progress*.20f:.80f;
        }
    }
    void startRoad(Community& c,int slot){c.destination=slot;c.construction=(c.roads&(1<<slot))?1.f:0.f;c.migration=0;}
    void planSettlement(int body){
        auto& c=communities[body];if(c.destination>=0 || (!body && storm.active))return;
        if(body && fieldStatus(body)==2 && !(c.roads&(1<<fieldSite(body)))){
            startRoad(c,fieldSite(body));return;
        }
        int best=c.shore;for(int i=0;i<4;i++)if(suitability(body,i)>suitability(body,best))best=i;
        if(suitability(body,best)>.4f && suitability(body,best)>suitability(body,c.shore)+.16f)
            startRoad(c,best);
    }
    void chooseWork(int body){
        auto& c=communities[body];
        // Production trips differ between a fishing pier, a mineral valley and the landing camp.
        if(body==1)c.workKind=c.loads%7==6?2:1;
        else if(body==2)c.workKind=c.loads%4==3?1:2;
        else c.workKind=c.food<8 || (c.ore>4 && c.loads%3!=1)?1:2;
        int best=0;float score=-2;
        for(int s=0;s<4;s++){
            float v=c.workKind==1?suitability(body,s):(.78f*(s==2)+.30f*(s==3)+heat(body,s)*.26f);
            if(c.roads&(1<<s))v+=.11f;
            if(v>score){score=v;best=s;}
        }
        if(!body && storm.seeded && storm.seedLoads<2){c.workKind=1;best=storm.coast;}
        if(body && fieldStatus(body)==2 && (c.roads&(1<<fieldSite(body))) && c.workKind!=homeExport(body))
            best=fieldSite(body);
        c.sourceShore=best;
    }
    void economy(int body,float dt){
        auto& c=communities[body];planSettlement(body);
        float available=std::min(float(c.population),18.f);
        c.food=std::max(0.f,c.food-dt*available*.0042f);
        c.gathering+=dt*(.65f+.032f*available)/((c.roads&(1<<c.sourceShore))?16.f:27.f);
        if(c.gathering>=1){
            c.gathering-=1;
            float yield=c.workKind==1?2.0f+6.f*suitability(body,c.sourceShore):3.f+2.f*(c.sourceShore==2);
            if(body==1 && c.workKind==2)yield=1;
            if(body==2 && c.workKind==1)yield=2;
            if(body==2 && c.workKind==2)yield+=3;
            if(c.workKind==1)yield+=std::min(3.f,c.nutrition*.10f);
            else yield+=std::min(3.f,c.industry*.10f);
            stock(c,c.workKind)=std::min(70.f,stock(c,c.workKind)+yield);
            if(c.food>18 && c.loads%5==4 && c.population<28){c.population++;c.food-=3;}
            if(body && fieldStatus(body)==2 && c.sourceShore==fieldSite(body) &&
               (c.roads&(1<<c.sourceShore)) && c.workKind!=homeExport(body)){
                routes[body].sampleReady=true;
            }
            if(!body && storm.seeded && !storm.restored && c.sourceShore==storm.coast &&
               refugeSafe(storm.coast) && storm.seedLoads<2)storm.seedLoads++;
            if(c.loads<100000000)c.loads++;
            chooseWork(body);
        }
        if(c.destination>=0 && (body!=0 || !storm.active)){
            if(suitability(body,c.destination)<.30f && c.migration<.5f){c.destination=-1;c.construction=c.migration=0;}
            else if(c.construction<1 && c.food>=2){
                c.construction=unit(c.construction+dt*available/440.f);
            }else if(c.construction>=1){
                c.migration=unit(c.migration+dt*(.65f+float(c.population)*.025f)/32.f);
                if(c.migration>=1){
                    c.shore=c.destination;c.roads|=1<<c.shore;c.destination=-1;
                    c.construction=c.migration=0;
                    if(body==0 && !adaptation && !dna)dna=25;
                    record(Road,body,body,c.population,c.shore);chooseWork(body);
                }
            }
        }
    }
    void harbour(int body,int partner,float dt){
        auto& c=communities[body];auto& r=routes[partner];
        if(c.port || !r.known || (!(r.missions&1) && !assisted(partner)) || c.builders==0)return;
        int imports=body==0?r.importsHome:r.importsAway;
        // Deliveries open successive building lots. Work already done survives a dry season.
        float limit=assisted(partner)?1.f:std::min(1.f,float(imports)/requiredImports(body,partner));
        if(c.portWork>=limit || c.food<1.f || c.ore<.30f)return;
        int site=portSite(body,partner);
        if(!(c.roads&(1<<site)) || suitability(body,site)<.36f)return;
        c.portShore=site;
        float work=std::min(limit-c.portWork,dt*(.6f+.05f*c.builders)/78.f);
        work=std::min(work,std::min(c.food/10,c.ore/8));
        c.food-=work*10;c.ore-=work*8;c.portWork=unit(c.portWork+work);
        if(c.portWork>=.99999f){
            c.portWork=1;c.port=true;c.portShore=site;
            record(Harbour,body,partner,c.population,site);
        }
    }
    void arriveParty(){
        auto t=party;party={};int peer=std::max(t.from,t.to);
        auto& c=communities[t.to];auto& r=routes[peer];
        bool discovered=charter(peer);
        if(storm.aidInTransit){
            storm.aidInTransit=false;storm.restored=true;storm.active=false;storm.recovery=1;
            c.food=std::min(100.f,c.food+t.amount);c.nutrition+=t.amount;c.builders++;
            communities[0].nutrition+=2;communities[0].industry+=2;
            record(Reopening,0,peer,t.amount,1);
            return;
        }
        r.missions|=1<<t.kind;
        if(t.kind==0){
            c.population+=t.amount;c.builders+=t.amount;
            communities[0].builders+=t.amount; // Landing-module plans taught to both crews.
        }else{
            stock(c,t.kind)=std::min(100.f,stock(c,t.kind)+t.amount);
            (t.to==0?r.importsHome:r.importsAway)+=t.amount;
            if(t.kind==1)c.nutrition+=t.amount*.25f;else c.industry+=t.amount*.25f;
        }
        if(t.specimen)r.sampleHome=true;
        record(Exchange,t.from,t.to,t.amount,t.kind);
        if(!discovered && charter(peer)){
            // Pelagic cultures improve food on long voyages. Basalt crucibles
            // let the landing crew fabricate shielding for an independent ship.
            if(peer==1)communities[0].nutrition+=4;else communities[0].industry+=4;
            record(Discovery,peer,0,r.importsHome,peer==1?1:2);
            if(charter(1) && charter(2) && !storm.active && !storm.restored)beginStorm();
        }
    }
    void trade(float dt){
        if(flight.active){
            int peer=std::max(flight.from,flight.to);
            flight.progress=unit(flight.progress+dt/(12.f+2.6f*separation(peer)));
            if(flight.progress>=1){
                auto t=flight;flight={};
                auto& c=communities[t.to];stock(c,t.kind)+=t.amount;
                // Unload into the granary/forge, then actually spend part of the shipment.
                int used=std::min(2,t.amount);stock(c,t.kind)-=used;
                if(t.kind==1){c.nutrition+=used;if(c.population<36)c.population++;}
                else c.industry+=used;
                record(Arrival,t.from,t.to,t.amount,t.kind);routes[peer].deliveries++;
            }
            return;
        }
        if(!networkReady() || !storm.restored || !surveyReady(1) || !surveyReady(2))return;
        for(int peer:{target,3-target}){
            auto& r=routes[peer];float d=separation(peer);
            if(!r.known || !charter(peer) || !communities[0].port || !communities[peer].port ||
               (docked && target==peer) || d<4.2f || d>16.f)continue;
            const auto& home=communities[0];
            if(water(0,home.portShore)<.25f || !habitat(0,home.portShore))continue;
            // Ship to the largest unmet order. Each dock keeps a local reserve.
            int best=-1,bestKind=0,qty=0;float deficit=0;
            for(int src:{0,peer}){
                int dst=peer-src,kind=src==0?homeExport(peer):3-homeExport(peer);
                const auto& receiver=communities[dst];
                float need=20.f+.8f*receiver.population-stock(receiver,kind);
                int n=std::min(8,int(std::min(need,stock(communities[src],kind)-6)));
                if(n>=3 && need>deficit){best=src;bestKind=kind;qty=n;deficit=need;}
            }
            if(best<0)continue;
            int dst=peer-best;stock(communities[best],bestKind)-=qty;
            flight={true,best,dst,bestKind,qty,communities[best].portShore,communities[dst].portShore,0};
            record(Departure,best,dst,qty,bestKind);return;
        }
    }
    void stepWorld(float dt){
        clock+=dt;cooldown=std::max(0.f,cooldown-dt);blink=std::max(0.f,blink-dt*2.8f);
        weatherPulse=std::max(0.f,weatherPulse-dt*.35f);
        for(int s=0;s<4;s++){
            float light=.5f+.5f*std::cos(shoreAngle(s));
            float equilibrium=(s==2?.18f:.39f)+(.23f*light);
            warmth[s]+=(equilibrium-warmth[s])*dt*.0022f;
            float melt=std::min(ice[0][s],std::max(0.f,warmth[s]-.33f)*dt*.008f);
            ice[0][s]-=melt;
            int down=s==2?0:(s+1)%4;streams[0][down]=unit(streams[0][down]+melt);
            moisture[down]=unit(moisture[down]+melt*.80f);
            moisture[s]=unit(moisture[s]+dt*((.24f+.07f*(s==0)-.09f*light)-moisture[s])*.0009f);
            for(int i=0;i<3;i++)streams[i][s]*=1-dt*.002f;
        }
        for(int i=1;i<3;i++){
            if((!docked || target==i) && separation(i)<contactRange()+1.5f){
                auto p=position(i);float facing=std::atan2(y-p[1],x-p[0])-(docked && target==i?dockAway:communities[i].shore)*pi/2;
                spinAngle[i]=wrap(spinAngle[i]+std::clamp(wrap(facing-spinAngle[i]),-.18f*dt,.18f*dt));
            }else spinAngle[i]=wrap(spinAngle[i]+(i==1?.014f:.026f)*dt);
        }
        if(docked){
            auto p=position(target);float a=angleOf(target,dockAway);
            float d=radius(0)+radius(target)+.27f;
            x=p[0]+d*std::cos(a);y=p[1]+d*std::sin(a);angle=wrap(a+pi-dockHome*pi/2);
        }else{
            x+=vx*dt;y+=vy*dt;float drag=std::exp(-.52f*dt);vx*=drag;vy*=drag;
            for(int i=1;i<3;i++){
                auto p=position(i);float d=separation(i),minD=1.f+radius(i)+.08f;
                if(d<minD){float a=std::atan2(y-p[1],x-p[0]);x=p[0]+minD*std::cos(a);y=p[1]+minD*std::sin(a);}
            }
            if(std::hypot(x,y)>22){vx-=x*dt*.035f;vy-=y*dt*.035f;}
        }
        for(int i=0;i<3;i++)economy(i,dt);
        for(int i=1;i<3;i++)if(routes[i].known){harbour(0,i,dt);harbour(i,i,dt);}
        if(party.active){
            party.progress=unit(party.progress+dt/(party.kind==0?23.f:16.f));
            if(party.progress>=1)arriveParty();
        }
        stormWork(dt);trade(dt);if(complete())endingTime+=dt;
    }
};
}
#include "sector_save.h"