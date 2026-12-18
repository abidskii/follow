#include "services/AiSettings.h"
#include "repositories/AiSettingsRepository.h"
#include "services/ApplicationService.h"
#include "services/LlmClient.h"
#include <algorithm>
#include <cstdlib>
#include <map>
#include <sodium.h>

namespace reject {
namespace {
using std::string;
using Value = Json::Value;
const std::map<string, string> cloud{
    {"groq", "https://api.groq.com/openai/v1/chat/completions"},
    {"openai", "https://api.openai.com/v1/chat/completions"},
    {"gemini", "https://generativelanguage.googleapis.com/v1beta/openai/chat/"
               "completions"},
    {"openrouter", "https://openrouter.ai/api/v1/chat/completions"}};
string env(const char *name) {
  auto value = std::getenv(name);
  return value ? value : "";
}
unsigned char *bytes(string &s) {
  return reinterpret_cast<unsigned char *>(s.data());
}
const unsigned char *bytes(const string &s) {
  return reinterpret_cast<const unsigned char *>(s.data());
}

string storageKey(const string &provider) {
  auto hex = env("LLM_SETTINGS_KEY");
  if (hex.empty())
    hex = env("GMAIL_TOKEN_KEY");
  string root(crypto_generichash_KEYBYTES, 0);
  if (sodium_init() < 0 || hex.size() != 2 * root.size() ||
      sodium_hex2bin(bytes(root), root.size(), hex.data(), hex.size(), nullptr,
                     nullptr, nullptr) != 0)
    throw ApiError(503, "Set LLM_SETTINGS_KEY or GMAIL_TOKEN_KEY on the server "
                        "before saving API keys");
  // Separate both from Gmail tokens and from credentials for other providers.
  string key(crypto_secretbox_KEYBYTES, 0);
  const auto domain = "follow:ai:v1:" + provider;
  crypto_generichash(bytes(key), key.size(), bytes(domain), domain.size(),
                     bytes(root), root.size());
  sodium_memzero(root.data(), root.size());
  return key;
}
constexpr auto nonce = crypto_secretbox_NONCEBYTES;
constexpr auto overhead = nonce + crypto_secretbox_MACBYTES;
string seal(const string &provider, const string &secret) {
  auto key = storageKey(provider);
  string box(secret.size() + overhead, 0);
  randombytes_buf(box.data(), nonce);
  crypto_secretbox_easy(bytes(box) + nonce, bytes(secret), secret.size(),
                        bytes(box), bytes(key));
  string hex(2 * box.size() + 1, 0);
  sodium_bin2hex(hex.data(), hex.size(), bytes(box), box.size());
  hex.pop_back();
  return hex;
}
string unlock(const Value &row) {
  auto key = storageKey(row["provider"].asString());
  auto hex = row["sealed_key"].asString();
  if (hex.size() <= 2 * overhead || hex.size() > 2 * (overhead + 4096) ||
      hex.size() % 2)
    throw ApiError(503, "Replace the saved API key");
  string box(hex.size() / 2, 0), secret(box.size() - overhead, 0);
  if (sodium_hex2bin(bytes(box), box.size(), hex.data(), hex.size(), nullptr,
                     nullptr, nullptr) != 0 ||
      crypto_secretbox_open_easy(bytes(secret), bytes(box) + nonce,
                                 box.size() - nonce, bytes(box),
                                 bytes(key)) != 0)
    throw ApiError(503, "Cannot unlock the saved API key. Check the server key "
                        "or replace the API key");
  return secret;
}
AiConfig config(const string &provider, const string &model,
                const string &secret) {
  if (provider == "server")
    return {env("LLM_PROTOCOL"), env("LLM_ENDPOINT"), model,
            env("LLM_API_KEY")};
  if (provider == "ollama") {
    auto endpoint = env("LLM_OLLAMA_ENDPOINT");
    return {"ollama",
            endpoint.empty() ? "http://127.0.0.1:11434/api/chat" : endpoint,
            model,
            {},
            provider};
  }
  return {"chat", cloud.at(provider), model, secret, provider};
}
Value describe(const Value &row) {
  Value result;
  result["filterMode"] =
      row.isNull() ? "balanced" : row["filter_mode"].asString();
  result["saved"] = !row.isNull();
  result["serverAvailable"] = !env("LLM_ENDPOINT").empty();
  result["provider"] =
      row.isNull() ? (result["serverAvailable"].asBool() ? "server" : "ollama")
                   : row["provider"].asString();
  result["model"] = row.isNull() ? env("LLM_MODEL") : row["model"].asString();
  result["hasKey"] = !row.isNull() && !row["sealed_key"].asString().empty();
  return result;
}
AiConfig candidate(const Value &input, const Value &row) {
  if (input.isMember("filterMode") && input["filterMode"] != "balanced" &&
      input["filterMode"] != "strict" && input["filterMode"] != "off")
    throw ApiError(400, "Invalid email filter mode");
  if (input.size() != (input.isMember("filterMode") ? 4u : 3u) ||
      !input["provider"].isString() || !input["model"].isString() ||
      !input["apiKey"].isString())
    throw ApiError(400, "Expected provider, model and API key fields");
  auto provider = input["provider"].asString(),
       model = input["model"].asString(), secret = input["apiKey"].asString();
  if (model.empty() || model.size() > 200 ||
      model.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUV"
                              "WXYZ0123456789-_.:/@+") != string::npos)
    throw ApiError(400, "Enter a valid model ID");
  if (provider == "server" && env("LLM_ENDPOINT").empty())
    throw ApiError(400, "Configure LLM_ENDPOINT on the server first");
  if (cloud.contains(provider)) {
    if (secret.empty() && row["provider"] == provider)
      secret = unlock(row);
    if (secret.empty() || secret.size() > 4096 ||
        std::any_of(secret.begin(), secret.end(),
                    [](unsigned char c) { return c < 33 || c > 126; }))
      throw ApiError(400, "Enter an API key for this provider");
  } else if ((provider != "server" && provider != "ollama") ||
             !secret.empty()) {
    throw ApiError(400, "Invalid provider or unexpected API key");
  }
  return config(provider, model, secret);
}
} // namespace
AiConfig activeAiConfig() {
  auto row = AiSettingsRepository{}.current();
  if (row.isNull())
    return config("server", env("LLM_MODEL"), {});
  auto provider = row["provider"].asString();
  return config(provider, row["model"].asString(),
                cloud.contains(provider) ? unlock(row) : string{});
}
Value aiSettings() { return describe(AiSettingsRepository{}.current()); }
Value changeAiSettings(const Value &input, bool reset) {
  AiSettingsRepository repo;
  repo.beginWrite();
  if (!repo.lockForChange())
    throw ApiError(
        409, "Finish or cancel classification before changing AI settings");
  if (reset)
    repo.reset();
  else {
    auto row = repo.current();
    auto settings = candidate(input, row);
    HttpLlmClient validated(std::move(settings));
    auto provider = input["provider"].asString();
    repo.save(provider, validated.model,
              cloud.contains(provider) ? seal(provider, validated.key)
                                       : string{},
              input.get("filterMode", describe(row)["filterMode"]).asString());
  }
  auto result = describe(repo.current());
  repo.commit();
  return result;
}
void testAiSettings(const Value &input) {
  HttpLlmClient client(candidate(input, AiSettingsRepository{}.current()));
  Value sample;
  sample["sender"] = "fixture@example.invalid";
  sample["subject"] = "Test message";
  sample["snippet"] = "The library opens at noon.";
  client.classify(sample);
}
} // namespace reject
