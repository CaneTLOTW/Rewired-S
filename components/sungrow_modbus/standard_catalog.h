#pragma once
#include "profiles.h"

namespace p997 {
std::string catalog();
// Custom IDs remain unrestricted. Reserved IDs retain their physical unit and display units.
bool standard_valid(const Row &r);
}  // namespace p997
