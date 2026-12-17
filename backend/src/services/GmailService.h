#pragma once
#include <functional>
#include <json/json.h>
#include <string>

namespace reject {
class GmailRepository;
struct GmailConfig {
  std::string clientId, clientSecret, redirect, key;
  static GmailConfig environment();
};
struct GoogleReply {
  long status;
  Json::Value body;
};
using GoogleRequest =
    std::function<GoogleReply(const std::string &url, const std::string &form,
                              const std::string &bearer)>;
GoogleReply requestGoogle(const std::string &url, const std::string &form,
                          const std::string &bearer);

class GmailService {
  GmailConfig config;
  GoogleRequest request;
  std::string accessToken(GmailRepository &repo, const Json::Value &info) const;
  std::string seal(const std::string &plain) const;
  std::string open(const std::string &cipher) const;

public:
  explicit GmailService(GmailConfig config,
                        GoogleRequest request = requestGoogle);
  struct Authorization {
    std::string url, cookie;
  };
  Authorization authorize() const;
  void callback(const std::string &cookie, const std::string &state,
                const std::string &code) const;
  Json::Value sync(const Json::Value &job = {}) const;
  void fetchBody(Json::Value &mail) const;
  bool fetchPreview(Json::Value &mail) const;
  void disconnect() const;
};
} // namespace reject
