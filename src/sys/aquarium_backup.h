#pragma once

#include <string>
#include <string_view>

#include "core/ecosystem.h"

namespace tt {

inline constexpr std::string_view aquarium_backup_format = "termtank-aquarium-v1";
std::string encode_aquarium_backup(const EcosystemSave& saved);
bool decode_aquarium_backup(std::string_view data, EcosystemSave& saved);

}
