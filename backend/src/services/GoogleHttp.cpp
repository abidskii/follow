#include "services/JobWorkers.h"
#include "services/ApplicationService.h"
#include "services/GmailService.h"
#include <curl/curl.h>
#include <memory>

namespace reject {
namespace {
size_t append(char *data, size_t size, size_t count, void *context) noexcept {
  auto &body = *static_cast<std::string *>(context);
  auto length = size * count;
  if (length > 4 * 1024 * 1024 - body.size())
    return 0;
  try {
    body.append(data, length);
  } catch (...) {
    return 0;
  }
  return length;
}
} // namespace
GoogleReply requestGoogle(const std::string &url, const std::string &form,
                          const std::string &bearer) {
  static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
  if (init != CURLE_OK)
    throw ApiError(503, "Gmail client unavailable");
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(),
                                                             curl_easy_cleanup);
  if (!handle)
    throw ApiError(503, "Gmail client unavailable");
  auto h = handle.get();
  std::string body;
  curl_easy_setopt(h, CURLOPT_URL, url.c_str());
  curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https");
  curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L);
  curl_easy_setopt(h, CURLOPT_CONNECTTIMEOUT, 5L);
  curl_easy_setopt(h, CURLOPT_TIMEOUT, 15L);
  curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, append);
  curl_easy_setopt(h, CURLOPT_WRITEDATA, &body);
  if (!form.empty())
    curl_easy_setopt(h, CURLOPT_POSTFIELDS, form.c_str());
  if (!bearer.empty()) {
    curl_easy_setopt(h, CURLOPT_HTTPAUTH, CURLAUTH_BEARER);
    curl_easy_setopt(h, CURLOPT_XOAUTH2_BEARER, bearer.c_str());
  }
  prepareJobRequest(h, Provider::Gmail);
  if (curl_easy_perform(h) != CURLE_OK)
    throw ApiError(502, "Could not reach Gmail");
  long status{};
  curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &status);
  checkRateLimit(h, status, Provider::Gmail);
  Json::Value json;
  if (!body.empty()) {
    std::unique_ptr<Json::CharReader> reader(
        Json::CharReaderBuilder{}.newCharReader());
    if (!reader->parse(body.data(), body.data() + body.size(), &json, nullptr))
      throw ApiError(502, "Unexpected response from Google");
  }
  return {status, json};
}
} // namespace reject
