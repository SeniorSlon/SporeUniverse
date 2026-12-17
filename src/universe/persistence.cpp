#include "camera.h"
#include "persistence.h"
#include "campaign_format.h"

namespace native_galaxy::detail {
std::wstring wide(const eastl::string16& value){return {value.begin(),value.end()};}
bool load(){
    std::error_code error;
    const bool exists=std::filesystem::exists(saveFile,error);
    if(error || !exists)return !error;
    std::ifstream in(saveFile);
    return readCampaign(in,worldsByPlanetId,contacts,galaxies,planetDirectory);
}

bool save(){
    if(saveBlocked || saveFile.empty())return false;
    auto temporary=saveFile;
    temporary+=L".tmp";
    std::ofstream out(temporary,std::ios::trunc);
    writeCampaign(out,worldsByPlanetId,contacts,galaxies,planetDirectory);
    out.close();
    if(out && MoveFileExW(temporary.c_str(),saveFile.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        wildlifeDirty=false;
        return true;
    }
    notice=L"Не удалось сохранить Вселенную.";
    playing=false;
    trace("atlas-save-failed");
    return false;
}
}
