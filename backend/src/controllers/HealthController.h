#pragma once

#include <drogon/HttpResponse.h>
#include <drogon/orm/DbClient.h>

namespace reject {

drogon::HttpResponsePtr healthResponse(bool healthy);
void registerHealthRoutes(const drogon::orm::DbClientPtr& database);

} // namespace reject
