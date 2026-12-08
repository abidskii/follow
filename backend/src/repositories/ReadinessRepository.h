#pragma once

#include <drogon/orm/DbClient.h>
#include <functional>

namespace reject {

void checkDatabaseReadiness(const drogon::orm::DbClientPtr& database,
                            const std::function<void(bool)>& complete);

} // namespace reject
