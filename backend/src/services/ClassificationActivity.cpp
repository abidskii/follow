#include "services/ClassificationActivity.h"
#include <chrono>
#include <deque>
#include <mutex>

namespace reject {
namespace {
using namespace std::chrono;
using Json::Value;
thread_local ClassificationActivity *attempt = nullptr;
std::mutex guard;
std::string latestId;
struct Entry {
  Value data;
  steady_clock::time_point start = steady_clock::now();
};
std::deque<Entry> entries;
int elapsed(const Entry &entry) {
  return static_cast<int>(
      duration_cast<milliseconds>(steady_clock::now() - entry.start).count());
}
} // namespace

ClassificationActivity::ClassificationActivity(const Value &job)
    : jobId(job["id"].asString()), generation(job["generation"].asString()) {
  std::lock_guard lock(guard);
  if (latestId != jobId) {
    entries.clear();
    latestId = jobId;
  }
  // A reclaimed lease supersedes any stale in-flight preview.
  if (!entries.empty() && !entries.front().data.isMember("outcome"))
    entries.pop_front();
  entries.emplace_front();
  if (entries.size() > 10)
    entries.pop_back();
  auto &data = entries.front().data;
  data["generation"] = generation;
  data["position"] = job["processed"].asInt() + 1;
  data["attempt"] = job["attempts"];
  data["stage"] = "Preparing";
  attempt = this;
}

ClassificationActivity::~ClassificationActivity() {
  if (!finished)
    finish("Interrupted");
  attempt = nullptr;
}

void ClassificationActivity::stage(const char *name, const Value &fields) {
  if (!attempt || attempt->finished)
    return;
  std::lock_guard lock(guard);
  if (latestId != attempt->jobId ||
      entries.front().data["generation"] != attempt->generation)
    return;
  auto &data = entries.front().data;
  data["stage"] = name;
  for (const auto &key : fields.getMemberNames())
    data[key] = fields[key];
}

void ClassificationActivity::finish(const char *outcome, const Value &fields) {
  if (!attempt || attempt->finished)
    return;
  attempt->finished = true;
  std::lock_guard lock(guard);
  if (latestId != attempt->jobId ||
      entries.front().data["generation"] != attempt->generation)
    return;
  auto &entry = entries.front();
  auto &data = entry.data;
  data.removeMember("sender");
  data.removeMember("subject");
  data["outcome"] = outcome;
  data["elapsedMs"] = elapsed(entry);
  for (const auto &key : fields.getMemberNames())
    data[key] = fields[key];
}

void ClassificationActivity::clear() {
  std::lock_guard lock(guard);
  latestId.clear();
  entries.clear();
}

Value ClassificationActivity::snapshot(const Value &job, bool reveal) {
  Value result(Json::arrayValue);
  std::lock_guard lock(guard);
  if (job["id"] != latestId)
    return result;
  for (const auto &entry : entries) {
    auto data = entry.data;
    if (!data.isMember("outcome")) {
      if (job["state"] != "running")
        continue;
      data["elapsedMs"] = elapsed(entry);
      if (!reveal) {
        data.removeMember("sender");
        data.removeMember("subject");
      }
    }
    result.append(std::move(data));
  }
  return result;
}
} // namespace reject
