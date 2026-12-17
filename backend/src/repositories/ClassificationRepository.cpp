#include "repositories/ClassificationRepository.h"
#include "services/ApplicationService.h"
namespace reject {
bool ClassificationRepository::lock() {
  return query("SELECT pg_try_advisory_xact_lock(723645984) AS ok")[0]["ok"] ==
         "t";
}
Json::Value ClassificationRepository::next(const std::string &mailbox,
                                           const std::string &id,
                                           bool recover) {
  auto rows =
      query(R"(SELECT m.mailbox,m.message_id,m.sender,m.subject,m.snippet,
    COALESCE((SELECT filter_mode FROM ai_settings),'balanced') AS mode
    FROM gmail_messages m LEFT JOIN email_classifications c USING(mailbox,message_id)
    LEFT JOIN filtered_emails f USING(mailbox,message_id)
    WHERE m.seen_in_scan AND c.message_id IS NULL AND (f.message_id IS NOT NULL)=$3::boolean
    AND ($1='' OR (m.mailbox=$1 AND m.message_id=$2))
    ORDER BY received_at DESC,m.message_id LIMIT 1 FOR KEY SHARE OF m)",
            {mailbox, id, recover ? "true" : "false"});
  return rows.empty() ? Json::Value{} : rows[0];
}
void ClassificationRepository::filter(const Json::Value &mail,
                                      const std::string &reason) {
  query("INSERT INTO filtered_emails(mailbox,message_id,reason) VALUES "
        "($1,$2,$3)",
        {mail["mailbox"].asString(), mail["message_id"].asString(), reason});
}
void ClassificationRepository::recovered(const Json::Value &mail) {
  query("DELETE FROM filtered_emails WHERE mailbox=$1 AND message_id=$2",
        {mail["mailbox"].asString(), mail["message_id"].asString()});
}
Json::Value ClassificationRepository::filtered(int page) {
  return query(
      R"(SELECT m.mailbox,m.message_id AS id,m.subject,m.sender,m.snippet,f.reason
    FROM filtered_emails f JOIN gmail_messages m USING(mailbox,message_id)
    WHERE m.seen_in_scan ORDER BY m.received_at DESC,m.message_id LIMIT 11 OFFSET $1)",
      {std::to_string((page - 1) * 10)});
}
Json::Value ClassificationRepository::matches(const Classification &c,
                                              const std::string &evidence) {
  return query("SELECT a.id::text FROM applications a JOIN companies c ON "
               "c.id=a.company_id WHERE lower(c.name)=lower(trim($1)) AND "
               "lower(a.job_title)=lower(trim($2)) AND "
               "strpos(lower($3),lower(c.name))>0 AND "
               "strpos(lower($3),lower(a.job_title))>0 ORDER BY a.id LIMIT 2",
               {c.company, c.title, evidence});
}
void ClassificationRepository::save(const Json::Value &mail,
                                    const Classification &c,
                                    const std::string &model,
                                    const std::string &decision,
                                    const std::string &id) {
  query("INSERT INTO "
        "email_classifications(mailbox,message_id,kind,company,title,model,"
        "decision,application_id) "
        "VALUES($1,$2,$3,$4,$5,$6,$7,nullif($8,'')::bigint)",
        {mail["mailbox"].asString(), mail["message_id"].asString(), c.kind,
         c.company, c.title, model, decision, id});
}
// The result and cursor commit together. An expired claim or cancellation
// rolls back both, even if the provider has already answered.
void ClassificationRepository::advanceBatch(const Json::Value &job,
                                            const std::string &category) {
  auto rows =
      query(R"(UPDATE background_jobs SET processed=processed+1,
      related=related+($3='related')::int, unrelated=unrelated+($3='unrelated')::int,
      uncertain=uncertain+($3='uncertain')::int, skipped=skipped+($3 IN ('skipped','filtered'))::int,
      filtered=filtered+($3='filtered')::int,
      state=CASE WHEN processed+1=total THEN 'succeeded' ELSE 'queued' END,
      attempts=0,lease_until=NULL,available_at=clock_timestamp(),detail=''
    WHERE id=$1 AND generation=$2 AND state='running' AND total IS NOT NULL
    RETURNING processed)",
            {job["id"].asString(), job["generation"].asString(), category});
  if (rows.empty())
    throw ApiError(409, "Batch no longer active");
  query(
      "DELETE FROM classification_batch_items WHERE job_id=$1 AND position=$2",
      {job["id"].asString(), rows[0]["processed"].asString()});
}
Json::Value ClassificationRepository::reviews() {
  return query(
      "SELECT c.mailbox,c.message_id AS "
      "id,m.subject,m.sender,m.snippet,c.kind,c.company,c.title FROM "
      "email_classifications c JOIN gmail_messages m USING(mailbox,message_id) "
      "WHERE m.seen_in_scan AND (c.decision='review' OR (c.decision='matched' "
      "AND c.application_id "
      "IS NULL)) ORDER BY m.received_at DESC,c.message_id LIMIT 50");
}
bool ClassificationRepository::resolve(const std::string &mailbox,
                                       const std::string &message,
                                       const std::string &id) {
  return !query("UPDATE email_classifications SET "
                "application_id=nullif($3,'')::bigint,decision=CASE WHEN $3='' "
                "THEN 'ignored' ELSE 'matched' END WHERE mailbox=$1 AND "
                "message_id=$2 AND (decision='review' OR (decision='matched' "
                "AND application_id IS NULL)) AND ($3='' OR EXISTS(SELECT FROM "
                "applications WHERE id=nullif($3,'')::bigint)) RETURNING 1",
                {mailbox, message, id})
              .empty();
}
} // namespace reject
