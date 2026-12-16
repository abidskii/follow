#include "repositories/AgentRepository.h"
namespace reject {
bool AgentRepository::acquire() {
  // The session lock spans the committed reservation and browser exchange.
  return query("SELECT pg_try_advisory_lock(723645986) AS held")[0]["held"] ==
         "t";
}
bool AgentRepository::exists(const std::string &url) {
  return !query(R"(SELECT 1 FROM applications WHERE job_url=$1
           UNION ALL SELECT 1 FROM agent_journal WHERE job_url=$1
           AND state IN ('submitted','uncertain') LIMIT 1)",
                {url})
              .empty();
}
std::string AgentRepository::recordEvent(const Json::Value &row,
                                         const std::string &target,
                                         const std::string &fingerprint) {
  return query(R"(INSERT INTO agent_journal
    (application_id,application_version,job_url,destination,state,fingerprint)
    VALUES ($1,$2,$3,$4,$5,nullif($6,'')) RETURNING ticket)",
               {row["id"].asString(), row["version"].asString(),
                row["jobUrl"].asString(), target,
                fingerprint.empty() ? "discovered" : "prepared",
                fingerprint})[0]["ticket"]
      .asString();
}
Json::Value AgentRepository::journal(const std::string &id) {
  return query(
      R"(SELECT ticket,application_version AS version,job_url AS "jobUrl",
      destination,state,created_at AS "createdAt",authorized_at AS "authorizedAt",
      resolved_at AS "resolvedAt",resolution FROM agent_journal
      WHERE application_id=$1 ORDER BY (state='uncertain') DESC, created_at DESC LIMIT 50)",
      {id});
}
bool AgentRepository::reserve(const std::string &ticket, const Json::Value &row,
                              const std::string &fingerprint) {
  return !query(
              R"(UPDATE agent_journal SET state='uncertain',authorized_at=now()
    WHERE ticket=$1 AND application_id=$2 AND fingerprint=$3 AND state='prepared'
    AND created_at > now() - interval '30 minutes'
    AND NOT EXISTS (SELECT FROM agent_journal other
      WHERE (other.job_url=$4 OR other.application_id=$2)
      AND other.state IN ('submitted','uncertain'))
    RETURNING ticket)",
              {ticket, row["id"].asString(), fingerprint,
               row["jobUrl"].asString()})
              .empty();
}
Json::Value AgentRepository::resolve(const std::string &ticket,
                                     const std::string &id, bool submitted,
                                     bool manual) {
  auto rows =
      query(R"(UPDATE agent_journal SET state=$3,resolved_at=now(),resolution=$4
     WHERE ticket=$1 AND application_id=$2 AND state='uncertain'
     RETURNING application_version AS version,job_url AS "jobUrl",state)",
            {ticket, id, submitted ? "submitted" : "not_sent",
             manual ? "operator" : "receipt"});
  return rows.empty() ? Json::Value{} : rows[0];
}
} // namespace reject
