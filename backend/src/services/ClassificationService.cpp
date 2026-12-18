#include "services/ClassificationService.h"
#include "repositories/ClassificationRepository.h"
#include "services/ApplicationService.h"
#include "services/ClassificationActivity.h"
#include "services/EmailFilter.h"
namespace reject {
Json::Value readClassifiedEmail(const std::string &id,
                                const GmailService *gmail) {
  auto mail = ClassificationRepository{}.email(id);
  try {
    if (gmail)
      gmail->fetchBody(mail);
    else
      GmailService(GmailConfig::environment()).fetchBody(mail);
  } catch (const ApiError &e) {
    if (e.status == 404)
      throw;
    // The saved preview remains usable if Gmail cannot provide a body.
    mail.removeMember("body");
  }
  mail.removeMember("mailbox");
  mail.removeMember("message_id");
  return mail;
}
Json::Value classifyNext(const LlmClient &client, const std::string &model,
                         const std::string &mailbox, const std::string &id,
                         const Json::Value &batch, const GmailService *gmail) {
  ClassificationRepository repo;
  repo.beginWrite();
  if (!repo.lock())
    throw ApiError(409, "Classification already in progress");
  auto mail = !batch.isNull() && batch["message_id"].isNull()
                  ? Json::Value{}
                  : repo.next(mailbox, id);
  // Older imports may already have previews. New pending imports are
  // references.
  if (!mail.isNull() && mail["thread_id"].asString().empty()) {
    const bool available =
        gmail ? gmail->fetchPreview(mail)
              : GmailService(GmailConfig::environment()).fetchPreview(mail);
    if (!available) {
      repo.discard(mail);
      mail = Json::Value{};
    }
  }
  Json::Value result, activity;
  result["processed"] = !mail.isNull();
  std::string reason;
  if (!mail.isNull())
    reason =
        filterReason(mail["mode"].asString(), mail["sender"].asString(),
                     mail["subject"].asString(), mail["snippet"].asString());
  if (!reason.empty()) {
    repo.discard(mail);
    result["kind"] = "filtered";
    result["decision"] = reason;
  } else if (!mail.isNull()) {
    Json::Value input;
    for (auto k : {"sender", "subject", "snippet"})
      input[k] = mail[k];
    Json::Value pending;
    pending["subject"] = mail["subject"];
    pending["sender"] = mail["sender"];
    ClassificationActivity::stage("Preparing request", pending);
    auto c = client.classify(input);
    ClassificationActivity::stage("Matching application");
    auto &response = activity["response"];
    response["kind"] = c.kind;
    response["confident"] = c.confident;
    std::string decision = "review", id;
    if (c.kind == "unrelated" || c.kind == "uncertain")
      decision = "ignored";
    else if (c.confident && !c.company.empty() && !c.title.empty()) {
      auto rows = repo.matches(c, mail["sender"].asString() + "\n" +
                                      mail["subject"].asString() + "\n" +
                                      mail["snippet"].asString());
      if (rows.size() == 1) {
        decision = "matched";
        id = rows[0]["id"].asString();
      }
    }
    if (decision == "ignored")
      repo.discard(mail);
    else {
      repo.save(mail, c, model, decision, id);
      result["subject"] = mail["subject"];
      activity["subject"] = mail["subject"];
      activity["messageId"] = mail["message_id"];
      response["company"] = c.company;
      response["title"] = c.title;
    }
    result["decision"] = decision;
    result["kind"] = c.kind;
    result["applicationId"] = id;
  }
  if (!batch.isNull()) {
    const auto &kind = result["kind"];
    repo.advanceBatch(batch, mail.isNull()         ? "skipped"
                             : kind == "filtered"  ? "filtered"
                             : kind == "unrelated" ? "unrelated"
                             : kind == "uncertain" ? "uncertain"
                                                   : "related");
  }
  repo.commit();
  ClassificationActivity::finish(mail.isNull()     ? "Unavailable"
                                 : !reason.empty() ? "Filtered locally"
                                 : result["decision"] == "ignored" ? "Discarded"
                                 : result["decision"] == "matched"
                                     ? "Linked"
                                     : "Needs review",
                                 activity);
  return result;
}
} // namespace reject
