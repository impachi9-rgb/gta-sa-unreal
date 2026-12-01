#pragma once

#include "PedPhysics.h"
#include "SaCoreExport.h"

#include <string>
#include <string_view>
#include <unordered_map>

namespace sa {

// data/object.dat as CObjectData::Initialise (0x5B5360) reads it: CFileLoader::LoadLine turns
// commas and control characters into spaces, ';' and '#' lines are comments, '*' ends the
// table, and sscanf needs the 13 fields (name, seven floats, five integers). Buoyancy is
// 100 / percentSubmerged * mass / 125 in single precision. A row equal to the default data
// (mass 99999, multiplier 1, no damage effect, no or fence-part response) takes the default
// record instead of its own values. Keys are lower-case model names; the first row wins.
SA_CORE_API std::unordered_map<std::string, PedObjectInfo> LoadObjectData(std::string_view text);

}
