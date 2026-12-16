#include "controllers/ApplicationController.h"
#include "services/ApplicationService.h"
#include <charconv>
#include <drogon/drogon.h>
#include <set>
#include <trantor/utils/ConcurrentTaskQueue.h>

namespace reject {
using namespace drogon;
using Reply = std::function<void(const HttpResponsePtr &)>;
namespace {
using Params = std::multimap<std::string, std::string>;
Params parameters(const HttpRequestPtr &req) {
  Params result;
  std::istringstream stream(req->query());
  std::string part;
  while (std::getline(stream, part, '&')) {
    auto split = part.find('=');
    auto key = utils::urlDecode(part.substr(0, split));
    auto value =
        split == part.npos ? "" : utils::urlDecode(part.substr(split + 1));
    if (value.find('\0') != value.npos)
      throw ApiError(400, "Invalid query parameter", key);
    if (key != "status" && result.contains(key))
      throw ApiError(400, "Repeated query parameter", key);
    result.emplace(key, value);
  }
  return result;
}
ListOptions listOptions(const Params &params) {
  ListOptions options;
  for (const auto &[key, value] : params) {
    if (key == "status") {
      validateStatus(value);
      if (!options.statuses.empty())
        options.statuses += ',';
      options.statuses += value;
    } else if (key == "q")
      options.search = value;
    else if (key == "page")
      options.page = positiveInt(value, key);
    else if (key == "pageSize")
      options.size = positiveInt(value, key);
    else if (key == "sort")
      options.sort = value;
    else if (key == "direction")
      options.direction = value;
    else
      throw ApiError(400, "Unknown query parameter", key);
  }
  static const std::set<std::string> sorts{"createdAt", "updatedAt",
                                           "companyName", "jobTitle"};
  if (!sorts.contains(options.sort))
    throw ApiError(400, "Unsupported sort", "sort");
  if (options.direction != "asc" && options.direction != "desc")
    throw ApiError(400, "Unsupported direction", "direction");
  if (options.size > 100)
    throw ApiError(400, "Page size exceeds 100", "pageSize");
  return options;
}
HttpResponsePtr handle(const HttpRequestPtr &req, const std::string &id,
                       bool history) {
  if (!id.empty()) {
    long long value{};
    auto [end, err] = std::from_chars(id.data(), id.data() + id.size(), value);
    if (err != std::errc{} || value < 1 || end != id.data() + id.size())
      throw ApiError(400, "Invalid application ID", "id");
  }
  auto params = parameters(req);
  Json::Value result;
  if (req->path() == "/api/v1/dashboard" || req->path() == "/api/v1/analytics") {
    if (!params.empty())
      throw ApiError(400, "Unexpected query parameter");
    result = req->path() == "/api/v1/dashboard" ? readDashboard() : readAnalytics();
  } else if (req->method() == Get && id.empty())
    result = listApplications(listOptions(params));
  else if (req->method() == Delete) {
    if (params.size() != 1 || !params.contains("version"))
      throw ApiError(400, "Expected version parameter", "version");
    Json::Value fields;
    fields["version"] = positiveInt(params.find("version")->second, "version");
    writeApplication(id, fields, true);
    auto response = HttpResponse::newHttpResponse();
    response->setStatusCode(k204NoContent);
    return response;
  } else {
    if (!params.empty())
      throw ApiError(400, "Unexpected query parameter");
    if (req->method() == Get)
      result = readApplication(id, history);
    else {
      auto body = req->getJsonObject();
      if (!body)
        throw ApiError(400, "Expected JSON object");
      result = writeApplication(id, *body, false);
    }
  }
  auto response = HttpResponse::newHttpJsonResponse(result);
  if (req->method() == Post)
    response->setStatusCode(k201Created);
  return response;
}
HttpResponsePtr errorResponse(const ApiError &e) {
  Json::Value body;
  auto &error = body["error"];
  error["code"] = e.status == 400   ? "invalid_input"
                  : e.status == 404 ? "not_found"
                  : e.status == 409 ? "version_conflict"
                  : e.status == 503 ? "busy"
                                    : "internal_error";
  error["message"] = e.what();
  if (!e.field.empty())
    error["fields"][e.field] = e.what();
  auto response = HttpResponse::newHttpJsonResponse(body);
  response->setStatusCode(static_cast<HttpStatusCode>(e.status));
  return response;
}
void dispatch(HttpRequestPtr req, Reply reply, std::string id = {},
              bool history = false) {
  static trantor::ConcurrentTaskQueue workers(4, "application-db");
  if (workers.getTaskCount() >= 32) {
    auto response = errorResponse(ApiError(503, "Application service is busy"));
    response->addHeader("Retry-After", "1");
    reply(response);
    return;
  }
  workers.runTaskInQueue([req, reply, id, history] {
    HttpResponsePtr response;
    try {
      response = handle(req, id, history);
    } catch (const ApiError &e) {
      response = errorResponse(e);
    } catch (const std::exception &) {
      response = errorResponse(ApiError(500, "Database operation failed"));
    }
    reply(response);
  });
}
} // namespace
void registerApplicationRoutes() {
  const std::string base = "/api/v1/applications";
  for (auto path : {"/api/v1/dashboard", "/api/v1/analytics"})
    app().registerHandler(path,
                        [](const HttpRequestPtr &req, Reply &&reply) {
                          dispatch(req, std::move(reply));
                        }, {Get});
  app().registerHandler(base,
                        [](const HttpRequestPtr &req, Reply &&reply) {
                          dispatch(req, std::move(reply));
                        },
                        {Get, Post});
  app().registerHandler(
      base + "/{1}",
      [](const HttpRequestPtr &req, Reply &&reply, std::string id) {
        dispatch(req, std::move(reply), id);
      },
      {Get, Patch, Delete});
  app().registerHandler(
      base + "/{1}/history",
      [](const HttpRequestPtr &req, Reply &&reply, std::string id) {
        dispatch(req, std::move(reply), id, true);
      },
      {Get});
}
} // namespace reject
