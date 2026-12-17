#include "repositories/ClassificationRepository.h"
#include "repositories/GmailRepository.h"
#include "repositories/JobRepository.h"
#include "services/ApplicationService.h"
#include "services/ClassificationService.h"
#include "services/GmailService.h"
#include "services/JobWorkers.h"
#include <chrono>
#include <deque>
#include <gtest/gtest.h>
#include <sodium.h>

namespace reject {
namespace {
using std::string;
const string scope = "https://www.googleapis.com/auth/gmail.readonly";
struct Call {
  string target;
  long status;
  Json::Value body;
};
Json::Value object(std::initializer_list<std::pair<string, string>> entries) {
  Json::Value result(Json::objectValue);
  for (const auto &[k, v] : entries)
    result[k] = v;
  return result;
}
Json::Value page(const string &id, const string &next = "") {
  Json::Value r;
  r["messages"].append(object({{"id", id}}));
  if (!next.empty())
    r["nextPageToken"] = next;
  return r;
}
Json::Value message(const string &id) {
  auto r = object({{"id", id},
                   {"threadId", "thread"},
                   {"internalDate", "120000"},
                   {"snippet", "Synthetic preview"}});
  r["labelIds"].append("INBOX");
  r["payload"]["headers"].append(
      object({{"name", "Subject"}, {"value", "Synthetic subject"}}));
  return r;
}
class GmailTest : public ::testing::Test {
protected:
  GmailConfig config{"example", "synthetic",
                     "http://localhost/api/v1/gmail/callback", string(64, 'a')};
  std::deque<Call> calls;
  string refresh;
  GmailService service{
      config,
      [this](const string &url, const string &form, const string &bearer) {
        if (calls.empty())
          throw std::runtime_error("Unexpected provider call");
        auto call = calls.front();
        calls.pop_front();
        EXPECT_NE(url.find(call.target), string::npos);
        if (url.ends_with("/token")) {
          EXPECT_TRUE(bearer.empty());
          if (form.find("grant_type=authorization_code") != string::npos)
            EXPECT_NE(form.find("&code_verifier="), string::npos);
          else
            EXPECT_NE(form.find("refresh_token=" + refresh), string::npos);
        } else if (url.ends_with("/revoke"))
          EXPECT_EQ(form, "token=" + refresh);
        else
          EXPECT_EQ(bearer, "synthetic-access");
        return GoogleReply{call.status, call.body};
      }};
  void SetUp() override {
    GmailRepository{}.disconnect();
    refresh = "fixture-" + std::to_string(randombytes_random());
  }
  void TearDown() override { EXPECT_TRUE(calls.empty()); }
  void call(string target, Json::Value body, long status = 200) {
    calls.push_back({target, status, body});
  }
  void token() {
    call("/token", object({{"access_token", "synthetic-access"}}));
  }
  void profile() {
    call("/profile", object({{"historyId", "100"},
                             {"emailAddress", "fixture@example.invalid"}}));
  }
  void connect() {
    auto auth = service.authorize();
    auto state = auth.url.substr(auth.url.find("&state=") + 7, 43);
    EXPECT_THROW(service.callback(auth.cookie, string(43, 'x'), "code"),
                 ApiError);
    EXPECT_THROW(service.callback(auth.cookie.substr(2), state, "code"),
                 ApiError);
    call("/token", object({{"access_token", "synthetic-access"},
                           {"refresh_token", refresh},
                           {"scope", scope}}));
    profile();
    service.callback(auth.cookie, state, "code");
    EXPECT_EQ(
        GmailRepository{}.connectionInfo()["refresh_secret"].asString().find(
            refresh),
        string::npos);
  }
};
TEST(ProviderPacing, GroqSpacesRequestsWithoutSendingData) {
  using namespace std::chrono;
  std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> handle(curl_easy_init(), curl_easy_cleanup);
  ASSERT_TRUE(handle);
  prepareJobRequest(handle.get(), Provider::Groq);
  auto first = steady_clock::now();
  prepareJobRequest(handle.get(), Provider::Groq);
  EXPECT_GE(steady_clock::now() - first, seconds(6));
}
TEST_F(GmailTest, PaginatedImportRetryAndIncrementalReplay) {
  connect();
  token();
  profile();
  call("messages?", page("one", "second"));
  call("messages/one?", message("one"));
  EXPECT_TRUE(service.sync()["more"].asBool());
  EXPECT_EQ(GmailRepository{}.connectionInfo()["page_token"], "second");
  token();
  call("pageToken=second", page("two"));
  call("messages/two?", {}, 503);
  EXPECT_THROW(service.sync(), ApiError);
  EXPECT_EQ(GmailRepository{}.connectionInfo()["page_token"], "second");
  token();
  call("pageToken=second", page("two"));
  call("messages/two?", message("two"));
  EXPECT_TRUE(service.sync()["more"].asBool());
  Json::Value history;
  for (auto id : {"one", "three", "three", "gone"}) {
    Json::Value item;
    item["message"]["id"] = id;
    item["message"]["labelIds"].append("INBOX");
    history["history"][0]["messagesAdded"].append(item);
  }
  history["historyId"] = "110";
  token();
  call("startHistoryId=100", history);
  call("messages/gone?", {}, 404);
  call("messages/three?", message("three"));
  EXPECT_FALSE(service.sync()["more"].asBool());
  EXPECT_EQ(GmailRepository{}.status()["messages"], 3);
  EXPECT_FALSE(GmailRepository{}.status().isMember("recent"));
  auto pending =
      ClassificationRepository{}.next("fixture@example.invalid", "one");
  for (auto k : {"sender", "subject", "thread_id", "snippet"})
    EXPECT_EQ(pending[k], "");
  Json::Value removed;
  removed["history"][0]["messagesDeleted"][0]["message"]["id"] = "two";
  removed["historyId"] = "120";
  token();
  call("startHistoryId=110", removed);
  EXPECT_FALSE(service.sync()["more"].asBool());
  EXPECT_EQ(GmailRepository{}.status()["messages"], 2);
  token();
  call("startHistoryId=120", {}, 404);
  EXPECT_TRUE(service.sync()["more"].asBool());
  token();
  profile();
  call("messages?", page("one"));
  EXPECT_TRUE(service.sync()["more"].asBool());
  EXPECT_EQ(GmailRepository{}.status()["messages"], 1);
  call("/revoke", {});
  service.disconnect();
  EXPECT_EQ(GmailRepository{}.status()["messages"], 0);
  EXPECT_TRUE(GmailRepository{}.connectionInfo().isNull());
}
TEST_F(GmailTest, OnlyJobPreviewsSurviveClassification) {
  struct Model : LlmClient {
    std::string kind = "unrelated";
    mutable int calls = 0;
    Classification classify(const Json::Value &input) const override {
      ++calls;
      EXPECT_EQ(input["snippet"], "Synthetic preview");
      return {kind, "", "", false};
    }
  } model;
  connect();
  const string mailbox = "fixture@example.invalid";
  for (auto id : {"a", "b", "c", "d"})
    GmailRepository{}.insert(mailbox, id, "120000");
  token();
  calls.back().body["expires_in"] = 3600;
  auto process = [&](string id, Json::Value msg) {
    call("messages/" + id + "?format=metadata", msg);
    return classifyNext(model, "fixture", mailbox, id, {}, &service);
  };
  EXPECT_FALSE(process("a", message("a")).isMember("subject"));
  model.kind = "uncertain";
  EXPECT_FALSE(process("b", message("b")).isMember("subject"));
  auto archived = message("c");
  archived["labelIds"].clear();
  EXPECT_FALSE(process("c", archived)["processed"].asBool());
  EXPECT_EQ(model.calls, 2);
  EXPECT_TRUE(ClassificationRepository{}.reviews().empty());
  EXPECT_TRUE(ClassificationRepository{}.classified(1).empty());
  model.kind = "interview";
  EXPECT_EQ(process("d", message("d"))["subject"], "Synthetic subject");
  auto rows = ClassificationRepository{}.classified(1);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_FALSE(rows[0].isMember("snippet"));
  EXPECT_THROW(readClassifiedEmail("a", &service), ApiError);
  auto full = message("d");
  auto &payload = full["payload"];
  payload["mimeType"] = "multipart/mixed";
  auto &parts = payload["parts"];
  parts[0]["mimeType"] = "text/plain";
  parts[0]["filename"] = "attachment.txt";
  parts[0]["body"]["data"] = "YXR0YWNobWVudA==";
  parts[1]["mimeType"] = "multipart/alternative";
  auto &options = parts[1]["parts"];
  options[0]["mimeType"] = "text/html";
  options[0]["body"]["data"] = "aHRtbA==";
  options[1]["mimeType"] = "text/plain";
  options[1]["body"]["data"] = "cGxhaW4=";
  call("messages/d?format=full", full);
  auto detail = readClassifiedEmail("d", &service);
  EXPECT_EQ(detail["body"], "cGxhaW4=");
  EXPECT_EQ(detail["mimeType"], "text/plain");
  EXPECT_FALSE(detail.isMember("mailbox"));
  options.resize(1);
  call("messages/d?format=full", full);
  EXPECT_EQ(readClassifiedEmail("d", &service)["mimeType"], "text/html");
  full["labelIds"].append("TRASH");
  call("messages/d?format=full", full);
  EXPECT_THROW(readClassifiedEmail("d", &service), ApiError);
  call("messages/d?format=full", {}, 503);
  EXPECT_FALSE(readClassifiedEmail("d", &service).isMember("body"));
  EXPECT_EQ(ClassificationRepository{}.reviews()[0]["snippet"], "Synthetic preview");
  EXPECT_TRUE(ClassificationRepository{}.next("", "").isNull());
}
TEST_F(GmailTest, SyncProgressCommitsWithEachPage) {
  connect();
  JobRepository jobs;
  jobs.enqueue("sync");
  auto first = jobs.claim(120);
  token();
  profile();
  call("labelIds=INBOX", page("one", "second"));
  call("messages/one?", message("one"));
  EXPECT_TRUE(service.sync(first)["more"].asBool());
  jobs.finish(first, "queued", "Continuing sync", 0, true);
  auto second = jobs.claim(120);
  EXPECT_EQ(jobs.latest()[0]["processed"], 1);
  EXPECT_EQ(jobs.latest()[0]["imported"], 1);
  // A stale worker must not advance the cursor or either counter.
  token();
  call("pageToken=second", page("two"));
  call("messages/two?", message("two"));
  EXPECT_THROW(service.sync(first), ApiError);
  EXPECT_EQ(GmailRepository{}.connectionInfo()["page_token"], "second");
  EXPECT_EQ(jobs.latest()[0]["processed"], 1);
  token();
  call("pageToken=second", page("two"));
  call("messages/two?", message("two"));
  EXPECT_TRUE(service.sync(second)["more"].asBool());
  jobs.finish(second, "queued", "Continuing sync", 0, true);
  auto last = jobs.claim(120);
  Json::Value history;
  history["historyId"] = "101";
  history["history"][0]["messagesAdded"][0]["message"] = message("one");
  token();
  call("startHistoryId=100", history);
  EXPECT_FALSE(service.sync(last)["more"].asBool());
  jobs.finish(last, "succeeded", "Complete", 0, false);
  auto result = jobs.latest()[0];
  EXPECT_EQ(result["processed"], 3);
  EXPECT_EQ(result["imported"], 2);
  EXPECT_TRUE(result["elapsedSeconds"].isInt());
}
TEST_F(GmailTest, InboxOnlyRescanAndLabelChanges) {
  connect();
  GmailRepository repo;
  const string mailbox = "fixture@example.invalid";
  for (auto id : {"archived", "kept"})
    repo.insert(mailbox, id, "120000");
  token();
  profile();
  call("labelIds=INBOX&includeSpamTrash=false", page("kept", "next"));
  EXPECT_TRUE(service.sync()["more"].asBool());
  EXPECT_EQ(repo.status()["messages"], 1);
  EXPECT_TRUE(repo.known(mailbox, "kept", false));
  EXPECT_TRUE(ClassificationRepository{}.next(mailbox, "archived").isNull());
  EXPECT_FALSE(ClassificationRepository{}.next(mailbox, "kept").isNull());
  token();
  call("pageToken=next", page("moved"));
  auto moved = message("moved");
  moved["labelIds"].append("TRASH");
  call("messages/moved?format=metadata", moved);
  EXPECT_TRUE(service.sync()["more"].asBool());
  EXPECT_FALSE(repo.known(mailbox, "archived", false));
  EXPECT_FALSE(repo.known(mailbox, "moved", false));

  Json::Value history;
  history["historyId"] = "101";
  auto &event = history["history"][0];
  for (auto label : {"SPAM", "TRASH", "SENT"}) {
    Json::Value add;
    add["message"]["id"] = label;
    add["message"]["labelIds"].append(label);
    event["messagesAdded"].append(add);
  }
  event["messagesAdded"][3]["message"]["id"] = "unknown";
  event["labelsRemoved"][0]["message"]["id"] = "kept";
  event["labelsRemoved"][0]["labelIds"].append("INBOX");
  event["labelsAdded"][0]["message"]["id"] = "restored";
  event["labelsAdded"][0]["labelIds"].append("INBOX");
  token();
  call("labelsRemoved", history);
  call("messages/kept?format=minimal", object({{"id", "kept"}}));
  call("messages/restored?format=minimal", message("restored"));
  call("messages/restored?format=metadata", message("restored"));
  auto spam = object({{"id", "unknown"}});
  spam["labelIds"].append("SPAM");
  call("messages/unknown?format=minimal", spam);
  EXPECT_FALSE(service.sync()["more"].asBool());
  EXPECT_EQ(repo.status()["messages"], 1);
  EXPECT_TRUE(repo.known(mailbox, "restored", false));
}
TEST_F(GmailTest, RevokedAuthorizationRequiresReconnect) {
  connect();
  call("/token", object({{"error", "invalid_grant"}}), 400);
  EXPECT_THROW(service.sync(), ApiError);
  EXPECT_TRUE(GmailRepository{}.connectionInfo()["refresh_secret"].isNull());
  EXPECT_THROW(service.sync(), ApiError);
  connect();
  EXPECT_TRUE(GmailRepository{}.status()["connected"].asBool());
  GmailRepository other;
  EXPECT_TRUE(other.tryLock());
  EXPECT_THROW(service.sync(), ApiError);
}
TEST_F(GmailTest, RefusesExcessivePermission) {
  auto auth = service.authorize();
  auto state = auth.url.substr(auth.url.find("&state=") + 7, 43);
  call("/token", object({{"scope", "https://mail.google.com/"}}));
  EXPECT_THROW(service.callback(auth.cookie, state, "code"), ApiError);
  EXPECT_TRUE(GmailRepository{}.connectionInfo().isNull());
}
} // namespace
} // namespace reject
