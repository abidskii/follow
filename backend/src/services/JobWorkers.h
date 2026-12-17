#pragma once
#include <curl/curl.h>
#include <thread>
#include <vector>
namespace reject {
class JobWorkers {
  std::vector<std::jthread> workers;

public:
  JobWorkers();
  ~JobWorkers();
};
// Applies the current background attempt's deadline, cancellation and provider
// spacing.
int remainingJobMillis();
enum class Provider { Gmail, Groq, Model };
void prepareJobRequest(CURL *handle, Provider provider);
void checkRateLimit(CURL *handle, long status, Provider provider);
} // namespace reject
