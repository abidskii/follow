#include "repositories/GmailRepository.h"
namespace reject {
bool GmailRepository::tryLock() {
  // Session-scoped so the lock covers provider calls and is released even on
  // failure.
  return query(
             "SELECT pg_try_advisory_lock(723645983) AS locked")[0]["locked"] ==
         "t";
}
Json::Value GmailRepository::connectionInfo() {
  auto rows = query("SELECT mailbox, refresh_secret, history_id, snapshot_id, "
                    "page_token FROM gmail_connection");
  return rows.empty() ? Json::Value{} : rows[0];
}
Json::Value GmailRepository::status() {
  auto rows = query("SELECT mailbox, refresh_secret IS NOT NULL AS connected,"
                    "(SELECT count(*) FROM gmail_messages WHERE seen_in_scan) AS messages FROM "
                    "gmail_connection");
  Json::Value status;
  status["connected"] = !rows.empty() && rows[0]["connected"] == "t";
  status["mailbox"] = rows.empty() ? Json::Value{} : rows[0]["mailbox"];
  status["messages"] = Json::Int64(
      rows.empty() ? 0 : std::stoll(rows[0]["messages"].asString()));
  status["recent"] = query(R"(SELECT message_id AS id, sender, subject, snippet,
    to_char(received_at AT TIME ZONE 'UTC','YYYY-MM-DD"T"HH24:MI:SS"Z"') AS "receivedAt"
    FROM gmail_messages WHERE seen_in_scan ORDER BY received_at DESC, message_id DESC LIMIT 10)");
  return status;
}
void GmailRepository::connect(const std::string &mailbox,
                              const std::string &secret) {
  query("INSERT INTO gmail_connection(mailbox, refresh_secret) VALUES ($1,$2) "
        "ON CONFLICT (singleton) DO UPDATE SET "
        "refresh_secret=excluded.refresh_secret "
        "WHERE gmail_connection.mailbox=excluded.mailbox",
        {mailbox, secret});
}
void GmailRepository::invalidate() {
  query("UPDATE gmail_connection SET refresh_secret=NULL");
}
void GmailRepository::disconnect() { query("DELETE FROM gmail_connection"); }
void GmailRepository::checkpoint(const std::string &history,
                                 const std::string &snapshot,
                                 const std::string &page) {
  query("UPDATE gmail_connection SET history_id=$1, snapshot_id=$2, "
        "page_token=$3",
        {history, snapshot, page});
}
bool GmailRepository::recordProgress(const Json::Value &job, int processed,
                                     int imported) {
  return !query(R"(UPDATE background_jobs SET processed=processed+$3,
                   imported=imported+$4 WHERE id=$1 AND generation=$2
                   AND kind='sync' AND state='running' RETURNING id)",
                {job["id"].asString(), job["generation"].asString(),
                 std::to_string(processed), std::to_string(imported)}).empty();
}
void GmailRepository::startScan() {
  query("UPDATE gmail_messages SET seen_in_scan=false WHERE seen_in_scan");
}
void GmailRepository::finishScan() {
  query("DELETE FROM gmail_messages WHERE NOT seen_in_scan");
}
void GmailRepository::erase(const std::string &mailbox, const std::string &id) {
  query("DELETE FROM gmail_messages WHERE mailbox=$1 AND message_id=$2",
        {mailbox, id});
}
bool GmailRepository::known(const std::string &mailbox, const std::string &id,
                            bool markSeen) {
  if (markSeen)
    return !query("UPDATE gmail_messages SET seen_in_scan=true WHERE "
                  "mailbox=$1 AND message_id=$2 RETURNING 1",
                  {mailbox, id})
                .empty();
  return !query(
              "SELECT 1 FROM gmail_messages WHERE mailbox=$1 AND message_id=$2",
              {mailbox, id})
              .empty();
}
void GmailRepository::insert(const std::string &mailbox, const std::string &id,
                             const std::string &thread,
                             const std::string &millis,
                             const std::string &sender,
                             const std::string &subject,
                             const std::string &snippet) {
  query("INSERT INTO "
        "gmail_messages(mailbox,message_id,thread_id,received_at,sender,"
        "subject,snippet) "
        "VALUES ($1,$2,$3,to_timestamp($4::bigint / 1000.0),$5,$6,$7) ON "
        "CONFLICT DO NOTHING",
        {mailbox, id, thread, millis, sender, subject, snippet});
}
} // namespace reject
