#include "services/GmailService.h"
#include "repositories/GmailRepository.h"
#include "services/ClassificationActivity.h"
#include "services/ApplicationService.h"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <drogon/utils/Utilities.h>
#include <map>
#include <regex>
#include <sodium.h>
#include <sstream>

namespace reject {
namespace {
using std::string;
// Workers can classify many messages per connection. Never persist access
// tokens, and stop reusing them on rotation, disconnect or rejection.
struct PreviewToken {
  string sealedSecret, access;
  std::chrono::steady_clock::time_point expires;
};
thread_local PreviewToken previewToken;
constexpr auto scope = "https://www.googleapis.com/auth/gmail.readonly";
constexpr auto tokenUrl = "https://oauth2.googleapis.com/token";
const string gmail = "https://gmail.googleapis.com/gmail/v1/users/me/";
string env(const char *name) {
  auto p = std::getenv(name);
  return p ? p : "";
}
string escape(const string &value) {
  return drogon::utils::urlEncodeComponent(value);
}
string base64(const string &bytes) {
  constexpr int variant = sodium_base64_VARIANT_URLSAFE_NO_PADDING;
  string out(sodium_base64_encoded_len(bytes.size(), variant), '\0');
  sodium_bin2base64(out.data(), out.size(),
                    reinterpret_cast<const unsigned char *>(bytes.data()),
                    bytes.size(), variant);
  out.resize(std::strlen(out.c_str()));
  return out;
}
string randomBytes(size_t length) {
  string out(length, '\0');
  randombytes_buf(out.data(), length);
  return out;
}
unsigned char *bytes(string &s) {
  return reinterpret_cast<unsigned char *>(s.data());
}
const unsigned char *bytes(const string &s) {
  return reinterpret_cast<const unsigned char *>(s.data());
}
void success(const GoogleReply &r) {
  if (r.status < 200 || r.status >= 300)
    throw ApiError(502, "Google could not complete the request");
}
string required(const Json::Value &object, const char *key) {
  if (!object.isObject() || !object[key].isString() ||
      object[key].asString().empty())
    throw ApiError(502, "Incomplete response from Google");
  return object[key].asString();
}
void lock(GmailRepository &repo) {
  if (!repo.tryLock())
    throw ApiError(409, "Another Gmail operation is in progress");
}
string credentials(const GmailConfig &c) {
  return "client_id=" + escape(c.clientId) +
         "&client_secret=" + escape(c.clientSecret);
}
void checkScope(const Json::Value &body) {
  if (required(body, "scope") != scope)
    throw ApiError(403, "Grant only the Gmail read-only permission");
}
const Json::Value &array(const Json::Value &obj, const char *key) {
  if (!obj.isObject() || (obj.isMember(key) && !obj[key].isArray()))
    throw ApiError(502, "Invalid Gmail message list");
  return obj[key];
}
bool hasLabel(const Json::Value &message, const char *label) {
  const auto &labels = array(message, "labelIds");
  return std::find(labels.begin(), labels.end(), Json::Value(label)) !=
         labels.end();
}
bool inInbox(const Json::Value &message) {
  return hasLabel(message, "INBOX") && !hasLabel(message, "SPAM") &&
         !hasLabel(message, "TRASH");
}
} // namespace
GmailConfig GmailConfig::environment() {
  return {env("GMAIL_CLIENT_ID"), env("GMAIL_CLIENT_SECRET"),
          env("GMAIL_REDIRECT_URI"), env("GMAIL_TOKEN_KEY")};
}
GmailService::GmailService(GmailConfig c, GoogleRequest transport)
    : config(std::move(c)), request(std::move(transport)) {
  string key(crypto_secretbox_KEYBYTES, '\0');
  static const std::regex redirect(
      R"(^((https://[A-Za-z0-9.:-]+)|(http://(127\.0\.0\.1|localhost)(:[0-9]+)?))/api/v1/gmail/callback$)");
  if (sodium_init() < 0 || config.clientId.empty() ||
      config.clientSecret.empty() ||
      !std::regex_match(config.redirect, redirect) ||
      config.key.size() != 2 * key.size() ||
      sodium_hex2bin(bytes(key), key.size(), config.key.data(),
                     config.key.size(), nullptr, nullptr, nullptr) != 0)
    throw ApiError(503, "Gmail integration is not configured");
  config.key = std::move(key);
}
string GmailService::seal(const string &plain) const {
  string nonce = randomBytes(crypto_secretbox_NONCEBYTES);
  string cipher(plain.size() + crypto_secretbox_MACBYTES, '\0');
  crypto_secretbox_easy(bytes(cipher), bytes(plain), plain.size(), bytes(nonce),
                        bytes(config.key));
  return base64(nonce + cipher);
}
string GmailService::open(const string &encoded) const {
  string box(encoded.size(), '\0');
  size_t size{};
  constexpr auto overhead =
      crypto_secretbox_NONCEBYTES + crypto_secretbox_MACBYTES;
  if (sodium_base642bin(bytes(box), box.size(), encoded.data(), encoded.size(),
                        nullptr, &size, nullptr,
                        sodium_base64_VARIANT_URLSAFE_NO_PADDING) != 0 ||
      size <= overhead)
    throw ApiError(400, "Invalid Gmail authorization");
  string plain(size - overhead, '\0');
  if (crypto_secretbox_open_easy(bytes(plain),
                                 bytes(box) + crypto_secretbox_NONCEBYTES,
                                 size - crypto_secretbox_NONCEBYTES, bytes(box),
                                 bytes(config.key)) != 0)
    throw ApiError(400, "Invalid Gmail authorization");
  return plain;
}
GmailService::Authorization GmailService::authorize() const {
  string state = base64(randomBytes(32)), verifier = base64(randomBytes(32));
  string hash(crypto_hash_sha256_BYTES, '\0');
  crypto_hash_sha256(bytes(hash), bytes(verifier), verifier.size());
  return {"https://accounts.google.com/o/oauth2/v2/"
          "auth?response_type=code&access_type=offline&prompt=consent&scope=" +
              escape(scope) + "&client_id=" + escape(config.clientId) +
              "&redirect_uri=" + escape(config.redirect) + "&state=" + state +
              "&code_challenge_method=S256&code_challenge=" + base64(hash),
          seal("state " + state + " " + verifier + " " +
               std::to_string(std::time(nullptr) + 600))};
}
void GmailService::callback(const string &cookie, const string &state,
                            const string &code) const {
  if (cookie.size() > 1024 || state.size() != 43 || code.empty() ||
      code.size() > 4096)
    throw ApiError(400, "Invalid Gmail authorization");
  std::istringstream input(open(cookie));
  string kind, expected, verifier;
  long long expiry{};
  if (!(input >> kind >> expected >> verifier >> expiry) || kind != "state" ||
      expected != state || expiry <= std::time(nullptr))
    throw ApiError(400, "Invalid or expired Gmail authorization");
  GmailRepository repo;
  lock(repo);
  auto tokens =
      request(tokenUrl,
              credentials(config) + "&grant_type=authorization_code&code=" +
                  escape(code) + "&redirect_uri=" + escape(config.redirect) +
                  "&code_verifier=" + escape(verifier),
              "");
  success(tokens);
  checkScope(tokens.body);
  auto profile =
      request(gmail + "profile", "", required(tokens.body, "access_token"));
  success(profile);
  auto mailbox = required(profile.body, "emailAddress");
  auto old = repo.connectionInfo();
  if (!old.isNull() && old["mailbox"] != mailbox)
    throw ApiError(409, "Disconnect the existing Gmail mailbox first");
  repo.connect(mailbox,
               seal("token " + required(tokens.body, "refresh_token")));
}
void GmailService::disconnect() const {
  GmailRepository repo;
  lock(repo);
  auto info = repo.connectionInfo();
  if (!info["refresh_secret"].isNull()) {
    auto secret = open(info["refresh_secret"].asString());
    if (!secret.starts_with("token "))
      throw ApiError(500, "Invalid stored Gmail credential");
    auto r = request("https://oauth2.googleapis.com/revoke",
                     "token=" + escape(secret.substr(6)), "");
    if (!(r.status == 400 && r.body["error"] == "invalid_token"))
      success(r);
  }
  repo.disconnect();
  ClassificationActivity::clear();
}
string GmailService::accessToken(GmailRepository &repo,
                                 const Json::Value &info) const {
  if (info["refresh_secret"].isNull())
    throw ApiError(409, "Connect Gmail to synchronize");
  const auto sealed = info["refresh_secret"].asString();
  const auto now = std::chrono::steady_clock::now();
  if (previewToken.sealedSecret == sealed && now < previewToken.expires)
    return previewToken.access;
  auto secret = open(sealed);
  if (!secret.starts_with("token "))
    throw ApiError(500, "Invalid stored Gmail credential");
  auto tokens =
      request(tokenUrl,
              credentials(config) + "&grant_type=refresh_token&refresh_token=" +
                  escape(secret.substr(6)),
              "");
  if (tokens.status == 400 && tokens.body["error"] == "invalid_grant") {
    repo.invalidate();
    throw ApiError(409, "Gmail authorization expired. Reconnect Gmail");
  }
  success(tokens);
  if (tokens.body.isMember("scope"))
    checkScope(tokens.body);
  string access = required(tokens.body, "access_token"),
         mailbox = info["mailbox"].asString();
  if (tokens.body.isMember("refresh_token"))
    repo.connect(mailbox,
                 seal("token " + required(tokens.body, "refresh_token")));
  else if (tokens.body["expires_in"].isInt() &&
           tokens.body["expires_in"].asInt() > 60)
    previewToken = {
        sealed, access,
        now + std::chrono::seconds(
                  std::min(3600, tokens.body["expires_in"].asInt()) - 60)};
  return access;
}

namespace {
// Keep only one inline body, preferring plain text over an HTML alternative.
void inlineBody(const Json::Value &part, Json::Value &mail, int depth) {
  if (depth > 16 || !part.isObject() || mail["mimeType"] == "text/plain" ||
      !part.get("filename", "").asString().empty())
    return;
  const auto type = part.get("mimeType", "").asString();
  for (const auto &header : array(part, "headers")) {
    auto name = header.get("name", "").asString();
    std::ranges::transform(name, name.begin(),
                           [](unsigned char c) { return std::tolower(c); });
    if (name == "content-disposition") {
      auto value = header.get("value", "").asString();
      std::ranges::transform(value, value.begin(),
                             [](unsigned char c) { return std::tolower(c); });
      if (value.starts_with("attachment"))
        return;
    }
  }
  if (type.starts_with("multipart/")) {
    for (const auto &child : array(part, "parts"))
      inlineBody(child, mail, depth + 1);
  } else if (type == "text/plain" ||
             (type == "text/html" && !mail.isMember("body"))) {
    const auto &data = part["body"]["data"];
    if (data.isString() && !data.asString().empty()) {
      mail["body"] = data;
      mail["mimeType"] = type;
    }
  }
}
} // namespace

void GmailService::fetchBody(Json::Value &mail) const {
  GmailRepository repo;
  auto info = repo.connectionInfo();
  if (info["mailbox"] != mail["mailbox"])
    throw ApiError(404, "Classified email not found");
  const auto id = mail["message_id"].asString();
  auto msg = request(gmail + "messages/" + escape(id) +
                         "?format=full&fields=id,labelIds,payload",
                     "", accessToken(repo, info));
  if (msg.status == 401)
    previewToken = {};
  if (msg.status == 404)
    throw ApiError(404, "This message is no longer in the Inbox");
  success(msg);
  if (required(msg.body, "id") != id)
    throw ApiError(502, "Unexpected Gmail message");
  if (!inInbox(msg.body))
    throw ApiError(404, "This message is no longer in the Inbox");
  inlineBody(msg.body["payload"], mail, 0);
}

bool GmailService::fetchPreview(Json::Value &mail) const {
  GmailRepository repo;
  auto info = repo.connectionInfo();
  if (info["mailbox"] != mail["mailbox"])
    throw ApiError(409, "Mailbox changed");
  auto access = accessToken(repo, info);
  auto id = mail["message_id"].asString();
  auto msg = request(
      gmail + "messages/" + escape(id) +
          "?format=metadata&metadataHeaders=From&metadataHeaders=Subject"
          "&fields=id,labelIds,threadId,snippet,payload(headers)",
      "", access);
  if (msg.status == 401)
    previewToken = {};
  if (msg.status == 404)
    return false;
  success(msg);
  if (required(msg.body, "id") != id)
    throw ApiError(502, "Unexpected Gmail message");
  if (!inInbox(msg.body))
    return false;
  string sender, subject;
  for (const auto &header : array(msg.body["payload"], "headers")) {
    auto name = required(header, "name");
    std::ranges::transform(name, name.begin(),
                           [](unsigned char c) { return std::tolower(c); });
    if (name == "from")
      sender = header["value"].asString();
    if (name == "subject")
      subject = header["value"].asString();
  }
  mail["sender"] = sender;
  mail["subject"] = subject;
  mail["snippet"] = msg.body.get("snippet", "").asString();
  mail["thread_id"] = required(msg.body, "threadId");
  return true;
}
Json::Value GmailService::sync(const Json::Value &job) const {
  GmailRepository repo;
  lock(repo);
  auto info = repo.connectionInfo();
  if (!job.isNull() && info["mailbox"] != job["mailbox"])
    throw ApiError(409, "Mailbox changed");
  auto access = accessToken(repo, info);
  auto mailbox = info["mailbox"].asString();
  auto get = [&](const string &path) {
    auto reply = request(gmail + path, "", access);
    if (reply.status == 401)
      previewToken = {};
    return reply;
  };
  string history = info["history_id"].asString(),
         snapshot = info["snapshot_id"].asString(),
         page = info["page_token"].asString();
  if (history.empty() && snapshot.empty()) {
    auto profile = get("profile");
    success(profile);
    if (required(profile.body, "emailAddress") != mailbox)
      throw ApiError(409, "Gmail mailbox changed");
    snapshot = required(profile.body, "historyId");
  }
  const bool full = history.empty();
  // History must include removals from Inbox. Restrict it to IDs and labels
  // so changes elsewhere in the mailbox never return previews or headers.
  auto path =
      full ? "messages?maxResults=20&labelIds=INBOX&includeSpamTrash=false"
           : "history?maxResults=20&fields=nextPageToken,historyId,"
             "history(messagesAdded(message(id,labelIds)),messagesDeleted("
             "message(id)),"
             "labelsAdded(message(id),labelIds),labelsRemoved(message(id),"
             "labelIds))"
             "&startHistoryId=" +
                 escape(history);
  if (!page.empty())
    path += "&pageToken=" + escape(page);
  auto list = get(path);
  Json::Value result;
  if ((!full && list.status == 404) || (!page.empty() && list.status == 400)) {
    repo.checkpoint("", "", "");
    result["more"] = true;
    return result;
  }
  success(list);
  enum class Action { Import, Remove, CheckLabels };
  std::map<string, Action> changes;
  if (full) {
    for (const auto &msg : array(list.body, "messages"))
      changes[required(msg, "id")] = Action::Import;
  } else {
    for (const auto &event : array(list.body, "history")) {
      for (const auto &add : array(event, "messagesAdded")) {
        const auto &msg = add["message"];
        changes[required(msg, "id")] = !msg.isMember("labelIds")
                                           ? Action::CheckLabels
                                       : inInbox(msg) ? Action::Import
                                                      : Action::Remove;
      }
      for (auto key : {"labelsAdded", "labelsRemoved"}) {
        for (const auto &change : array(event, key)) {
          if (hasLabel(change, "INBOX") || hasLabel(change, "SPAM") ||
              hasLabel(change, "TRASH"))
            changes[required(change["message"], "id")] = Action::CheckLabels;
        }
      }
      for (const auto &removed : array(event, "messagesDeleted"))
        changes[required(removed["message"], "id")] = Action::Remove;
    }
  }
  repo.beginWrite();
  if (full && page.empty())
    repo.startScan();
  int known = 0, imported = 0;
  for (auto &[id, action] : changes) {
    if (action == Action::CheckLabels) {
      auto labels =
          get("messages/" + escape(id) + "?format=minimal&fields=id,labelIds");
      if (labels.status == 404) {
        action = Action::Remove;
      } else {
        success(labels);
        if (required(labels.body, "id") != id)
          throw ApiError(502, "Unexpected Gmail message");
        action = inInbox(labels.body) ? Action::Import : Action::Remove;
      }
    }
    if (action == Action::Remove) {
      repo.erase(mailbox, id);
      continue;
    }
    if (repo.known(mailbox, id, full)) {
      ++known;
      continue;
    }
    auto msg = get("messages/" + escape(id) +
                   "?format=metadata&fields=id,labelIds,internalDate");
    if (msg.status == 404)
      continue;
    success(msg);
    if (required(msg.body, "id") != id)
      throw ApiError(502, "Unexpected Gmail message");
    if (!inInbox(msg.body))
      continue;
    ++imported;
    repo.insert(mailbox, id, required(msg.body, "internalDate"));
  }
  auto next = list.body.get("nextPageToken", "").asString();
  if (next.empty()) {
    if (full)
      repo.finishScan();
    history = full ? snapshot : required(list.body, "historyId");
    snapshot.clear();
  }
  // Commit counters and the page cursor together, even across worker retries.
  if (!job.isNull() && !repo.recordProgress(job, known + imported, imported))
    throw ApiError(409, "Sync job was replaced");
  repo.checkpoint(history, snapshot, next);
  repo.commit();
  // Catch changes made during a full scan before declaring the mailbox current.
  result["more"] = !next.empty() || full;
  return result;
}
} // namespace reject
