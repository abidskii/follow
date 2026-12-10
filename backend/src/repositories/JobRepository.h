#pragma once
#include "repositories/PgRepository.h"
namespace reject {
class JobRepository : public PgRepository {
public:
  JobRepository();
  Json::Value enqueue(const std::string &kind);
  Json::Value latest();
  Json::Value claim(int timeout);
  void finish(const Json::Value &job, const std::string &state,
              const std::string &detail, int delay, bool resetAttempts);
};
} // namespace reject
