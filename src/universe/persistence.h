#pragma once
#include "state.h"

namespace native_galaxy::detail {
std::wstring wide(const eastl::string16& value);
bool load();
bool save();
}
