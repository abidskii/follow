#include "repositories/ApplicationRepository.h"
#include <map>
#include <stdexcept>

namespace reject {
namespace {
const std::string fields =
    R"(a.id::text AS id,c.name AS "companyName",a.job_title AS "jobTitle",
 a.location,a.description,a.job_url AS "jobUrl",a.status,a.version,
 to_char(a.created_at AT TIME ZONE 'UTC','YYYY-MM-DD"T"HH24:MI:SS.US"Z"') AS "createdAt",
 to_char(a.updated_at AT TIME ZONE 'UTC','YYYY-MM-DD"T"HH24:MI:SS.US"Z"') AS "updatedAt")";
const std::string source =
    " FROM applications a JOIN companies c ON c.id=a.company_id ";
} // namespace
Json::Value ApplicationRepository::get(const std::string &id, bool lock) {
  auto rows = query("SELECT " + fields + source + "WHERE a.id=$1" +
                        (lock ? " FOR UPDATE OF a" : ""),
                    {id});
  return rows.empty() ? Json::Value{} : rows[0];
}
Json::Value ApplicationRepository::list(const ListOptions &o) {
  static const std::map<std::string, std::string> columns{
      {"updatedAt", "a.updated_at"},
      {"createdAt", "a.created_at"},
      {"companyName", "c.name"},
      {"jobTitle", "a.job_title"}};
  std::string filter =
      source + R"(WHERE ($2='' OR a.status=ANY(string_to_array($2,','))) AND
      (c.name ILIKE $1 OR a.job_title ILIKE $1 OR a.location ILIKE $1 OR a.description ILIKE $1))";
  std::string pattern = "%";
  for (char c : o.search) {
    if (c == '%' || c == '_' || c == '\\')
      pattern += '\\';
    pattern += c;
  }
  pattern += '%';
  auto direction = o.direction == "asc" ? " ASC" : " DESC";
  Json::Value page;
  page["total"] = Json::Int64(std::stoll(
      query("SELECT count(*) AS n" + filter, {pattern, o.statuses})[0]["n"]
          .asString()));
  page["items"] =
      query("SELECT " + fields + filter + " ORDER BY " + columns.at(o.sort) +
                direction + ",a.id" + direction + " LIMIT $3 OFFSET $4",
            {pattern, o.statuses, std::to_string(o.size),
             std::to_string((o.page - 1LL) * o.size)});
  return page;
}
Json::Value ApplicationRepository::dashboard() {
  auto rows = query("SELECT status, count(*) AS n FROM applications GROUP BY status");
  Json::Value result;
  auto &counts = result["counts"];
  for (auto status : {"saved", "applied", "assessment", "interview", "rejected",
                      "offer", "withdrawn"})
    counts[status] = 0;
  Json::Int64 total = 0;
  for (const auto &row : rows) {
    Json::Int64 count = std::stoll(row["n"].asString());
    counts[row["status"].asString()] = count;
    total += count;
  }
  result["total"] = total;
  return result;
}
Json::Value ApplicationRepository::analytics() {
  // Each milestone belongs to the month it was first recorded for an application.
  auto rows = query(R"SQL(
    WITH milestones AS (
      SELECT application_id,
        min(changed_at) FILTER (WHERE to_status IN
          ('applied','assessment','interview','offer','rejected')) AS submitted,
        min(changed_at) FILTER (WHERE to_status IN
          ('assessment','interview','offer','rejected')) AS responded,
        min(changed_at) FILTER (WHERE to_status = 'interview') AS interviewed
      FROM application_status_history GROUP BY application_id
    ), events AS (
      SELECT date_trunc('month', event_time AT TIME ZONE 'UTC') AS month, kind
      FROM milestones CROSS JOIN LATERAL
        (VALUES ('submitted', submitted), ('responded', responded),
                ('interviewed', interviewed)) AS event(kind, event_time)
      WHERE event_time IS NOT NULL
    ), totals AS (
      SELECT month, count(*) FILTER (WHERE kind = 'submitted') AS submitted,
        count(*) FILTER (WHERE kind = 'responded') AS responded,
        count(*) FILTER (WHERE kind = 'interviewed') AS interviewed
      FROM events GROUP BY GROUPING SETS ((month), ())
    ), calendar AS (
      SELECT date_trunc('month', CURRENT_TIMESTAMP AT TIME ZONE 'UTC')
             - n * interval '1 month' AS month FROM generate_series(0, 5) AS n
    )
    SELECT NULL AS month, submitted, responded, interviewed FROM totals WHERE month IS NULL
    UNION ALL
    SELECT to_char(calendar.month, 'YYYY-MM'), coalesce(submitted, 0),
           coalesce(responded, 0), coalesce(interviewed, 0)
    FROM calendar LEFT JOIN totals USING (month) ORDER BY month NULLS FIRST
  )SQL");
  Json::Value result;
  result["months"] = Json::arrayValue;
  for (auto &row : rows) {
    for (auto key : {"submitted", "responded", "interviewed"})
      row[key] = Json::Int64(std::stoll(row[key].asString()));
    if (row["month"].isNull()) {
      row.removeMember("month");
      result["totals"] = row;
    } else {
      result["months"].append(row);
    }
  }
  return result;
}
Json::Value ApplicationRepository::history(const std::string &id) {
  return query(
      R"(SELECT id::text,application_id::text AS "applicationId",from_status AS "fromStatus",
      to_status AS "toStatus",to_char(changed_at AT TIME ZONE 'UTC','YYYY-MM-DD"T"HH24:MI:SS.US"Z"') AS "changedAt"
      FROM application_status_history WHERE application_id=$1 ORDER BY changed_at,application_status_history.id)",
      {id});
}
std::string ApplicationRepository::save(const std::string &id,
                                        const Json::Value &f) {
  auto company =
      query("SELECT id FROM companies WHERE name=$1 ORDER BY id LIMIT 1",
            {f["companyName"].asString()});
  if (company.empty())
    company = query("INSERT INTO companies(name) VALUES($1) RETURNING id",
                    {f["companyName"].asString()});
  Json::StreamWriterBuilder writer;
  std::vector<std::string> args{company[0]["id"].asString(),
                                Json::writeString(writer, f)};
  std::string values =
      "SELECT "
      "$1::bigint,$2::jsonb->>'jobTitle',$2::jsonb->>'location',$2::jsonb->>'"
      "description',$2::jsonb->>'jobUrl',$2::jsonb->>'status'";
  if (id.empty())
    return query("INSERT INTO "
                 "applications(company_id,job_title,location,description,job_"
                 "url,status) " +
                     values + " RETURNING id",
                 args)[0]["id"]
        .asString();
  args.push_back(id);
  query("UPDATE applications SET "
        "(company_id,job_title,location,description,job_url,status)=(" +
            values +
            "),version=version+1,updated_at=clock_timestamp() WHERE id=$3",
        args);
  return id;
}
void ApplicationRepository::record(const std::string &id,
                                   const std::string &previous) {
  query("INSERT INTO "
        "application_status_history(application_id,from_status,to_status,"
        "changed_at) SELECT id,nullif($2,''),status,updated_at FROM "
        "applications WHERE id=$1",
        {id, previous});
}
void ApplicationRepository::erase(const std::string &id) {
  query("DELETE FROM applications WHERE id=$1", {id});
}
} // namespace reject
