#pragma once
#include "repositories/PgRepository.h"
namespace reject {
struct ListOptions {
  std::string search, statuses, sort = "updatedAt", direction = "desc";
  int page = 1, size = 25;
};

class ApplicationRepository : public PgRepository {
public:
  Json::Value get(const std::string &id, bool lock = false);
  Json::Value list(const ListOptions &options);
  Json::Value dashboard();
  Json::Value analytics();
  Json::Value history(const std::string &id);
  std::string save(const std::string &id, const Json::Value &fields);
  void record(const std::string &id, const std::string &previous);
  void erase(const std::string &id);
};
} // namespace reject
