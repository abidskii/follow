#pragma once
#include <json/json.h>
#include <libpq-fe.h>
#include <memory>
#include <string>
#include <vector>

namespace reject {
struct ListOptions {
  std::string search, statuses, sort = "updatedAt", direction = "desc";
  int page = 1, size = 25;
};

class ApplicationRepository {
  std::unique_ptr<PGconn, decltype(&PQfinish)> connection;
  Json::Value query(const std::string &sql,
                    const std::vector<std::string> &args = {});

public:
  ApplicationRepository();
  void beginRead();
  void beginWrite();
  void commit();
  Json::Value get(const std::string &id, bool lock = false);
  Json::Value list(const ListOptions &options);
  Json::Value dashboard();
  Json::Value history(const std::string &id);
  std::string save(const std::string &id, const Json::Value &fields);
  void record(const std::string &id, const std::string &previous);
  void erase(const std::string &id);
};
} // namespace reject
