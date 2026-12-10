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
void prepareJobRequest(CURL *handle, bool gmail);
} // namespace reject
