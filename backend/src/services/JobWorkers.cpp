#include "services/JobWorkers.h"
#include "repositories/JobRepository.h"
#include "services/ApplicationService.h"
#include "services/ClassificationService.h"
#include "services/GmailService.h"
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <mutex>
namespace reject {
namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
struct Attempt {
  std::stop_token stop;
  Clock::time_point deadline;
  bool expired() const {
    return stop.stop_requested() || Clock::now() >= deadline;
  }
};
thread_local Attempt *active = nullptr;
struct AttemptScope {
  explicit AttemptScope(Attempt &a) { active = &a; }
  ~AttemptScope() { active = nullptr; }
};
int progress(void *, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return active && active->expired();
}
int setting(const char *key, int fallback, int limit) {
  auto raw = std::getenv(key);
  if (!raw || !*raw)
    return fallback;
  std::string_view text(raw);
  int n{};
  auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), n);
  if (ec != std::errc{} || end != text.data() + text.size() || n < 1 ||
      n > limit)
    throw std::runtime_error("Invalid worker setting");
  return n;
}
void run(JobRepository &repo, const Json::Value &job, Attempt &a) {
  std::string summary = "Complete";
  bool more = false;
  std::string detail;
  try {
    AttemptScope scope(a);
    if (job["kind"] == "sync") {
      GmailService service(GmailConfig::environment());
      more = service.sync(job)["more"].asBool();
    } else {
      HttpLlmClient client;
      if (!job["total"].isNull()) {
        classifyNext(client, client.model, job["mailbox"].asString(),
                     job["message_id"].asString(), job);
        return; // Batch progress and job state were committed with the result.
      }
      auto result =
          classifyNext(client, client.model, job["mailbox"].asString(),
                       job["message_id"].asString(), {},
                       job["recover_filtered"].asInt() != 0);
      if (result["processed"].asBool())
        summary =
            result["kind"].asString() + " · " + result["decision"].asString();
    }
  } catch (const ApiError &e) {
    if (!a.expired() &&
        (e.status == 400 || e.status == 403 || e.status == 503)) {
      repo.finish(job, "failed",
                  "Check provider configuration or authorization", 0, false);
      return;
    }
    detail = "Provider or mailbox temporarily unavailable";
  } catch (const std::exception &) {
    detail = "Temporary processing failure";
  }
  if (detail.empty()) {
    repo.finish(job, more ? "queued" : "succeeded",
                more ? "Continuing sync" : summary, more ? 1 : 0, more);
    return;
  }
  if (a.stop.stop_requested()) {
    repo.finish(job, "queued", "Interrupted", 0, true);
    return;
  }
  if (a.expired())
    detail = "Attempt timed out";
  int attempts = job["attempts"].asInt();
  repo.finish(job, attempts >= 3 ? "failed" : "queued", detail, 1 << attempts,
              false);
}
void loop(std::stop_token stop, int timeout) {
  while (!stop.stop_requested()) {
    try {
      JobRepository repo;
      while (!stop.stop_requested()) {
        auto job = repo.claim(timeout);
        if (job.isNull()) {
          std::this_thread::sleep_for(250ms);
          continue;
        }
        Attempt a{stop, Clock::now() + std::chrono::seconds(timeout)};
        run(repo, job, a);
      }
    } catch (const std::exception &) {
      std::this_thread::sleep_for(500ms);
    }
  }
}
} // namespace
int remainingJobMillis() {
  if (!active)
    return 0;
  if (active->expired())
    throw ApiError(504, "Job interrupted");
  return std::max(
      1, static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(
                              active->deadline - Clock::now())
                              .count()));
}
void prepareJobRequest(CURL *handle, bool gmail) {
  if (!active)
    return;
  static std::mutex mutex;
  static Clock::time_point next[2];
  Clock::time_point start;
  {
    std::lock_guard guard(mutex);
    auto &slot = next[gmail ? 0 : 1];
    start = std::max(slot, Clock::now());
    slot = start + (gmail ? 250ms : 1000ms);
  }
  while (Clock::now() < start && !active->expired())
    std::this_thread::sleep_for(25ms);
  if (active->expired())
    throw ApiError(504, "Job interrupted");
  auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                       active->deadline - Clock::now())
                       .count();
  curl_easy_setopt(handle, CURLOPT_TIMEOUT_MS,
                   static_cast<long>(std::clamp<long long>(
                       remaining, 1, gmail ? 15000 : 60000)));
  curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
  curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, progress);
}
JobWorkers::JobWorkers() {
  int count = setting("JOB_WORKERS", 2, 8),
      timeout = setting("JOB_TIMEOUT_SECONDS", 120, 900);
  for (int i = 0; i < count; ++i)
    workers.emplace_back(loop, timeout);
}
JobWorkers::~JobWorkers() {
  for (auto &worker : workers)
    worker.request_stop();
}
} // namespace reject
