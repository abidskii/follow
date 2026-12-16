#include "services/ApplicationService.h"
#include <algorithm>
#include <charconv>
#include <map>
#include <regex>
#include <set>
namespace reject {
int positiveInt(const std::string &value, const std::string &field) {
  int n{};
  auto [end, err] =
      std::from_chars(value.data(), value.data() + value.size(), n);
  if (err != std::errc{} || end != value.data() + value.size() || n < 1)
    throw ApiError(400, "Expected a positive integer", field);
  return n;
}
void validateStatus(const std::string &value) {
  static const std::set<std::string> statuses{
      "saved",    "applied", "assessment", "interview",
      "rejected", "offer",   "withdrawn"};
  if (!statuses.contains(value))
    throw ApiError(400, "Unknown application status", "status");
}
Json::Value readApplication(const std::string &id, bool history) {
  ApplicationRepository repo;
  repo.beginRead();
  auto row = repo.get(id);
  if (row.isNull())
    throw ApiError(404, "Application not found");
  if (history)
    row = repo.history(id);
  repo.commit();
  return row;
}
Json::Value readAnalytics() {
  auto result = ApplicationRepository{}.analytics();
  const auto &totals = result["totals"];
  auto submitted = totals["submitted"].asDouble();
  auto rate = [&](const char *key) -> Json::Value {
    if (submitted == 0)
      return Json::nullValue;
    return totals[key].asDouble() / submitted;
  };
  result["responseRate"] = rate("responded");
  result["interviewRate"] = rate("interviewed");
  return result;
}
Json::Value readDashboard() { return ApplicationRepository{}.dashboard(); }
Json::Value listApplications(const ListOptions &o) {
  ApplicationRepository repo;
  repo.beginRead();
  auto result = repo.list(o);
  repo.commit();
  return result;
}
static void validate(Json::Value &fields, bool creating) {
  static const std::map<std::string, int> limits{
      {"companyName", 255},   {"jobTitle", 255}, {"location", 255},
      {"description", 50000}, {"jobUrl", 2048},  {"status", 16}};
  if (!fields.isObject())
    throw ApiError(400, "Expected a JSON object");
  for (const auto &key : fields.getMemberNames()) {
    if (key == "version" && !creating)
      continue;
    if (!limits.contains(key))
      throw ApiError(400, "Unknown field", key);
    auto &v = fields[key];
    bool required = key == "companyName" || key == "jobTitle";
    if (v.isNull() && !required && key != "status")
      continue;
    if (!v.isString())
      throw ApiError(400, "Expected text", key);
    auto s = v.asString();
    if (required) {
      auto start = s.find_first_not_of(" \t\r\n\v\f");
      if (start == s.npos)
        throw ApiError(400, "Required field is blank", key);
      s = s.substr(start, s.find_last_not_of(" \t\r\n\v\f") - start + 1);
      v = s;
    }
    if (s.find('\0') != s.npos ||
        std::count_if(s.begin(), s.end(), [](unsigned char c) {
          return (c & 0xc0) != 0x80;
        }) > limits.at(key))
      throw ApiError(400, "Invalid text or field too long", key);
    if (key == "status")
      validateStatus(s);
    static const std::regex url(R"(^https?://[^/\s?#]+[^\s]*$)",
                                std::regex::icase);
    if (key == "jobUrl" && !std::regex_match(s, url))
      throw ApiError(400, "Expected an absolute HTTP or HTTPS URL", key);
  }
  if (creating)
    for (auto key : {"companyName", "jobTitle"})
      if (!fields.isMember(key))
        throw ApiError(400, "Required field missing", key);
}
Json::Value writeApplication(const std::string &id, Json::Value fields,
                             bool remove) {
  ApplicationRepository repo;
  repo.beginWrite();
  auto result = writeInTransaction(repo, id, std::move(fields), remove);
  repo.commit();
  return result;
}
Json::Value writeInTransaction(ApplicationRepository &repo,
                               const std::string &id, Json::Value fields,
                               bool remove) {
  bool creating = id.empty();
  validate(fields, creating);
  if (!creating &&
      (fields["version"].type() == Json::realValue ||
       !fields["version"].isInt() || fields["version"].asInt() < 1))
    throw ApiError(400, "Expected a positive version", "version");
  Json::Value result;
  if (creating) {
    if (!fields.isMember("status"))
      fields["status"] = "saved";
    auto key = repo.save("", fields);
    repo.record(key, "");
    result = repo.get(key);
  } else {
    result = repo.get(id, true);
    if (result.isNull())
      throw ApiError(404, "Application not found");
    if (result["version"] != fields["version"])
      throw ApiError(409, "Application version has changed");
    if (remove)
      repo.erase(id);
    else {
      auto updated = result;
      fields.removeMember("version");
      for (const auto &key : fields.getMemberNames())
        updated[key] = fields[key];
      if (updated != result) {
        repo.save(id, updated);
        if (updated["status"] != result["status"])
          repo.record(id, result["status"].asString());
        result = repo.get(id);
      }
    }
  }
  return result;
}
} // namespace reject
