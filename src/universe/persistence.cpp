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
    return readCampaign(in,worldsByPlanetId,contacts,galaxies);
}

bool save(){
    if(saveBlocked || saveFile.empty()){
        notice=saveBlocked?L"Не удалось прочитать мир. Проверьте копию сохранения.":L"Нет пути к файлу. Откройте кампанию заново.";
        return false;
    }
    auto temporary=saveFile;
    temporary+=L".tmp";
    std::ofstream out(temporary,std::ios::trunc);
    const bool opened=out.is_open();
    if(opened)writeCampaign(out,worldsByPlanetId,contacts,galaxies);
    out.close();
    if(out && MoveFileExW(temporary.c_str(),saveFile.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        wildlifeDirty=false;
        return true;
    }
    if(!opened)notice=L"Файл не открылся. Проверьте доступ к папке.";
    else if(!out)notice=L"Запись прервалась. Проверьте место на диске.";
    else notice=L"Не удалось заменить файл. Проверьте доступ к нему.";
    playing=false;
    trace("atlas-save-failed");
    return false;
}
}
