// Compiled only into the local playtest DLL. Input commands prepare the route;
// the production update below owns every invitation and stage transition.
static void observeCore(const std::filesystem::path& dir,uint32_t mode){
    static ULONGLONG next=0;
    static std::string previous;
    const auto now=GetTickCount64();
    if(dir.empty() || now<next)return;
    next=now+100;
    if(mode!=kGameSpace){
        previous.clear();
        if(mode==kGGEMode && std::filesystem::exists(dir/"wheel-e2e.flag")){
            static std::string previousWheel;
            std::ostringstream wheel;
            // The wheel stays open behind Steve until the player accepts.
            if(opening.beat()==OpeningBeat::Core && dialogue.visible){
                wheel<<"steve ";
                switch(dialogue.page){
                case StevePage::Arrival:wheel<<"arrival";break;
                case StevePage::Offer:wheel<<"offer";break;
                case StevePage::Choice:wheel<<"choice";break;
                case StevePage::Worlds:wheel<<"worlds";break;
                case StevePage::Body:wheel<<"body";break;
                }
            }else native_menu::writeWheelState(wheel);
            const auto state=wheel.str();
            if(state!=previousWheel){
                std::ofstream(dir/"wheel-state.log",std::ios::app)
                    <<(state.empty()?"other":state)<<'\n';
                previousWheel=state;
            }
        }
        return;
    }
    native_galaxy::observeLineage(dir);
    auto* home=Simulator::GetPlayerHomePlanet();
    auto* star=Simulator::GetActiveStarRecord();
    if(!home || !star)return;
    const auto context=Simulator::GetCurrentContext();
    if(context==SpaceContext::Galaxy && !std::filesystem::exists(dir/"core-ship.log")){
        if(auto* ship=Simulator::GetPlayerUFO()){
            const auto key=ship->GetModelKey();
            if(key.instanceID)std::ofstream(dir/"core-ship.log")<<"ufo "<<key.instanceID<<' '<<key.groupID<<'\n';
        }
    }
    const bool core=star->mType==Simulator::StarType::GalacticCore;
    const ResourceKey staffKey(id("genesisdevice"),0,0);
    auto* inventory=SimulatorSpaceGame.mpPlayerInventory.get();
    int charges=-1;
    if(inventory && inventory->HasTool(staffKey)){
        for(size_t i=0;i<inventory->GetItemCount();++i){
            auto* item=inventory->GetItem(i);
            if(!item || item->GetType()!=Simulator::cSpaceToolData::TYPE)continue;
            auto* tool=static_cast<Simulator::cSpaceToolData*>(item);
            if(tool->GetItemInstanceID()==staffKey.instanceID){
                charges=tool->mCurrentAmmoCount;
                break;
            }
        }
    }
    std::ostringstream state;
    state<<(context==SpaceContext::Galaxy?"map":context==SpaceContext::SolarSystem?"system":"other")
         <<' '<<core<<' '<<native_menu::solarOpeningCinematic()<<' '<<(opening.beat()==OpeningBeat::Core)
         <<' '<<native_galaxy::stageActive()<<' '<<home->mKey.internalValue<<' '<<charges;
    if(state.str()!=previous){
        previous=state.str();
        std::ofstream(dir/"core-state.log",std::ios::app)<<previous<<'\n';
    }
    const auto request=dir/"core-command";
    std::string command;
    if(!(std::ifstream(request)>>command))return;
    std::filesystem::remove(request);
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return;
    if(command=="atlas" && !native_galaxy::stageActive()){
        native_galaxy::beginStage();
    }else if(command=="stars"){
        std::ofstream out(dir/"stars.tmp");
        out<<std::hexfloat;
        for(const auto& sector:manager->mStarRecordGrid)for(const auto& record:sector){
            if(record)out<<record->mKey.internalValue<<' '<<record->mPosition.x<<' '
                <<record->mPosition.y<<' '<<record->mPosition.z<<' '<<int(record->mType)<<'\n';
        }
        out.close();
        if(out)std::filesystem::rename(dir/"stars.tmp",dir/"stars.tsv");
    }else if(command=="zoom" && core && context==SpaceContext::Galaxy){
        const auto size=game_window::clientSize();
        auto* mode=GameModeManager.GetActiveMode();
        if(mode)mode->OnMouseWheel(WHEEL_DELTA,size.x*.5f,size.y*.5f,MouseState{0});
    }else if(command=="leave" && core && context==SpaceContext::SolarSystem){
        switchSpaceView(context);
    }else if(command=="approach" && context==SpaceContext::Galaxy){
        if(!inventory)return;
        for(const auto driveID:{id("interstellardrive"),id("interstellardrive_upgrade4")}){
            const ResourceKey key(driveID,TypeIDs::prop,0x30608F0B);
            cSpaceToolDataPtr drive;
            if(!inventory->HasTool(key) && ToolManager.LoadTool(key,drive))inventory->AddItem(drive.get());
        }
        for(const auto& sector:manager->mStarRecordGrid)for(const auto& record:sector){
            if(record && record->mType==Simulator::StarType::GalacticCore){
                Simulator::SpaceTeleportTo(record.get());
                return;
            }
        }
    }
}
