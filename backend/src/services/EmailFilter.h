#pragma once
#include <string>
#include <string_view>

namespace reject {
// Empty means allow classification. Only a local reason is persisted on skip.
std::string filterReason(std::string_view mode, std::string_view sender,
                         std::string_view subject, std::string_view preview);
} // namespace reject
