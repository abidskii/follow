#pragma once
#include "repositories/PgRepository.h"
namespace reject {
class JobRepository : public PgRepository {
public:
  JobRepository();
  Json::Value enqueue(const std::string &kind, bool batch = false);
  Json::Value control(const std::string &id, const std::string &action);
  Json::Value latest();
  Json::Value claim(int timeout);
  void pauseForLimit(const Json::Value &job, const std::string &detail,
                     int seconds);
  void finish(const Json::Value &job, const std::string &state,
              const std::string &detail, int delay, bool resetAttempts);
};
} // namespace reject
