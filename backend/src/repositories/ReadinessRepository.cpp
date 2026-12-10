#include "repositories/ReadinessRepository.h"

namespace reject {

void checkDatabaseReadiness(const drogon::orm::DbClientPtr& database,
                            const std::function<void(bool)>& complete)
{
    database->execSqlAsync(
        "SELECT 1 FROM public.schema_migrations HAVING array_agg(version ORDER BY version) = ARRAY[1,2,3,4]::bigint[]",
        [complete](const drogon::orm::Result& rows) { complete(!rows.empty()); },
        [complete](const drogon::orm::DrogonDbException&) { complete(false); });
}

} // namespace reject
