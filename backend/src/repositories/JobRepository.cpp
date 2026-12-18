#include "repositories/JobRepository.h"
#include "services/ApplicationService.h"
namespace reject {
JobRepository::JobRepository() { query("SET statement_timeout TO 3000"); }
Json::Value JobRepository::enqueue(const std::string &kind, bool batch) {
  beginWrite();
  query("SELECT pg_advisory_xact_lock(723645985)");
  auto rows =
      query("SELECT id::text,state,total FROM background_jobs WHERE kind=$1 "
            "AND state IN ('running','queued')",
            {kind});
  if (!rows.empty() && rows[0]["total"].isNull() == batch)
    throw ApiError(409, "Another classification is already active");
  if (rows.empty() && batch) {
    query(R"(DELETE FROM classification_batch_items i USING background_jobs j
             WHERE i.job_id=j.id AND j.state IN ('failed','cancelled'))");
    rows = query(R"(WITH pending AS MATERIALIZED (
      SELECT m.mailbox,m.message_id,
             row_number() OVER (ORDER BY m.received_at DESC,m.message_id) AS position
      FROM gmail_messages m LEFT JOIN email_classifications c USING(mailbox,message_id)
      LEFT JOIN filtered_emails f USING(mailbox,message_id)
      WHERE m.seen_in_scan AND c.message_id IS NULL AND f.message_id IS NULL
    ), batch AS (
      INSERT INTO background_jobs(kind,mailbox,total)
      SELECT 'classify',mailbox,count(*) FROM pending GROUP BY mailbox
      RETURNING id,state,total
    ), items AS (
      INSERT INTO classification_batch_items(job_id,position,mailbox,message_id)
      SELECT b.id,p.position,p.mailbox,p.message_id FROM pending p CROSS JOIN batch b
    ) SELECT id::text,state,total FROM batch)");
  } else if (rows.empty()) {
    rows = query(R"(INSERT INTO background_jobs(kind,mailbox,message_id)
     SELECT $1,g.mailbox,m.message_id FROM gmail_connection g LEFT JOIN LATERAL
       (SELECT m.message_id FROM gmail_messages m LEFT JOIN email_classifications c USING(mailbox,message_id)
        LEFT JOIN filtered_emails f USING(mailbox,message_id)
        WHERE $1='classify' AND f.message_id IS NULL AND m.seen_in_scan AND m.mailbox=g.mailbox AND c.message_id IS NULL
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
void JobRepository::pauseForLimit(const Json::Value &job,
                                  const std::string &detail, int seconds) {
  query(R"(UPDATE background_jobs SET state='queued',paused=true,attempts=0,
      lease_until=NULL,detail=$3,available_at=now()+make_interval(secs=>$4::int)
      WHERE id=$1 AND generation=$2 AND kind='classify' AND state='running')",
        {job["id"].asString(), job["generation"].asString(), detail,
         std::to_string(seconds)});
}
Json::Value JobRepository::control(const std::string &id,
                                   const std::string &action) {
  auto rows = query(R"(UPDATE background_jobs SET
      paused=($2='pause'),
      detail=CASE WHEN $2 IN ('resume','cancel') THEN '' ELSE detail END,
      state=CASE WHEN $2='cancel' THEN 'cancelled' ELSE state END,
      lease_until=CASE WHEN $2='cancel' THEN NULL ELSE lease_until END,
      available_at=CASE WHEN $2='cancel' THEN now() ELSE available_at END
    WHERE id=$1 AND kind='classify' AND (total IS NOT NULL OR paused)
      AND state IN ('queued','running')
      AND ($2 <> 'resume' OR (paused AND available_at <= now()) OR detail NOT LIKE '%rate limit reached')
    RETURNING id::text,state,paused::int)",
                    {id, action});
  if (rows.empty())
    throw ApiError(409, "Classification is inactive or still rate limited");
  return rows[0];
}
Json::Value JobRepository::latest() {
  return query(
      R"(SELECT DISTINCT ON(kind) id::text AS id,kind,state,attempts,detail,
      processed,imported,total,related,unrelated,uncertain,skipped,filtered,paused::int,
      CASE WHEN paused AND detail LIKE '%rate limit reached'
        THEN greatest(0,ceil(extract(epoch FROM available_at-now())))::int
      END AS "retryAfter",
      floor(extract(epoch FROM (CASE WHEN state IN ('queued','running')
        THEN now() ELSE available_at END - queued_at)))::int AS "elapsedSeconds"
      FROM background_jobs ORDER BY kind,background_jobs.id DESC)");
}
Json::Value JobRepository::claim(int timeout) {
  query(
      "UPDATE background_jobs SET state='failed',detail='Retry limit "
      "reached',lease_until=NULL,available_at=now() WHERE state='running' AND "
      "lease_until<=now() AND attempts>=3");
  auto rows = query(R"(WITH ready AS (
   SELECT id FROM background_jobs WHERE (state='queued' AND NOT paused AND available_at<=now())
      OR (state='running' AND lease_until<=now() AND attempts<3 AND NOT paused)
   ORDER BY available_at,id LIMIT 1 FOR UPDATE SKIP LOCKED)
   UPDATE background_jobs j SET state='running',attempts=attempts+1,generation=generation+1,
     lease_until=now()+make_interval(secs=>$1::int),detail='' FROM ready WHERE j.id=ready.id
   RETURNING j.id::text,generation::text,kind,mailbox,attempts,total,processed,
     CASE WHEN total IS NULL THEN message_id ELSE
       (SELECT i.message_id FROM classification_batch_items i
        WHERE i.job_id=j.id AND i.position=j.processed+1 AND i.mailbox=j.mailbox)
     END AS message_id)",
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
         std::to_string(state == "queued" ? delay : 0),
         resetAttempts ? "true" : "false"});
}
} // namespace reject
