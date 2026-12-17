#include "services/ClassificationService.h"
#include "repositories/ClassificationRepository.h"
#include "services/ApplicationService.h"
#include "services/EmailFilter.h"
namespace reject {
Json::Value classifyNext(const LlmClient &client, const std::string &model,
                         const std::string &mailbox, const std::string &id,
                         const Json::Value &batch, bool recover) {
  ClassificationRepository repo;
  repo.beginWrite();
  if (!repo.lock())
    throw ApiError(409, "Classification already in progress");
  auto mail = !batch.isNull() && batch["message_id"].isNull()
                  ? Json::Value{}
                  : repo.next(mailbox, id, recover);
  Json::Value result;
  result["processed"] = !mail.isNull();
  std::string reason;
  if (!mail.isNull() && !recover)
    reason =
        filterReason(mail["mode"].asString(), mail["sender"].asString(),
                     mail["subject"].asString(), mail["snippet"].asString());
  if (!reason.empty()) {
    repo.filter(mail, reason);
    result["kind"] = "filtered";
    result["decision"] = reason;
  } else if (!mail.isNull()) {
    Json::Value input;
    for (auto k : {"sender", "subject", "snippet"})
      input[k] = mail[k];
    auto c = client.classify(input);
    std::string decision = "review", id;
    if (c.confident && c.kind == "unrelated")
      decision = "ignored";
    else if (c.confident && c.kind != "uncertain" && !c.company.empty() &&
             !c.title.empty()) {
      auto rows = repo.matches(c, mail["sender"].asString() + "\n" +
                                      mail["subject"].asString() + "\n" +
                                      mail["snippet"].asString());
      if (rows.size() == 1) {
        decision = "matched";
        id = rows[0]["id"].asString();
      }
    }
    repo.save(mail, c, model, decision, id);
    if (recover)
      repo.recovered(mail);
    result["decision"] = decision;
    result["kind"] = c.kind;
    result["subject"] = mail["subject"];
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
  return result;
}
} // namespace reject
