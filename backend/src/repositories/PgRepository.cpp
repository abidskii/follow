#include "repositories/PgRepository.h"
#include "services/JobWorkers.h"
#include <stdexcept>
namespace reject {
PgRepository::PgRepository()
    : connection(PQconnectdb("connect_timeout=3"), PQfinish) {
  if (PQstatus(connection.get()) != CONNECTION_OK)
    throw std::runtime_error("database unavailable");
}
Json::Value PgRepository::query(const std::string &sql,
                                const std::vector<std::string> &args) {
  // Bound database work by the same deadline as provider I/O. Short statement
  // waits also allow an interrupted attempt to release its transaction
  // promptly.
  if (int remaining = remainingJobMillis()) {
    auto timeout = std::to_string(std::min(remaining, 3000));
    const char *value = timeout.c_str();
    std::unique_ptr<PGresult, decltype(&PQclear)> configured(
        PQexecParams(connection.get(),
                     "SELECT set_config('statement_timeout',$1,false)", 1,
                     nullptr, &value, nullptr, nullptr, 0),
        PQclear);
    if (PQresultStatus(configured.get()) != PGRES_TUPLES_OK)
      throw std::runtime_error("database unavailable");
  }
  std::vector<const char *> values;
  for (const auto &value : args)
    values.push_back(value.c_str());
  std::unique_ptr<PGresult, decltype(&PQclear)> result(
      PQexecParams(connection.get(), sql.c_str(), values.size(), nullptr,
                   values.data(), nullptr, nullptr, 0),
      PQclear);
  auto status = PQresultStatus(result.get());
  if (status != PGRES_TUPLES_OK && status != PGRES_COMMAND_OK)
    throw std::runtime_error("database operation failed");
  Json::Value rows(Json::arrayValue);
  for (int i = 0; i < PQntuples(result.get()); ++i) {
    Json::Value row(Json::objectValue);
    for (int j = 0; j < PQnfields(result.get()); ++j) {
      auto name = PQfname(result.get(), j);
      if (PQgetisnull(result.get(), i, j))
        row[name] = Json::nullValue;
      else if (PQftype(result.get(), j) == 23)
        row[name] = std::stoi(PQgetvalue(result.get(), i, j));
      else
        row[name] = PQgetvalue(result.get(), i, j);
    }
    rows.append(row);
  }
  return rows;
}
void PgRepository::beginWrite() { query("BEGIN"); }
void PgRepository::beginRead() {
  query("BEGIN ISOLATION LEVEL REPEATABLE READ READ ONLY");
}
void PgRepository::commit() { query("COMMIT"); }
} // namespace reject
