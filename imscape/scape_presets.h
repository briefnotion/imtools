// Ready-made scenes (and what an imclock weather reading turns into).
#pragma once

#include <string>
#include <vector>

#include "scape_world.h"

namespace imscape
{

bool preset_by_name(const std::string &Name, SCENE &Out);
std::vector<std::string> preset_names();

}   // namespace imscape
