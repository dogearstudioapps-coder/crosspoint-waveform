#include "WaveformStore.h"

#include <ArduinoJson.h>
#include <HalStorage.h>
#include <Logging.h>
#include <esp_random.h>
#include <sys/time.h>

#include <ctime>
#include <utility>

namespace waveform {

namespace {
constexpr char DIR[] = "/.crosspoint/waveform";
constexpr char SNAPSHOT_PATH[] = "/.crosspoint/waveform/snapshot.json";
constexpr char OUTBOX_PATH[] = "/.crosspoint/waveform/outbox.json";
constexpr char CONFIG_PATH[] = "/.crosspoint/waveform/config.json";
// The phone caps a response at 300 tasks with 200-char titles: well under 1 MB.
constexpr size_t MAX_FILE = 1024 * 1024;
// Any clock before 2024 has never been set (no RTC sync, no WiFi time).
constexpr time_t CLOCK_VALID_AFTER = 1704067200;

// Writes through a temp file so a power cut never leaves a torn file behind.
bool writeAtomically(const char* path, const std::string& content) {
  Storage.ensureDirectoryExists(DIR);
  const std::string tmp = std::string(path) + ".tmp";
  HalFile file;
  if (!Storage.openFileForWrite("WAVE", tmp.c_str(), file)) return false;
  const size_t written = file.write(content.data(), content.size());
  file.close();
  if (written != content.size()) {
    LOG_ERR("WAVE", "Short write to %s", tmp.c_str());
    Storage.remove(tmp.c_str());
    return false;
  }
  return Storage.replaceFile(tmp.c_str(), path);
}

bool readFile(const char* path, std::string& out) {
  if (!Storage.exists(path)) return false;
  return Storage.readFileToString("WAVE", path, MAX_FILE, out);
}
}  // namespace

Store& Store::instance() {
  static Store store;
  return store;
}

void Store::load() {
  data = Snapshot{};
  pending.clear();
  std::string text;
  std::string error;

  if (readFile(CONFIG_PATH, text)) {
    JsonDocument doc;
    if (!deserializeJson(doc, text)) {
      cfgDeviceId = doc["deviceId"] | "";
      cfgToken = doc["token"] | "";
      cfgHost = doc["host"] | "";
      cfgLastSync = doc["lastSyncAt"] | static_cast<int64_t>(0);
    }
  }
  if (readFile(SNAPSHOT_PATH, text) && !parseSnapshot(text.data(), text.size(), data, nullptr, error)) {
    LOG_ERR("WAVE", "Ignoring unreadable snapshot: %s", error.c_str());
    data = Snapshot{};
  }
  if (readFile(OUTBOX_PATH, text) && !parseOps(text.data(), text.size(), pending, error)) {
    // Keep the file: a later firmware may read it. New changes start a fresh queue.
    LOG_ERR("WAVE", "Unreadable outbox: %s", error.c_str());
    pending.clear();
  }
  replayOutbox();
  isLoaded = true;
}

void Store::unload() {
  data = Snapshot{};
  data.tasks.shrink_to_fit();
  data.habits.shrink_to_fit();
  data.entries.shrink_to_fit();
  data.lists.shrink_to_fit();
  pending.clear();
  pending.shrink_to_fit();
  isLoaded = false;
}

void Store::replayOutbox() {
  for (const Op& op : pending) applyOp(data, op);
}

void Store::record(Op op) {
  if (op.id.empty()) op.id = makeId(random32);
  if (op.at == 0) op.at = nowMs();
  recordOp(data, pending, std::move(op));
  saveOutbox();
}

void Store::toggleTask(const std::string& taskId) {
  const Task* task = findTask(data, taskId);
  if (!task) return;
  Op op;
  op.type = task->done ? OpType::Reopen : OpType::Complete;
  op.target = taskId;
  record(std::move(op));
}

void Store::setHabitCount(const std::string& habitId, const int32_t day, const uint16_t count) {
  Op op;
  op.type = OpType::HabitCount;
  op.target = habitId;
  op.day = day;
  op.count = count;
  record(std::move(op));
}

void Store::addTask(const std::string& text, const std::string& listId, const int32_t day) {
  Op op;
  op.type = OpType::Add;
  op.target = makeId(random32);
  op.text = text;
  op.listId = listId;
  op.day = day;
  record(std::move(op));
}

bool Store::applySyncResponse(const std::string& body, std::string& error) {
  Snapshot fresh;
  std::vector<std::string> processed;
  if (!parseSnapshot(body.data(), body.size(), fresh, &processed, error)) return false;
  if (!writeAtomically(SNAPSHOT_PATH, body)) {
    error = "could not save to the SD card";
    return false;
  }
  // A reader that never had WiFi time takes the phone's clock, so "today" and
  // op times stay right after the next sleep. A set clock is left alone.
  if (nowMs() == 0 && fresh.now > 0) {
    timeval tv{static_cast<time_t>(fresh.now / 1000), 0};
    settimeofday(&tv, nullptr);
  }
  data = std::move(fresh);
  dropProcessed(pending, processed);
  saveOutbox();
  replayOutbox();
  cfgLastSync = nowMs();
  saveConfig();
  return true;
}

const std::string& Store::deviceId() {
  if (cfgDeviceId.empty()) {
    cfgDeviceId = makeId(random32);
    saveConfig();
  }
  return cfgDeviceId;
}

void Store::setToken(const std::string& token) {
  cfgToken = token;
  saveConfig();
}

void Store::setHost(const std::string& host) {
  if (cfgHost == host) return;
  cfgHost = host;
  saveConfig();
}

void Store::saveOutbox() {
  if (pending.empty()) {
    if (Storage.exists(OUTBOX_PATH)) Storage.remove(OUTBOX_PATH);
    return;
  }
  if (!writeAtomically(OUTBOX_PATH, serializeOps(pending))) LOG_ERR("WAVE", "Could not save outbox");
}

void Store::saveConfig() {
  JsonDocument doc;
  doc["deviceId"] = cfgDeviceId;
  doc["token"] = cfgToken;
  doc["host"] = cfgHost;
  doc["lastSyncAt"] = cfgLastSync;
  std::string text;
  serializeJson(doc, text);
  if (!writeAtomically(CONFIG_PATH, text)) LOG_ERR("WAVE", "Could not save config");
}

int32_t Store::today() const {
  const int64_t now = nowMs();
  if (now > 0) return localDay(now, data.tzOffsetMin);
  return data.valid ? data.today : 0;
}

int64_t Store::nowMs() {
  const time_t now = time(nullptr);
  if (now < CLOCK_VALID_AFTER) return 0;
  return static_cast<int64_t>(now) * 1000;
}

uint32_t Store::random32() { return esp_random(); }

}  // namespace waveform
