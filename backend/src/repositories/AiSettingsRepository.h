#pragma once
#include "repositories/PgRepository.h"
namespace reject {
class AiSettingsRepository : public PgRepository {
public:
  Json::Value current();
  bool lockForChange();
  void save(const std::string &provider, const std::string &model,
            const std::string &sealed, const std::string &mode);
  void reset();
};
} // namespace reject
