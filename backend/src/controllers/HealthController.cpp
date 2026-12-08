#include "controllers/HealthController.h"
#include "repositories/ReadinessRepository.h"

#include <drogon/drogon.h>

namespace reject {

drogon::HttpResponsePtr healthResponse(bool healthy)
{
    Json::Value body(Json::objectValue);
    body["status"] = healthy ? "ok" : "unavailable";
    auto response = drogon::HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(healthy ? drogon::k200OK : drogon::k503ServiceUnavailable);
    response->addHeader("Cache-Control", "no-store");
    return response;
}

void registerHealthRoutes(const drogon::orm::DbClientPtr& database)
{
    using Reply = std::function<void(const drogon::HttpResponsePtr&)>;

    for (const auto* path : {"/health/live", "/api/health/live"}) {
        drogon::app().registerHandler(path, [](const drogon::HttpRequestPtr&, Reply&& reply) {
            reply(healthResponse(true));
        }, {drogon::Get});
    }
    for (const auto* path : {"/health/ready", "/api/health/ready"}) {
        drogon::app().registerHandler(path, [database](const drogon::HttpRequestPtr&, Reply&& reply) {
            checkDatabaseReadiness(database, [reply = std::move(reply)](bool healthy) {
                reply(healthResponse(healthy));
            });
        }, {drogon::Get});
    }
}

} // namespace reject
