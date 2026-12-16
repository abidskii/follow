#pragma once
#include "repositories/ApplicationRepository.h"

namespace reject {
class AgentRepository : public ApplicationRepository {
public:
  bool acquire();
  bool exists(const std::string &url);
  std::string recordEvent(const Json::Value &row, const std::string &target,
                          const std::string &fingerprint);
  Json::Value journal(const std::string &id);
  bool reserve(const std::string &ticket, const Json::Value &row,
               const std::string &fingerprint);
  Json::Value resolve(const std::string &ticket, const std::string &id,
                      bool submitted, bool manual);
};
} // namespace reject
