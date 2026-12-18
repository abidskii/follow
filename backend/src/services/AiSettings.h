#pragma once
#include <json/json.h>
#include <string>
namespace reject {
struct AiConfig {
  std::string protocol, endpoint, model, key;
  std::string provider = "server";
};
AiConfig activeAiConfig();
Json::Value aiSettings();
Json::Value changeAiSettings(const Json::Value &input, bool reset);
void testAiSettings(const Json::Value &input);
} // namespace reject
