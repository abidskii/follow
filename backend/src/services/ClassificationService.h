#pragma once
#include "services/GmailService.h"
#include "services/LlmClient.h"
namespace reject {
Json::Value readClassifiedEmail(const std::string &id,
                                const GmailService *gmail = nullptr);
Json::Value classifyNext(const LlmClient &client, const std::string &model,
                         const std::string &mailbox = {},
                         const std::string &id = {},
                         const Json::Value &batch = {},
                         const GmailService *gmail = nullptr);
} // namespace reject
