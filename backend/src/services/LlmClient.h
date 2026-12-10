#pragma once
#include <json/json.h>
#include <string>
namespace reject {
struct Classification {
  std::string kind, company, title;
  bool confident;
};
class LlmClient {
public:
  virtual ~LlmClient() = default;
  virtual Classification classify(const Json::Value &email) const = 0;
};
class HttpLlmClient final : public LlmClient {
public:
  std::string protocol, endpoint, model, key;
  HttpLlmClient();
  Classification classify(const Json::Value &email) const override;
};
} // namespace reject
