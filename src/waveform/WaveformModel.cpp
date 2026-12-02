#include "WaveformModel.h"

#include <ArduinoJson.h>

#include <algorithm>
#include <cstdio>

namespace waveform {

namespace {

std::string optString(JsonVariantConst v) {
  const char* s = v.as<const char*>();
  return s ? std::string(s) : std::string();
}

int32_t optDay(JsonVariantConst v) { return v.is<int32_t>() ? v.as<int32_t>() : NO_DAY; }

int64_t floorDiv(const int64_t a, const int64_t b) {
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
  return q;
}

// Howard Hinnant's civil_from_days: epoch day -> proleptic Gregorian date.
void civilFromDays(int32_t z, int& year, unsigned& month, unsigned& day) {
  int64_t zz = static_cast<int64_t>(z) + 719468;
  const int64_t era = (zz >= 0 ? zz : zz - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(zz - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t y = static_cast<int64_t>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  day = doy - (153 * mp + 2) / 5 + 1;
  month = mp < 10 ? mp + 3 : mp - 9;
  year = static_cast<int>(y + (month <= 2 ? 1 : 0));
}

const char* const MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
const char* const WEEKDAYS[] = {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"};

const char* priorityWord(const uint8_t priority) {
  switch (priority) {
    case PRIORITY_HIGH:
      return "High";
    case PRIORITY_MEDIUM:
      return "Medium";
    case PRIORITY_LOW:
      return "Low";
    default:
      return nullptr;
  }
}

void append(std::string& out, const std::string& part) {
  if (part.empty()) return;
  if (!out.empty()) out += " \xC2\xB7 ";  // " · "
  out += part;
}

bool isOpenTask(const Task& t) { return t.parentId.empty() && !t.done; }

void writeOp(JsonObject o, const Op& op) {
  o["id"] = op.id;
  switch (op.type) {
    case OpType::Complete:
      o["type"] = "complete";
      o["task"] = op.target;
      break;
    case OpType::Reopen:
      o["type"] = "reopen";
      o["task"] = op.target;
      break;
    case OpType::HabitCount:
      o["type"] = "habit";
      o["habit"] = op.target;
      o["day"] = op.day;
      o["count"] = op.count;
      break;
    case OpType::Add:
      o["type"] = "add";
      o["task"] = op.target;
      o["text"] = op.text;
      if (op.listId.empty()) {
        o["list"] = nullptr;
      } else {
        o["list"] = op.listId;
      }
      if (op.day == NO_DAY) {
        o["day"] = nullptr;
      } else {
        o["day"] = op.day;
      }
      break;
  }
  o["at"] = op.at;
}

}  // namespace

// --- JSON -------------------------------------------------------------------

bool parseSnapshot(const char* json, const size_t length, Snapshot& out, std::vector<std::string>* processed,
                   std::string& error) {
  JsonDocument doc;
  const auto err = deserializeJson(doc, json, length, DeserializationOption::NestingLimit(4));
  if (err) {
    error = err.c_str();
    return false;
  }
  if (doc["proto"].as<int>() != 1) {
    error = "unsupported protocol";
    return false;
  }

  Snapshot s;
  s.valid = true;
  s.now = doc["now"].as<int64_t>();
  s.tzOffsetMin = doc["tzOffsetMin"].as<int32_t>();
  s.today = doc["today"].as<int32_t>();
  s.weekStart = static_cast<uint8_t>(std::clamp(doc["weekStart"].as<int>(), 1, 7));

  const JsonArrayConst lists = doc["lists"];
  s.lists.reserve(lists.size());
  for (JsonObjectConst l : lists) s.lists.push_back({optString(l["id"]), optString(l["name"])});

  const JsonArrayConst tasks = doc["tasks"];
  s.tasks.reserve(tasks.size());
  for (JsonObjectConst t : tasks) {
    Task task;
    task.id = optString(t["id"]);
    if (task.id.empty()) continue;
    task.title = optString(t["title"]);
    task.listId = optString(t["list"]);
    task.parentId = optString(t["parent"]);
    task.repeat = optString(t["repeat"]);
    task.due = optDay(t["due"]);
    task.minutes = t["min"].is<int>() ? static_cast<int16_t>(t["min"].as<int>()) : -1;
    task.priority = static_cast<uint8_t>(std::clamp(t["prio"].as<int>(), 0, 3));
    task.done = t["done"].as<bool>();
    task.doneAt = t["doneAt"].is<int64_t>() ? t["doneAt"].as<int64_t>() : 0;
    s.tasks.push_back(std::move(task));
  }

  const JsonArrayConst habits = doc["habits"];
  s.habits.reserve(habits.size());
  for (JsonObjectConst h : habits) {
    Habit habit;
    habit.id = optString(h["id"]);
    if (habit.id.empty()) continue;
    habit.name = optString(h["name"]);
    habit.schedule = static_cast<uint8_t>(std::clamp(h["type"].as<int>(), 0, 2));
    habit.daysMask = static_cast<uint8_t>(h["days"].as<int>() & 0x7F);
    habit.perWeek = static_cast<uint8_t>(std::clamp(h["perWeek"].as<int>(), 1, 7));
    habit.target = static_cast<uint16_t>(std::clamp(h["target"].as<int>(), 1, 999));
    s.habits.push_back(std::move(habit));
  }

  const JsonArrayConst entries = doc["entries"];
  s.entries.reserve(entries.size());
  for (JsonObjectConst e : entries) {
    s.entries.push_back({optString(e["habit"]), e["day"].as<int32_t>(),
                         static_cast<uint16_t>(std::clamp(e["count"].as<int>(), 0, 999))});
  }

  if (processed) {
    processed->clear();
    for (JsonVariantConst id : doc["processed"].as<JsonArrayConst>()) processed->push_back(optString(id));
  }
  out = std::move(s);
  return true;
}

bool parseOps(const char* json, const size_t length, std::vector<Op>& out, std::string& error) {
  JsonDocument doc;
  const auto err = deserializeJson(doc, json, length, DeserializationOption::NestingLimit(3));
  if (err) {
    error = err.c_str();
    return false;
  }
  out.clear();
  for (JsonObjectConst o : doc.as<JsonArrayConst>()) {
    Op op;
    op.id = optString(o["id"]);
    op.at = o["at"].as<int64_t>();
    const std::string type = optString(o["type"]);
    if (type == "complete" || type == "reopen") {
      op.type = type == "complete" ? OpType::Complete : OpType::Reopen;
      op.target = optString(o["task"]);
    } else if (type == "habit") {
      op.type = OpType::HabitCount;
      op.target = optString(o["habit"]);
      op.day = o["day"].as<int32_t>();
      op.count = static_cast<uint16_t>(o["count"].as<int>());
    } else if (type == "add") {
      op.type = OpType::Add;
      op.target = optString(o["task"]);
      op.text = optString(o["text"]);
      op.listId = optString(o["list"]);
      op.day = optDay(o["day"]);
    } else {
      continue;
    }
    if (op.id.empty() || op.target.empty()) continue;
    out.push_back(std::move(op));
  }
  return true;
}

std::string serializeOps(const std::vector<Op>& ops) {
  JsonDocument doc;
  JsonArray array = doc.to<JsonArray>();
  for (const Op& op : ops) writeOp(array.add<JsonObject>(), op);
  std::string out;
  serializeJson(doc, out);
  return out;
}

std::string syncRequestBody(const std::vector<Op>& ops, const int64_t deviceTime) {
  JsonDocument doc;
  doc["deviceTime"] = deviceTime;
  JsonArray array = doc["ops"].to<JsonArray>();
  for (const Op& op : ops) writeOp(array.add<JsonObject>(), op);
  std::string out;
  serializeJson(doc, out);
  return out;
}

// --- local edits ------------------------------------------------------------

void applyOp(Snapshot& s, const Op& op) {
  switch (op.type) {
    case OpType::Complete:
      if (Task* t = findTask(s, op.target)) {
        t->done = true;
        t->doneAt = op.at;
      }
      break;
    case OpType::Reopen:
      if (Task* t = findTask(s, op.target)) {
        t->done = false;
        t->doneAt = 0;
      }
      break;
    case OpType::HabitCount: {
      for (HabitEntry& e : s.entries) {
        if (e.habitId == op.target && e.day == op.day) {
          e.count = op.count;
          return;
        }
      }
      s.entries.push_back({op.target, op.day, op.count});
      break;
    }
    case OpType::Add: {
      if (findTask(s, op.target)) break;
      Task t;
      t.id = op.target;
      t.title = op.text;
      t.listId = op.listId;
      t.due = op.day;
      t.local = true;
      s.tasks.push_back(std::move(t));
      break;
    }
  }
}

void recordOp(Snapshot& s, std::vector<Op>& outbox, Op op) {
  applyOp(s, op);
  if (op.type == OpType::Complete || op.type == OpType::Reopen) {
    for (auto it = outbox.begin(); it != outbox.end(); ++it) {
      if ((it->type == OpType::Complete || it->type == OpType::Reopen) && it->target == op.target) {
        if (it->type != op.type) {
          outbox.erase(it);  // the two cancel out; the phone never needs to know
          return;
        }
        return;  // already queued
      }
    }
  } else if (op.type == OpType::HabitCount) {
    outbox.erase(std::remove_if(outbox.begin(), outbox.end(),
                                [&](const Op& o) {
                                  return o.type == OpType::HabitCount && o.target == op.target && o.day == op.day;
                                }),
                 outbox.end());
  }
  outbox.push_back(std::move(op));
}

void dropProcessed(std::vector<Op>& outbox, const std::vector<std::string>& processed) {
  outbox.erase(std::remove_if(
                   outbox.begin(), outbox.end(),
                   [&](const Op& o) { return std::find(processed.begin(), processed.end(), o.id) != processed.end(); }),
               outbox.end());
}

std::string makeId(uint32_t (*random32)()) {
  uint8_t b[16];
  for (int i = 0; i < 16; i += 4) {
    const uint32_t r = random32();
    b[i] = static_cast<uint8_t>(r);
    b[i + 1] = static_cast<uint8_t>(r >> 8);
    b[i + 2] = static_cast<uint8_t>(r >> 16);
    b[i + 3] = static_cast<uint8_t>(r >> 24);
  }
  b[6] = static_cast<uint8_t>((b[6] & 0x0F) | 0x40);  // version 4
  b[8] = static_cast<uint8_t>((b[8] & 0x3F) | 0x80);  // RFC 4122 variant
  char out[37];
  snprintf(out, sizeof(out), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x", b[0], b[1], b[2],
           b[3], b[4], b[5], b[6], b[7], b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
  return out;
}

// --- derived views ----------------------------------------------------------

int32_t localDay(const int64_t utcMs, const int32_t tzOffsetMin) {
  return static_cast<int32_t>(floorDiv(utcMs + static_cast<int64_t>(tzOffsetMin) * 60000, 86400000));
}

int weekdayOf(const int32_t day) { return static_cast<int>(((static_cast<int64_t>(day) + 3) % 7 + 7) % 7) + 1; }

std::vector<Section> taskSections(const Snapshot& s, const TaskScope scope, const int32_t today,
                                  const std::string& listId, const std::vector<std::string>* sticky) {
  std::vector<Section> sections;
  auto isSticky = [&](const Task& t) {
    return sticky && std::find(sticky->begin(), sticky->end(), t.id) != sticky->end();
  };
  auto isOpen = [&](const Task& t) { return t.parentId.empty() && (!t.done || isSticky(t)); };
  auto collect = [&](const char* title, bool overdue, auto&& accept) {
    Section section;
    section.title = title;
    section.overdue = overdue;
    for (size_t i = 0; i < s.tasks.size(); ++i) {
      if (accept(s.tasks[i])) section.tasks.push_back(static_cast<uint16_t>(i));
    }
    if (!section.tasks.empty()) sections.push_back(std::move(section));
  };
  auto dueBefore = [](const Task& t, int32_t day) { return t.due != NO_DAY && t.due < day; };

  switch (scope) {
    case TaskScope::Today:
      collect("Overdue", true, [&](const Task& t) { return isOpen(t) && dueBefore(t, today); });
      collect("Today", false, [&](const Task& t) { return isOpen(t) && t.due == today; });
      collect("Completed", false, [&](const Task& t) {
        return t.parentId.empty() && t.done && !isSticky(t) && t.doneAt > 0 &&
               localDay(t.doneAt, s.tzOffsetMin) == today;
      });
      // Newest completion first, as on the phone (local completions are not in its order yet).
      if (!sections.empty() && sections.back().title == "Completed") {
        auto& done = sections.back().tasks;
        std::stable_sort(done.begin(), done.end(),
                         [&](uint16_t a, uint16_t b) { return s.tasks[a].doneAt > s.tasks[b].doneAt; });
      }
      break;
    case TaskScope::Upcoming:
      collect("Overdue", true, [&](const Task& t) { return isOpen(t) && dueBefore(t, today); });
      for (int32_t offset = 0; offset <= 6; ++offset) {
        const int32_t day = today + offset;
        char title[24];
        snprintf(title, sizeof(title), "%s", (offset <= 1 ? dayLabel(day, today) : dateLabel(day)).c_str());
        collect(title, false, [&](const Task& t) { return isOpen(t) && t.due == day; });
      }
      break;
    case TaskScope::Inbox:
    case TaskScope::List: {
      const std::string& wanted = scope == TaskScope::Inbox ? std::string() : listId;
      auto inScope = [&](const Task& t) { return isOpen(t) && t.listId == wanted; };
      collect("Overdue", true, [&](const Task& t) { return inScope(t) && dueBefore(t, today); });
      collect("Today", false, [&](const Task& t) { return inScope(t) && t.due == today; });
      collect("Tomorrow", false, [&](const Task& t) { return inScope(t) && t.due == today + 1; });
      collect("Next 7 days", false,
              [&](const Task& t) { return inScope(t) && t.due != NO_DAY && t.due >= today + 2 && t.due <= today + 7; });
      collect("Later", false, [&](const Task& t) { return inScope(t) && t.due != NO_DAY && t.due > today + 7; });
      collect("No date", false, [&](const Task& t) { return inScope(t) && t.due == NO_DAY; });
      break;
    }
  }
  return sections;
}

std::vector<uint16_t> subtasksOf(const Snapshot& s, const std::string& parentId) {
  std::vector<uint16_t> out;
  for (size_t i = 0; i < s.tasks.size(); ++i) {
    if (s.tasks[i].parentId == parentId) out.push_back(static_cast<uint16_t>(i));
  }
  return out;
}

SubtaskCount countSubtasks(const Snapshot& s, const std::string& parentId) {
  SubtaskCount c;
  for (const Task& t : s.tasks) {
    if (t.parentId != parentId) continue;
    ++c.total;
    if (t.done) ++c.done;
  }
  return c;
}

uint16_t openTaskCount(const Snapshot& s, const std::string& listId) {
  uint16_t n = 0;
  for (const Task& t : s.tasks) {
    if (isOpenTask(t) && t.listId == listId) ++n;
  }
  return n;
}

HabitDay habitDay(const Snapshot& s, const Habit& habit, const int32_t today) {
  HabitDay d;
  const int weekday = weekdayOf(today);
  const int32_t weekStartDay = today - ((weekday - s.weekStart + 7) % 7);
  for (const HabitEntry& e : s.entries) {
    if (e.habitId != habit.id) continue;
    if (e.day == today) d.count = e.count;
    if (e.day >= weekStartDay && e.day <= today && e.count >= habit.target) ++d.doneThisWeek;
  }
  d.done = d.count >= habit.target;
  if (habit.schedule == SCHEDULE_DAYS) d.scheduled = (habit.daysMask >> (weekday - 1)) & 1;
  return d;
}

uint16_t nextHabitCount(const uint16_t count, const uint16_t target) {
  return count >= target ? 0 : static_cast<uint16_t>(count + 1);
}

std::string dateLabel(const int32_t day) {
  int year;
  unsigned month, dom;
  civilFromDays(day, year, month, dom);
  char buf[24];
  snprintf(buf, sizeof(buf), "%s, %s %u", WEEKDAYS[weekdayOf(day) - 1], MONTHS[month - 1], dom);
  return buf;
}

std::string dayLabel(const int32_t day, const int32_t today) {
  const int32_t diff = day - today;
  if (diff == 0) return "Today";
  if (diff == 1) return "Tomorrow";
  if (diff == -1) return "Yesterday";
  int year, todayYear;
  unsigned month, dom, todayMonth, todayDom;
  civilFromDays(day, year, month, dom);
  civilFromDays(today, todayYear, todayMonth, todayDom);
  char buf[24];
  if (diff >= 2 && diff <= 6) {
    snprintf(buf, sizeof(buf), "%s", WEEKDAYS[weekdayOf(day) - 1]);
  } else if (year == todayYear) {
    snprintf(buf, sizeof(buf), "%s %u", MONTHS[month - 1], dom);
  } else {
    snprintf(buf, sizeof(buf), "%s %u, %d", MONTHS[month - 1], dom, year);
  }
  return buf;
}

std::string timeLabel(const int minutes, const bool use12Hour) {
  const int h = (minutes / 60) % 24;
  const int m = minutes % 60;
  char buf[12];
  if (use12Hour) {
    snprintf(buf, sizeof(buf), "%d:%02d %s", h % 12 == 0 ? 12 : h % 12, m, h < 12 ? "AM" : "PM");
  } else {
    snprintf(buf, sizeof(buf), "%02d:%02d", h, m);
  }
  return buf;
}

std::string taskSubtitle(const Snapshot& s, const Task& task, const int32_t today, const bool showList,
                         const bool showDay, const bool use12Hour) {
  std::string out;
  if (const char* p = priorityWord(task.priority)) append(out, p);
  if (task.due != NO_DAY) {
    std::string when = showDay ? dayLabel(task.due, today) : std::string();
    if (task.minutes >= 0) {
      if (!when.empty()) when += ", ";
      when += timeLabel(task.minutes, use12Hour);
    }
    append(out, when);
  }
  if (showList && !task.listId.empty()) {
    if (const TaskList* l = findList(s, task.listId)) append(out, l->name);
  }
  append(out, task.repeat);
  if (task.local) append(out, "Not synced yet");
  return out;
}

const TaskList* findList(const Snapshot& s, const std::string& id) {
  for (const TaskList& l : s.lists) {
    if (l.id == id) return &l;
  }
  return nullptr;
}

Task* findTask(Snapshot& s, const std::string& id) {
  for (Task& t : s.tasks) {
    if (t.id == id) return &t;
  }
  return nullptr;
}

const Task* findTask(const Snapshot& s, const std::string& id) {
  for (const Task& t : s.tasks) {
    if (t.id == id) return &t;
  }
  return nullptr;
}

}  // namespace waveform
