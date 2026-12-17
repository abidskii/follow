#include "controllers/GmailController.h"
#include "repositories/ClassificationRepository.h"
#include "repositories/GmailRepository.h"
#include "repositories/JobRepository.h"
#include "services/AiSettings.h"
#include "services/ApplicationService.h"
#include "services/ClassificationService.h"
#include "services/GmailService.h"
#include <charconv>
#include <drogon/drogon.h>
#include <trantor/utils/ConcurrentTaskQueue.h>

namespace reject {
namespace {
using namespace drogon;
const std::string base = "/api/v1/gmail/";
constexpr auto cookieName = "follow_gmail_flow";
HttpResponsePtr handle(const HttpRequestPtr &req) {
  const auto action = req->path().substr(base.size());
  if (req->method() == Post &&
      (req->getHeader("content-type") != "application/json" ||
       !req->getJsonObject() || !req->getJsonObject()->isObject() ||
       (action != "queue-filtered" && action != "ai-save" &&
        action != "ai-test" && action != "review" &&
        action != "classification-control" && !req->getJsonObject()->empty())))
    throw ApiError(400, "Expected an empty JSON object");
  if (action == "filtered") {
    auto query = req->query();
    if (!query.starts_with("page="))
      throw ApiError(400, "Expected page number");
    int page{};
    auto [end, ec] =
        std::from_chars(query.data() + 5, query.data() + query.size(), page);
    if (ec != std::errc{} || end != query.data() + query.size() || page < 1 ||
        page > 1000000)
      throw ApiError(400, "Invalid page");
    auto items = ClassificationRepository{}.filtered(page);
    Json::Value result;
    result["more"] = items.size() > 10;
    if (items.size() > 10)
      items.resize(10);
    result["items"] = items;
    return HttpResponse::newHttpJsonResponse(result);
  }
  if (action != "callback" && !req->query().empty())
    throw ApiError(400, "Unexpected query parameter");
  if (action == "ai-settings")
    return HttpResponse::newHttpJsonResponse(aiSettings());
  if (action == "ai-test") {
    testAiSettings(*req->getJsonObject());
    return HttpResponse::newHttpJsonResponse(Json::Value(Json::objectValue));
  }
  if (action == "ai-save" || action == "ai-reset")
    return HttpResponse::newHttpJsonResponse(
        changeAiSettings(*req->getJsonObject(), action == "ai-reset"));
  if (action == "jobs")
    return HttpResponse::newHttpJsonResponse(JobRepository{}.latest());
  if (action == "classification-control") {
    auto body = req->getJsonObject();
    if (body->size() != 2 || !(*body)["id"].isString() ||
        !(*body)["action"].isString())
      throw ApiError(400, "Expected batch ID and action");
    auto id = (*body)["id"].asString();
    auto operation = (*body)["action"].asString();
    long long n{};
    auto [end, ec] = std::from_chars(id.data(), id.data() + id.size(), n);
    if (ec != std::errc{} || end != id.data() + id.size() || n < 1 ||
        (operation != "pause" && operation != "resume" &&
         operation != "cancel"))
      throw ApiError(400, "Invalid batch control");
    return HttpResponse::newHttpJsonResponse(
        JobRepository{}.control(id, operation));
  }
  if (action == "queue-filtered") {
    const auto &body = *req->getJsonObject();
    if (body.size() != 2)
      throw ApiError(400, "Expected mailbox and message");
    for (auto field : {"mailbox", "message"})
      if (!body[field].isString() || body[field].asString().empty() ||
          body[field].asString().size() > 512 ||
          body[field].asString().find('\0') != std::string::npos)
        throw ApiError(400, "Invalid filtered email");
    (void)HttpLlmClient{};
    auto response = HttpResponse::newHttpJsonResponse(
        JobRepository{}.enqueue("classify", false, body["mailbox"].asString(),
                                body["message"].asString()));
    response->setStatusCode(k202Accepted);
    return response;
  }
  if (action == "queue-sync" || action == "queue-classify" ||
      action == "queue-classify-all") {
    // Validate provider settings locally before creating persistent work.
    if (action != "queue-sync")
      (void)HttpLlmClient{};
    auto result =
        JobRepository{}.enqueue(action == "queue-sync" ? "sync" : "classify",
                                action == "queue-classify-all");
    auto response = HttpResponse::newHttpJsonResponse(result);
    response->setStatusCode(k202Accepted);
    return response;
  }
  if (action == "classify") {
    HttpLlmClient client;
    return HttpResponse::newHttpJsonResponse(
        classifyNext(client, client.model));
  }
  if (action == "reviews")
    return HttpResponse::newHttpJsonResponse(
        ClassificationRepository{}.reviews());
  if (action == "review") {
    auto body = req->getJsonObject();
    if (body->size() != 3)
      throw ApiError(400, "Expected mailbox, message and application ID");
    for (auto field : {"mailbox", "message", "applicationId"})
      if (!(*body)[field].isString() ||
          (*body)[field].asString().size() > 512 ||
          (*body)[field].asString().find('\0') != std::string::npos)
        throw ApiError(400, "Invalid review fields");
    auto id = (*body)["applicationId"].asString();
    if (!id.empty()) {
      long long n{};
      auto [end, error] = std::from_chars(id.data(), id.data() + id.size(), n);
      if (error != std::errc{} || end != id.data() + id.size() || n < 1)
        throw ApiError(400, "Invalid application ID");
    }
    if (!ClassificationRepository{}.resolve((*body)["mailbox"].asString(),
                                            (*body)["message"].asString(), id))
      throw ApiError(409, "Review or application no longer available");
    return HttpResponse::newHttpJsonResponse(Json::Value(Json::objectValue));
  }
  if (action == "status")
    return HttpResponse::newHttpJsonResponse(GmailRepository{}.status());
  auto config = GmailConfig::environment();
  GmailService service(config);
  auto cookie = [&](const std::string &value, int seconds) {
    Cookie c(cookieName, value);
    c.setPath(base + "callback");
    c.setHttpOnly(true);
    c.setSameSite(Cookie::SameSite::kLax);
    c.setSecure(config.redirect.starts_with("https://"));
    c.setMaxAge(seconds);
    return c;
  };
  if (action == "connect") {
    auto auth = service.authorize();
    Json::Value json;
    json["url"] = auth.url;
    auto response = HttpResponse::newHttpJsonResponse(json);
    response->addCookie(cookie(auth.cookie, 600));
    return response;
  }
  if (action == "callback") {
    service.callback(req->getCookie(cookieName), req->getParameter("state"),
                     req->getParameter("code"));
    auto response = HttpResponse::newRedirectionResponse("/#gmail");
    response->addCookie(cookie("", 0));
    return response;
  }
  if (action == "sync")
    return HttpResponse::newHttpJsonResponse(service.sync());
  service.disconnect();
  return HttpResponse::newHttpJsonResponse(Json::Value(Json::objectValue));
}
HttpResponsePtr failure(int status, const char *message) {
  Json::Value result;
  result["error"]["code"] = status == 400   ? "invalid_input"
                            : status == 409 ? "gmail_conflict"
                            : status == 403 ? "permission_denied"
                            : status == 502 ? "provider_error"
                                            : "gmail_unavailable";
  result["error"]["message"] = message;
  auto response = HttpResponse::newHttpJsonResponse(result);
  response->setStatusCode(static_cast<HttpStatusCode>(status));
  return response;
}
} // namespace
void registerGmailRoutes() {
  using namespace drogon;
  static trantor::ConcurrentTaskQueue workers(2, "gmail");
  for (std::string action :
       {"filtered", "queue-filtered", "ai-settings", "ai-test", "ai-save",
        "ai-reset", "queue-sync", "queue-classify", "queue-classify-all",
        "classification-control", "jobs", "classify", "reviews", "review",
        "status", "callback", "connect", "sync", "disconnect"}) {
    app().registerHandler(
        base + action,
        [](const HttpRequestPtr &req,
           std::function<void(const HttpResponsePtr &)> &&reply) {
          if (workers.getTaskCount() >= 16) {
            auto response = failure(503, "Gmail service is busy");
            response->addHeader("Retry-After", "1");
            reply(response);
            return;
          }
          workers.runTaskInQueue([req, reply = std::move(reply)] {
            HttpResponsePtr resp;
            try {
              resp = handle(req);
            } catch (const ApiError &e) {
              resp = failure(e.status, e.what());
            } catch (const std::exception &) {
              resp = failure(500, "Gmail operation failed");
            }
            resp->addHeader("Cache-Control", "no-store");
            resp->addHeader("Referrer-Policy", "no-referrer");
            reply(resp);
          });
        },
        {action == "filtered" || action == "ai-settings" || action == "jobs" ||
                 action == "reviews" || action == "status" ||
                 action == "callback"
             ? Get
             : Post});
  }
}
} // namespace reject
