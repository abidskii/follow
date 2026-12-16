#include "repositories/ReadinessRepository.h"

namespace reject {

void checkDatabaseReadiness(const drogon::orm::DbClientPtr& database,
                            const std::function<void(bool)>& complete)
{
    database->execSqlAsync(
        "SELECT 1 FROM public.schema_migrations "
        "HAVING string_agg(version::text || ':' || checksum, ',' ORDER BY version) = $1",
        [complete](const drogon::orm::Result& rows) { complete(!rows.empty()); },
        [complete](const drogon::orm::DrogonDbException&) { complete(false); },
        std::string(EXPECTED_MIGRATIONS));
}

} // namespace reject
