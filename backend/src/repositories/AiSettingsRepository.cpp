#include "repositories/AiSettingsRepository.h"
namespace reject {
Json::Value AiSettingsRepository::current() {
  auto rows =
      query("SELECT provider,model,sealed_key,filter_mode FROM ai_settings");
  return rows.empty() ? Json::Value{} : rows[0];
}
bool AiSettingsRepository::lockForChange() {
  // Serialize with job enqueue so a batch cannot switch providers mid-run.
  query("SELECT pg_advisory_xact_lock(723645985)");
  return query("SELECT 1 FROM background_jobs WHERE kind='classify' AND "
               "state IN ('queued','running')")
      .empty();
}
void AiSettingsRepository::save(const std::string &provider,
                                const std::string &model,
                                const std::string &sealed,
                                const std::string &mode) {
  query("INSERT INTO ai_settings(provider,model,sealed_key,filter_mode) VALUES "
        "($1,$2,$3,$4) "
        "ON CONFLICT (singleton) DO UPDATE SET provider=excluded.provider,"
        "model=excluded.model,sealed_key=excluded.sealed_key,filter_mode="
        "excluded.filter_mode",
        {provider, model, sealed, mode});
}
void AiSettingsRepository::reset() { query("DELETE FROM ai_settings"); }
} // namespace reject
