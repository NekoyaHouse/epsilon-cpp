#include "storage_id.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace epsilon::detail {

void ValidateStorageId(std::string_view id)
{
    const bool reserved_device = id == "con" || id == "prn" || id == "aux" || id == "nul"
        || (id.size() == 4 && (id.starts_with("com") || id.starts_with("lpt"))
            && id.back() >= '0' && id.back() <= '9');
    const bool valid_characters = std::ranges::all_of(id, [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')
            || ch == '_' || ch == '-' || ch == ' ';
    });
    if (id.empty() || id.front() == ' ' || id.back() == ' ' || reserved_device
        || !valid_characters) {
        throw std::invalid_argument("Invalid module or profile ID: " + std::string(id));
    }
}

}  // namespace epsilon::detail
