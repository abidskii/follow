#include "app/HttpBoundary.h"
#include "services/JobWorkers.h"
#include "controllers/GmailController.h"
#include "controllers/HealthController.h"
#include "controllers/ApplicationController.h"

#include <drogon/drogon.h>

#include <charconv>
#include <cstdlib>
#include <iostream>
#include <string_view>

namespace {

const char* setting(const char* name, const char* fallback)
{
    const char* value = std::getenv(name);
    return value && *value ? value : fallback;
}

} // namespace

int main()
{
    const std::string_view portText = setting("APP_PORT", "8080");
    unsigned short port{};
    const auto end = portText.data() + portText.size();
    const auto [parsed, error] = std::from_chars(portText.data(), end, port);
    if (error != std::errc{} || parsed != end || port == 0) {
        std::cerr << "APP_PORT must be an integer between 1 and 65535\n";
        return 1;
    }

    // libpq reads PGHOST, PGPORT, PGDATABASE, PGUSER, and password settings.
    auto database = drogon::orm::DbClient::newPgClient("connect_timeout=3", 1);
    database->setTimeout(2.0);
    reject::registerHealthRoutes(database);
    reject::registerApplicationRoutes();
    reject::registerGmailRoutes();

    reject::configureHttpBoundary(setting("APP_PUBLIC_ORIGIN", ""));
    reject::JobWorkers workers;
    drogon::app()
        .setMaxConnectionNum(128)
        .setIdleConnectionTimeout(30)
        .setStaticFilesCacheTime(-1)
        .setClientMaxBodySize(512 * 1024)
        .setDocumentRoot(setting("APP_DOCUMENT_ROOT", "frontend/dist"))
        .addListener(setting("APP_BIND_ADDRESS", "127.0.0.1"), port)
        .run();
}
