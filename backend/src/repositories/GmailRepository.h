#pragma once
#include "repositories/PgRepository.h"
namespace reject {
class GmailRepository : public PgRepository {
public:
  bool tryLock();
  Json::Value connectionInfo();
  Json::Value status();
  void connect(const std::string &mailbox, const std::string &secret);
  void invalidate();
  void disconnect();
  void checkpoint(const std::string &history, const std::string &snapshot,
                  const std::string &page);
  bool recordProgress(const Json::Value &job, int processed, int imported);
  void startScan();
  void finishScan();
  void erase(const std::string &mailbox, const std::string &id);
  bool known(const std::string &mailbox, const std::string &id, bool markSeen);
  void insert(const std::string &mailbox, const std::string &id,
              const std::string &thread, const std::string &millis,
              const std::string &sender, const std::string &subject,
              const std::string &snippet);
};
} // namespace reject
