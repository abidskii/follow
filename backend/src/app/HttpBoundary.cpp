#include "app/HttpBoundary.h"
#include <drogon/drogon.h>
#include <regex>

namespace reject {
void configureHttpBoundary(const std::string &publicOrigin) {
  using namespace drogon;
  static const std::regex httpsOrigin(
      R"(^https://[a-zA-Z0-9.-]+(:[0-9]{1,5})?$)");
  if (!publicOrigin.empty() && !std::regex_match(publicOrigin, httpsOrigin))
    throw std::invalid_argument("APP_PUBLIC_ORIGIN must be an HTTPS origin");
  app().registerSyncAdvice([publicOrigin](
                               const HttpRequestPtr &req) -> HttpResponsePtr {
    static const std::regex loopback(
        R"(^(localhost|127\.0\.0\.1|\[::1\])(:[0-9]{1,5})?$)");
    const auto &host = req->getHeader("host");
    bool local = host.size() <= 32 && std::regex_match(host, loopback);
    bool publicHost = !publicOrigin.empty() && publicOrigin.substr(8) == host;
    const auto &origin = req->getHeader("origin");
    bool write = req->method() == Post || req->method() == Patch ||
                 req->method() == Delete || req->method() == Put;
    if ((local || publicHost) &&
        (!write || (req->getHeader("sec-fetch-site") != "cross-site" &&
                    (origin.empty() || (publicHost && origin == publicOrigin) ||
                     (local && origin == "http://" + host)))))
      return nullptr;
    Json::Value body;
    body["error"]["code"] = "forbidden";
    body["error"]["message"] = "Request origin is not allowed";
    auto response = HttpResponse::newHttpJsonResponse(body);
    response->setStatusCode(k403Forbidden);
    return response;
  });
  app().registerPreSendingAdvice(
      [](const HttpRequestPtr &req, const HttpResponsePtr &response) {
        auto id = utils::getUuid();
        auto route = req->matchedPathPattern();
        // Use registered API patterns only. Static and unmatched paths are
        // client input.
        if (!route.starts_with("/api/") && !route.starts_with("/health/"))
          route = "static-or-unmatched";
        LOG_INFO << "request_id=" << id << " route=" << std::string(route)
                 << " status=" << static_cast<int>(response->statusCode())
                 << " duration_us="
                 << trantor::Date::now().microSecondsSinceEpoch() -
                        req->creationDate().microSecondsSinceEpoch();
        response->addHeader("X-Request-ID", id);
        response->addHeader("Referrer-Policy", "no-referrer");
        response->addHeader("X-Content-Type-Options", "nosniff");
        response->addHeader(
            "Content-Security-Policy",
            "default-src 'self'; style-src 'self' 'unsafe-inline'; "
            "frame-ancestors 'none'; base-uri 'none'; object-src 'none'");
        response->addHeader("Permissions-Policy", "camera=(), microphone=(), geolocation=()");
        response->addHeader("Cross-Origin-Resource-Policy", "same-origin");
        if (req->path().starts_with("/api/"))
          response->addHeader("Cache-Control", "no-store");
        else if (req->path() == "/" || req->path() == "/index.html" ||
                 req->path() == "/theme.js")
          response->addHeader("Cache-Control", "no-cache");
      });
}
} // namespace reject
