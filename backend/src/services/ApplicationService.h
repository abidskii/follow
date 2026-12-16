#pragma once
#include "repositories/ApplicationRepository.h"
#include <stdexcept>
namespace reject {
struct ApiError : std::runtime_error {
  int status;
  std::string field;
  ApiError(int s, std::string message, std::string f = {})
      : std::runtime_error(message), status(s), field(std::move(f)) {}
};
int positiveInt(const std::string &value, const std::string &field);
void validateStatus(const std::string &status);
Json::Value readApplication(const std::string &id, bool history);
Json::Value readDashboard();
Json::Value readAnalytics();
Json::Value listApplications(const ListOptions &options);
// The caller owns the transaction when adding related records atomically.
Json::Value writeInTransaction(ApplicationRepository &repo,
                               const std::string &id, Json::Value fields,
                               bool remove);
Json::Value writeApplication(const std::string &id, Json::Value fields,
                             bool remove);
} // namespace reject
