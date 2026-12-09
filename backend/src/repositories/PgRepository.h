#pragma once
#include <json/json.h>
#include <libpq-fe.h>
#include <memory>
#include <string>
#include <vector>

namespace reject {
class PgRepository {
  std::unique_ptr<PGconn, decltype(&PQfinish)> connection;

protected:
  Json::Value query(const std::string &sql,
                    const std::vector<std::string> &args = {});

public:
  PgRepository();
  void beginRead();
  void beginWrite();
  void commit();
};
} // namespace reject
