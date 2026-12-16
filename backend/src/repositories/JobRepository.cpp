#include "repositories/JobRepository.h"
#include "services/ApplicationService.h"
namespace reject {
JobRepository::JobRepository() { query("SET statement_timeout TO 3000"); }
Json::Value JobRepository::enqueue(const std::string &kind) {
  beginWrite();
  query("SELECT pg_advisory_xact_lock(723645985)");
  auto rows = query("SELECT id::text,state FROM background_jobs WHERE kind=$1 "
                    "AND state IN ('running','queued')",
                    {kind});
  if (rows.empty()) {
    rows = query(R"(INSERT INTO background_jobs(kind,mailbox,message_id)
     SELECT $1,g.mailbox,m.message_id FROM gmail_connection g LEFT JOIN LATERAL
       (SELECT m.message_id FROM gmail_messages m LEFT JOIN email_classifications c USING(mailbox,message_id)
        WHERE $1='classify' AND m.seen_in_scan AND m.mailbox=g.mailbox AND c.message_id IS NULL
        ORDER BY received_at DESC,m.message_id LIMIT 1) m ON true
     WHERE ($1='sync' AND refresh_secret IS NOT NULL) OR m.message_id IS NOT NULL
     RETURNING id::text,state)",
                 {kind});
  }
  if (rows.empty())
    throw ApiError(409, kind == "sync" ? "Connect Gmail first"
                                       : "No unclassified email available");
  commit();
  return rows[0];
}
Json::Value JobRepository::latest() {
  return query(R"(SELECT DISTINCT ON(kind) id::text AS id,kind,state,attempts,detail,
      processed,imported,
      floor(extract(epoch FROM (CASE WHEN state IN ('queued','running')
        THEN now() ELSE available_at END - queued_at)))::int AS "elapsedSeconds"
      FROM background_jobs ORDER BY kind,background_jobs.id DESC)");
}
Json::Value JobRepository::claim(int timeout) {
  query("UPDATE background_jobs SET state='failed',detail='Retry limit "
        "reached',lease_until=NULL,available_at=now() WHERE state='running' AND "
        "lease_until<=now() AND attempts>=3");
  auto rows = query(R"(WITH ready AS (
   SELECT id FROM background_jobs WHERE (state='queued' AND available_at<=now())
      OR (state='running' AND lease_until<=now() AND attempts<3)
   ORDER BY available_at,id LIMIT 1 FOR UPDATE SKIP LOCKED)
   UPDATE background_jobs j SET state='running',attempts=attempts+1,generation=generation+1,
     lease_until=now()+make_interval(secs=>$1::int),detail='' FROM ready WHERE j.id=ready.id
   RETURNING j.id::text,generation::text,kind,mailbox,message_id,attempts)",
                    {std::to_string(timeout + 5)});
  return rows.empty() ? Json::Value{} : rows[0];
}
void JobRepository::finish(const Json::Value &job, const std::string &state,
                           const std::string &detail, int delay,
                           bool resetAttempts) {
  query("UPDATE background_jobs SET "
        "state=$3,detail=$4,available_at=now()+make_interval(secs=>$5::int),"
        "attempts=CASE WHEN $6::boolean THEN 0 ELSE attempts "
        "END,lease_until=NULL "
        "WHERE id=$1 AND generation=$2 AND state='running'",
        {job["id"].asString(), job["generation"].asString(), state, detail,
         std::to_string(state == "queued" ? delay : 0), resetAttempts ? "true" : "false"});
}
} // namespace reject
