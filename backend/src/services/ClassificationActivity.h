#pragma once
#include <json/json.h>
#include <string>

namespace reject {
// One scope per queued classification attempt. Other uses of the model (e.g.
// settings tests and drafts) have no scope and cannot publish activity.
class ClassificationActivity {
  std::string jobId, generation;
  bool finished = false;

public:
  explicit ClassificationActivity(const Json::Value &job);
  ~ClassificationActivity();
  ClassificationActivity(const ClassificationActivity &) = delete;
  ClassificationActivity &operator=(const ClassificationActivity &) = delete;
  static void stage(const char *name, const Json::Value &fields = {});
  static void finish(const char *outcome, const Json::Value &fields = {});
  static void clear();
  static Json::Value snapshot(const Json::Value &job, bool reveal);
};
} // namespace reject
