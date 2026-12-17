#pragma once
#include <Windows.h>
#include <string>
#include <string_view>

namespace native_galaxy::detail {
inline std::wstring foldPlanetName(std::wstring_view value){
    if(value.empty())return {};
    const auto length=int(value.size());
    const auto size=LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_LOWERCASE,
        value.data(),length,nullptr,0,nullptr,nullptr,0);
    if(!size)return std::wstring(value);
    std::wstring result(size,L'\0');
    if(!LCMapStringEx(LOCALE_NAME_INVARIANT,LCMAP_LOWERCASE,
        value.data(),length,result.data(),size,nullptr,nullptr,0))return std::wstring(value);
    return result;
}
}
