#include "controllers/GmailController.h"
#include "repositories/GmailRepository.h"
#include "services/ApplicationService.h"
#include "services/GmailService.h"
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
       !req->getJsonObject()->empty()))
    throw ApiError(400, "Expected an empty JSON object");
  if (action != "callback" && !req->query().empty())
    throw ApiError(400, "Unexpected query parameter");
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
       {"status", "callback", "connect", "sync", "disconnect"}) {
    app().registerHandler(
        base + action,
        [](const HttpRequestPtr &req,
           std::function<void(const HttpResponsePtr &)> &&reply) {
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
        {action == "status" || action == "callback" ? Get : Post});
  }
}
} // namespace reject
