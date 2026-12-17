#pragma once
#include "services/LlmClient.h"
namespace reject {
Json::Value classifyNext(const LlmClient &client, const std::string &model,
                         const std::string &mailbox = {},
                         const std::string &id = {},
                         const Json::Value &batch = {}, bool recover = false);
}
