#pragma once

// Offline copy of the Waveform phone app's tasks and habits, plus the queue of
// changes made on the reader. Pure C++ (no HAL), so host tests cover it.
// Wire format: docs/waveform-sync.md.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace waveform {

constexpr int32_t NO_DAY = INT32_MIN;

// Matches the phone app's Task priorities.
enum Priority : uint8_t { PRIORITY_NONE = 0, PRIORITY_LOW = 1, PRIORITY_MEDIUM = 2, PRIORITY_HIGH = 3 };

// Matches the phone app's Habit schedule types.
enum Schedule : uint8_t { SCHEDULE_DAILY = 0, SCHEDULE_DAYS = 1, SCHEDULE_WEEKLY = 2 };

struct Task {
  std::string id;
  std::string title;
  std::string listId;    // empty = Inbox
  std::string parentId;  // non-empty for subtasks
  std::string repeat;    // display label only
  int32_t due = NO_DAY;  // epoch day
  int16_t minutes = -1;  // due time, minutes after midnight; -1 = none
  uint8_t priority = PRIORITY_NONE;
  bool done = false;
  int64_t doneAt = 0;  // Unix ms; 0 = unknown
  bool local = false;  // typed on the reader and not synced yet
};

struct TaskList {
  std::string id;
  std::string name;
};

struct Habit {
  std::string id;
  std::string name;
  uint8_t schedule = SCHEDULE_DAILY;
  uint8_t daysMask = 0x7F;  // bit 0 = Monday
  uint8_t perWeek = 3;
  uint16_t target = 1;  // check-ins per day
};

struct HabitEntry {
  std::string habitId;
  int32_t day = 0;
  uint16_t count = 0;
};

struct Snapshot {
  bool valid = false;  // false until the first successful sync
  int64_t now = 0;     // phone clock at the sync, Unix ms
  int32_t tzOffsetMin = 0;
  int32_t today = 0;
  uint8_t weekStart = 1;  // 1 = Monday ... 7 = Sunday
  std::vector<TaskList> lists;
  std::vector<Task> tasks;  // top-level tasks first, in display order; subtasks after
  std::vector<Habit> habits;
  std::vector<HabitEntry> entries;
};

enum class OpType : uint8_t { Complete, Reopen, HabitCount, Add };

struct Op {
  std::string id;
  OpType type = OpType::Complete;
  std::string target;  // task id (Complete/Reopen/Add) or habit id
  int64_t at = 0;      // reader clock, Unix ms
  int32_t day = NO_DAY;
  uint16_t count = 0;
  std::string text;    // Add: raw quick-add text
  std::string listId;  // Add: list the task was typed into
};

// --- JSON -------------------------------------------------------------------

// Parses a phone sync response. `processed` receives the handled op ids.
bool parseSnapshot(const char* json, size_t length, Snapshot& out, std::vector<std::string>* processed,
                   std::string& error);
// The outbox is persisted in the wire format, so the request body is just
// {"deviceTime": now, "ops": <outbox>}.
bool parseOps(const char* json, size_t length, std::vector<Op>& out, std::string& error);
std::string serializeOps(const std::vector<Op>& ops);
std::string syncRequestBody(const std::vector<Op>& ops, int64_t deviceTime);

// --- local edits ------------------------------------------------------------

// Shows the queued ops in the snapshot until the phone confirms them.
void applyOp(Snapshot& snapshot, const Op& op);

// Records a change: applies it locally and queues it, folding it into an
// earlier unsent op where that keeps the queue minimal (complete + reopen of
// the same task cancel out; a habit/day keeps only its latest count).
void recordOp(Snapshot& snapshot, std::vector<Op>& outbox, Op op);

// Removes ops the phone reported as processed.
void dropProcessed(std::vector<Op>& outbox, const std::vector<std::string>& processed);

// Random UUIDv4 from a caller-supplied 32-bit source (esp_random on device).
std::string makeId(uint32_t (*random32)());

// --- derived views ----------------------------------------------------------

// Local epoch day of a Unix-ms instant at the phone's UTC offset.
int32_t localDay(int64_t utcMs, int32_t tzOffsetMin);

// 1 = Monday ... 7 = Sunday.
int weekdayOf(int32_t day);

struct Section {
  std::string title;
  bool overdue = false;
  std::vector<uint16_t> tasks;  // indexes into Snapshot::tasks
};

enum class TaskScope : uint8_t { Today, Upcoming, Inbox, List };

// Builds the phone app's sections for one view. Completed tasks appear only in
// Today ("Completed"), as on the phone. `listId` is used for TaskScope::List.
// Tasks in `sticky` (toggled during this visit) keep their place even when
// done, so a tap never makes a row jump away.
std::vector<Section> taskSections(const Snapshot& s, TaskScope scope, int32_t today, const std::string& listId = {},
                                  const std::vector<std::string>* sticky = nullptr);

// Subtasks of `parentId` in display order.
std::vector<uint16_t> subtasksOf(const Snapshot& s, const std::string& parentId);

struct SubtaskCount {
  uint16_t done = 0;
  uint16_t total = 0;
};
SubtaskCount countSubtasks(const Snapshot& s, const std::string& parentId);

// Open top-level tasks per list (Inbox = empty id).
uint16_t openTaskCount(const Snapshot& s, const std::string& listId);

struct HabitDay {
  uint16_t count = 0;        // check-ins on `today`
  bool done = false;         // count reached the daily target
  bool scheduled = true;     // due today (weekly habits always are)
  uint8_t doneThisWeek = 0;  // days reaching the target since the week start
};
HabitDay habitDay(const Snapshot& s, const Habit& habit, int32_t today);

// The phone's tap rule: add a check-in; at the target, the next tap clears the day.
uint16_t nextHabitCount(uint16_t count, uint16_t target);

// "Sat, Oct 18".
std::string dateLabel(int32_t day);

// "Today", "Tomorrow", "Yesterday", "Mon, Oct 20".
std::string dayLabel(int32_t day, int32_t today);
// "5:00 PM" or "17:00".
std::string timeLabel(int minutes, bool use12Hour);
// Row subtitle: priority, due date/time, list name, repeat.
std::string taskSubtitle(const Snapshot& s, const Task& task, int32_t today, bool showList, bool showDay,
                         bool use12Hour);

const TaskList* findList(const Snapshot& s, const std::string& id);
Task* findTask(Snapshot& s, const std::string& id);
const Task* findTask(const Snapshot& s, const std::string& id);

}  // namespace waveform
