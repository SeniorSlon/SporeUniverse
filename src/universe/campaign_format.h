#pragma once
#include "campaign_types.h"
#include <iosfwd>

namespace native_galaxy::detail {
std::string utf8(const std::wstring& value);
bool readCampaign(std::istream& in,std::map<uint32_t,World>& worlds,
                  std::set<std::pair<uint32_t,uint32_t>>& relations,std::vector<Galaxy>& regions,PlanetDirectory& directory);
void writeCampaign(std::ostream& out,const std::map<uint32_t,World>& worldsByPlanetId,
                   const std::set<std::pair<uint32_t,uint32_t>>& contacts,const std::vector<Galaxy>& galaxies,const PlanetDirectory& directory);
}
