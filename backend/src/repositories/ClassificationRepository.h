#pragma once
#include "repositories/PgRepository.h"
#include "services/LlmClient.h"
namespace reject {
class ClassificationRepository : public PgRepository {
public:
  bool lock();
  Json::Value next(const std::string &mailbox, const std::string &id,
                   bool recover = false);
  void filter(const Json::Value &mail, const std::string &reason);
  void recovered(const Json::Value &mail);
  Json::Value filtered(int page);
  Json::Value matches(const Classification &c, const std::string &evidence);
  void save(const Json::Value &mail, const Classification &c,
            const std::string &model, const std::string &decision,
            const std::string &id);
  void advanceBatch(const Json::Value &job, const std::string &category);
  Json::Value reviews();
  bool resolve(const std::string &mailbox, const std::string &message,
               const std::string &id);
};
} // namespace reject
