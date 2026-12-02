#pragma once

#include <string>
#include <vector>

#include "WaveformModel.h"

namespace waveform {

// Owns the reader's copy of Waveform data on the SD card:
//   /.crosspoint/waveform/snapshot.json  last phone response, stored verbatim
//   /.crosspoint/waveform/outbox.json    changes not yet sent (wire format)
//   /.crosspoint/waveform/config.json    device id, pairing token, last phone address
// The in-memory view is the snapshot with the outbox replayed on top. Loaded
// when the Waveform screens open and released when they close.
class Store {
 public:
  static Store& instance();

  // Reads the three files. Missing files are normal (first run).
  void load();
  void unload();
  bool loaded() const { return isLoaded; }

  const Snapshot& snapshot() const { return data; }
  const std::vector<Op>& outbox() const { return pending; }
  size_t pendingCount() const { return pending.size(); }

  // Applies a change locally and persists the queue.
  void record(Op op);
  // Convenience builders; `at` and ids are filled in here.
  void toggleTask(const std::string& taskId);
  void setHabitCount(const std::string& habitId, int32_t day, uint16_t count);
  void addTask(const std::string& text, const std::string& listId, int32_t day);

  // Stores a phone response, drops the ops it handled, and replays the rest.
  bool applySyncResponse(const std::string& body, std::string& error);

  // Pairing / discovery state.
  const std::string& deviceId();
  const std::string& token() const { return cfgToken; }
  const std::string& host() const { return cfgHost; }
  int64_t lastSyncAt() const { return cfgLastSync; }
  void setToken(const std::string& token);
  void setHost(const std::string& host);

  // Today's epoch day in the phone's time zone. Falls back to the day of the
  // last sync when the reader's clock was never set.
  int32_t today() const;
  // Reader clock in Unix ms, or 0 when it has never been set.
  static int64_t nowMs();
  static uint32_t random32();

 private:
  Store() = default;
  void saveOutbox();
  void saveConfig();
  void replayOutbox();

  bool isLoaded = false;
  Snapshot data;
  std::vector<Op> pending;
  std::string cfgDeviceId;
  std::string cfgToken;
  std::string cfgHost;
  int64_t cfgLastSync = 0;
};

}  // namespace waveform
