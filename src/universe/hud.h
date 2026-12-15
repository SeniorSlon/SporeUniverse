#pragma once
#include "state.h"

namespace native_galaxy::detail {
std::optional<std::pair<uint32_t,uint32_t>> regionalContact(uint32_t galaxy);
void refresh(SpaceContext context);
Orbit layout(float width,float height);
}
