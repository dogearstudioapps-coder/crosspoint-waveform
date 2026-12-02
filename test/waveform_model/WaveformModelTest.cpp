#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "WaveformModel.h"

using namespace waveform;

namespace {

// Saturday 2026-10-17 (epoch day 20743) at UTC-4.
constexpr int32_t TODAY = 20743;
constexpr int32_t TZ = -240;
constexpr int64_t NOON = (static_cast<int64_t>(TODAY) * 86400 + 16 * 3600) * 1000;  // 12:00 local

const char* const SNAPSHOT = R"({
  "proto": 1, "now": 1792252800000, "tzOffsetMin": -240, "today": 20743, "weekStart": 7,
  "processed": ["op-a", "op-b"],
  "lists": [{"id": "errands", "name": "Errands"}],
  "tasks": [
    {"id": "milk", "title": "Buy milk", "list": "errands", "parent": null, "prio": 3, "due": 20743, "min": 1020,
     "repeat": "Weekly", "done": false, "doneAt": null},
    {"id": "late", "title": "Pay rent", "list": null, "parent": null, "prio": 0, "due": 20740, "min": null,
     "repeat": null, "done": false, "doneAt": null},
    {"id": "fri", "title": "Dentist", "list": null, "parent": null, "prio": 1, "due": 20748, "min": 540,
     "repeat": null, "done": false, "doneAt": null},
    {"id": "someday", "title": "Learn piano", "list": null, "parent": null, "prio": 0, "due": null, "min": null,
     "repeat": null, "done": false, "doneAt": null},
    {"id": "donetoday", "title": "Water plants", "list": null, "parent": null, "prio": 0, "due": 20743, "min": null,
     "repeat": null, "done": true, "doneAt": 1792249200000},
    {"id": "sub1", "title": "Oat milk", "list": "errands", "parent": "milk", "prio": 0, "due": null, "min": null,
     "repeat": null, "done": true, "doneAt": 1792249200000},
    {"id": "sub2", "title": "Whole milk", "list": "errands", "parent": "milk", "prio": 0, "due": null, "min": null,
     "repeat": null, "done": false, "doneAt": null}
  ],
  "habits": [
    {"id": "water", "name": "Water", "type": 0, "days": 127, "perWeek": 3, "target": 8},
    {"id": "gym", "name": "Gym", "type": 1, "days": 21, "perWeek": 3, "target": 1},
    {"id": "run", "name": "Run", "type": 2, "days": 127, "perWeek": 3, "target": 1}
  ],
  "entries": [
    {"habit": "water", "day": 20743, "count": 3},
    {"habit": "run", "day": 20737, "count": 1},
    {"habit": "run", "day": 20738, "count": 1},
    {"habit": "run", "day": 20741, "count": 1}
  ]
})";

Snapshot load() {
  Snapshot s;
  std::string error;
  std::vector<std::string> processed;
  EXPECT_TRUE(parseSnapshot(SNAPSHOT, strlen(SNAPSHOT), s, &processed, error)) << error;
  EXPECT_EQ((std::vector<std::string>{"op-a", "op-b"}), processed);
  return s;
}

Op op(const char* id, OpType type, const char* target, int64_t at) {
  Op o;
  o.id = id;
  o.type = type;
  o.target = target;
  o.at = at;
  return o;
}

uint32_t counter() {
  static uint32_t n = 0x12345678;
  n = n * 1664525u + 1013904223u;
  return n;
}

std::vector<std::string> titles(const Snapshot& s, const Section& section) {
  std::vector<std::string> out;
  for (uint16_t i : section.tasks) out.push_back(s.tasks[i].title);
  return out;
}

}  // namespace

TEST(WaveformDates, EpochDaysAndWeekdays) {
  EXPECT_EQ(4, weekdayOf(0));      // 1970-01-01 was a Thursday
  EXPECT_EQ(6, weekdayOf(TODAY));  // 2026-10-17 is a Saturday
  EXPECT_EQ(3, weekdayOf(-1));     // 1969-12-31 was a Wednesday
  EXPECT_EQ(TODAY, localDay(NOON, TZ));
  // 23:30 local on the 17th is already the 18th in UTC.
  const int64_t lateEvening = (static_cast<int64_t>(TODAY + 1) * 86400 + 3 * 3600 + 30 * 60) * 1000;
  EXPECT_EQ(TODAY, localDay(lateEvening, TZ));
  EXPECT_EQ("Today", dayLabel(TODAY, TODAY));
  EXPECT_EQ("Tomorrow", dayLabel(TODAY + 1, TODAY));
  EXPECT_EQ("Yesterday", dayLabel(TODAY - 1, TODAY));
  EXPECT_EQ("Thu", dayLabel(TODAY + 5, TODAY));
  EXPECT_EQ("Oct 10", dayLabel(TODAY - 7, TODAY));
  EXPECT_EQ("Jan 5, 2027", dayLabel(20823, TODAY));
  EXPECT_EQ("Sat, Oct 17", dateLabel(TODAY));
  EXPECT_EQ("Fri, Jan 1", dateLabel(20819));
  EXPECT_EQ("5:00 PM", timeLabel(17 * 60, true));
  EXPECT_EQ("12:05 AM", timeLabel(5, true));
  EXPECT_EQ("17:00", timeLabel(17 * 60, false));
}

TEST(WaveformModel, ParsesSnapshot) {
  const Snapshot s = load();
  EXPECT_TRUE(s.valid);
  EXPECT_EQ(TZ, s.tzOffsetMin);
  EXPECT_EQ(7, s.weekStart);
  ASSERT_EQ(7u, s.tasks.size());
  EXPECT_EQ("errands", s.tasks[0].listId);
  EXPECT_EQ(1020, s.tasks[0].minutes);
  EXPECT_EQ(NO_DAY, s.tasks[3].due);
  EXPECT_EQ(-1, s.tasks[1].minutes);
  EXPECT_TRUE(s.tasks[1].listId.empty());
  EXPECT_EQ("milk", s.tasks[5].parentId);
  EXPECT_EQ(8, s.habits[0].target);
}

TEST(WaveformModel, RejectsOtherProtocols) {
  Snapshot s;
  std::string error;
  const char* json = R"({"proto": 2})";
  EXPECT_FALSE(parseSnapshot(json, strlen(json), s, nullptr, error));
  EXPECT_FALSE(parseSnapshot("{nope", 5, s, nullptr, error));
}

TEST(WaveformViews, TodayMatchesThePhone) {
  const Snapshot s = load();
  const auto sections = taskSections(s, TaskScope::Today, TODAY);
  ASSERT_EQ(3u, sections.size());
  EXPECT_EQ("Overdue", sections[0].title);
  EXPECT_TRUE(sections[0].overdue);
  EXPECT_EQ((std::vector<std::string>{"Pay rent"}), titles(s, sections[0]));
  EXPECT_EQ((std::vector<std::string>{"Buy milk"}), titles(s, sections[1]));
  EXPECT_EQ("Completed", sections[2].title);
  EXPECT_EQ((std::vector<std::string>{"Water plants"}), titles(s, sections[2]));
}

TEST(WaveformViews, UpcomingGroupsByDay) {
  const Snapshot s = load();
  const auto sections = taskSections(s, TaskScope::Upcoming, TODAY);
  ASSERT_EQ(3u, sections.size());
  EXPECT_EQ("Overdue", sections[0].title);
  EXPECT_EQ("Today", sections[1].title);
  EXPECT_EQ("Thu, Oct 22", sections[2].title);
  EXPECT_EQ((std::vector<std::string>{"Dentist"}), titles(s, sections[2]));
}

TEST(WaveformViews, InboxAndListBuckets) {
  const Snapshot s = load();
  const auto inbox = taskSections(s, TaskScope::Inbox, TODAY);
  ASSERT_EQ(3u, inbox.size());
  EXPECT_EQ("Overdue", inbox[0].title);
  EXPECT_EQ("Next 7 days", inbox[1].title);
  EXPECT_EQ("No date", inbox[2].title);
  const auto errands = taskSections(s, TaskScope::List, TODAY, "errands");
  ASSERT_EQ(1u, errands.size());
  EXPECT_EQ((std::vector<std::string>{"Buy milk"}), titles(s, errands[0]));
  EXPECT_EQ(3, openTaskCount(s, ""));
  EXPECT_EQ(1, openTaskCount(s, "errands"));
}

TEST(WaveformViews, SubtasksAndSubtitle) {
  const Snapshot s = load();
  EXPECT_EQ(2u, subtasksOf(s, "milk").size());
  const auto c = countSubtasks(s, "milk");
  EXPECT_EQ(1, c.done);
  EXPECT_EQ(2, c.total);
  EXPECT_EQ("High \xC2\xB7 Today, 5:00 PM \xC2\xB7 Errands \xC2\xB7 Weekly",
            taskSubtitle(s, s.tasks[0], TODAY, true, true, true));
  EXPECT_EQ("High \xC2\xB7 17:00 \xC2\xB7 Weekly", taskSubtitle(s, s.tasks[0], TODAY, false, false, false));
}

TEST(WaveformViews, HabitDays) {
  const Snapshot s = load();
  const HabitDay water = habitDay(s, s.habits[0], TODAY);
  EXPECT_EQ(3, water.count);
  EXPECT_FALSE(water.done);
  EXPECT_TRUE(water.scheduled);
  // Gym on Mon/Wed/Fri (bits 0, 2, 4); today is Saturday.
  EXPECT_FALSE(habitDay(s, s.habits[1], TODAY).scheduled);
  EXPECT_TRUE(habitDay(s, s.habits[1], TODAY - 1).scheduled);
  // Week starts Sunday the 11th (20737): runs on the 11th, 12th and 15th.
  EXPECT_EQ(3, habitDay(s, s.habits[2], TODAY).doneThisWeek);
  EXPECT_EQ(1, nextHabitCount(0, 1));
  EXPECT_EQ(0, nextHabitCount(1, 1));
  EXPECT_EQ(4, nextHabitCount(3, 8));
}

TEST(WaveformOutbox, CompleteThenReopenCancelsOut) {
  Snapshot s = load();
  std::vector<Op> outbox;
  recordOp(s, outbox, op("o1", OpType::Complete, "milk", NOON));
  EXPECT_TRUE(findTask(s, "milk")->done);
  EXPECT_EQ(1u, outbox.size());
  recordOp(s, outbox, op("o2", OpType::Reopen, "milk", NOON + 1000));
  EXPECT_FALSE(findTask(s, "milk")->done);
  EXPECT_TRUE(outbox.empty());
}

TEST(WaveformOutbox, HabitKeepsLatestCountPerDay) {
  Snapshot s = load();
  std::vector<Op> outbox;
  Op a = op("h1", OpType::HabitCount, "water", NOON);
  a.day = TODAY;
  a.count = 4;
  recordOp(s, outbox, a);
  Op b = a;
  b.id = "h2";
  b.count = 5;
  recordOp(s, outbox, b);
  Op other = a;
  other.id = "h3";
  other.day = TODAY - 1;
  recordOp(s, outbox, other);
  ASSERT_EQ(2u, outbox.size());
  EXPECT_EQ("h2", outbox[0].id);
  EXPECT_EQ(5, habitDay(s, s.habits[0], TODAY).count);
}

TEST(WaveformOutbox, AddShowsLocallyAndRoundTrips) {
  Snapshot s = load();
  std::vector<Op> outbox;
  Op add = op("a1", OpType::Add, "new-task", NOON);
  add.text = "Call mom tomorrow 5pm";
  add.day = TODAY;
  recordOp(s, outbox, add);
  Op done = op("a2", OpType::Complete, "new-task", NOON + 5);
  recordOp(s, outbox, done);
  const Task* t = findTask(s, "new-task");
  ASSERT_NE(nullptr, t);
  EXPECT_TRUE(t->local);
  EXPECT_TRUE(t->done);
  EXPECT_EQ(2u, outbox.size());

  const std::string json = serializeOps(outbox);
  std::vector<Op> back;
  std::string error;
  ASSERT_TRUE(parseOps(json.data(), json.size(), back, error)) << error;
  ASSERT_EQ(2u, back.size());
  EXPECT_EQ(OpType::Add, back[0].type);
  EXPECT_EQ("Call mom tomorrow 5pm", back[0].text);
  EXPECT_EQ(TODAY, back[0].day);
  EXPECT_TRUE(back[0].listId.empty());
  EXPECT_EQ(NOON, back[0].at);

  const std::string body = syncRequestBody(outbox, NOON + 10);
  EXPECT_NE(std::string::npos, body.find("\"deviceTime\":" + std::to_string(NOON + 10)));
  EXPECT_NE(std::string::npos, body.find("\"list\":null"));
  EXPECT_NE(std::string::npos, body.find("\"type\":\"complete\""));

  dropProcessed(outbox, {"a1"});
  ASSERT_EQ(1u, outbox.size());
  EXPECT_EQ("a2", outbox[0].id);
}

TEST(WaveformIds, Uuid4Format) {
  const std::string id = makeId(counter);
  ASSERT_EQ(36u, id.size());
  EXPECT_EQ('-', id[8]);
  EXPECT_EQ('4', id[14]);
  EXPECT_NE(id, makeId(counter));
  EXPECT_TRUE(id[19] == '8' || id[19] == '9' || id[19] == 'a' || id[19] == 'b');
}

TEST(WaveformViews, StickyTasksKeepTheirPlace) {
  Snapshot s = load();
  std::vector<Op> outbox;
  recordOp(s, outbox, op("o1", OpType::Complete, "milk", NOON));
  const std::vector<std::string> sticky{"milk"};
  const auto today = taskSections(s, TaskScope::Today, TODAY, {}, &sticky);
  ASSERT_EQ(3u, today.size());
  EXPECT_EQ("Today", today[1].title);
  EXPECT_EQ((std::vector<std::string>{"Buy milk"}), titles(s, today[1]));
  EXPECT_EQ((std::vector<std::string>{"Water plants"}), titles(s, today[2]));
  // Without the sticky list the completed task moves to Completed.
  const auto plain = taskSections(s, TaskScope::Today, TODAY);
  EXPECT_EQ((std::vector<std::string>{"Buy milk", "Water plants"}), titles(s, plain.back()));
}
