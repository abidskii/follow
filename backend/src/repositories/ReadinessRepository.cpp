#include "repositories/ReadinessRepository.h"

namespace reject {

void checkDatabaseReadiness(const drogon::orm::DbClientPtr& database,
                            const std::function<void(bool)>& complete)
{
    database->execSqlAsync(
        "SELECT version FROM public.schema_migrations WHERE version = 1",
        [complete](const drogon::orm::Result& rows) { complete(!rows.empty()); },
        [complete](const drogon::orm::DrogonDbException&) { complete(false); });
}

} // namespace reject
