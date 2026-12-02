#pragma once

#include <string>
#include <vector>

#include "components/UiAppHost.h"
#include "waveform/WaveformModel.h"

class GfxRenderer;
class MappedInputManager;

namespace waveform {

class Store;

enum class RowKind : uint8_t { Task, Habit, Inbox, List, Sync, Add };

struct RowRef {
  RowKind kind = RowKind::Task;
  std::string id;
};

// Activity-owned row cache for a FreeInkUI list. Rows are collected with
// add(), then finish() points the ListItems at the stored strings; nothing is
// allocated again until the next rebuild, so repaints stay allocation-free.
class Rows {
 public:
  void clear();
  void add(RowKind kind, std::string id, std::string label, std::string subtitle = {}, std::string value = {},
           std::string heading = {}, freeink::ui::BitmapRef icon = {});
  void finish();

  int size() const { return static_cast<int>(listItems.size()); }
  const RowRef& ref(int index) const { return rows[static_cast<size_t>(index)].ref; }
  const freeink::ui::ListItem* items() const { return listItems.data(); }

 private:
  struct Row {
    RowRef ref;
    std::string label;
    std::string subtitle;
    std::string value;
    std::string heading;
    freeink::ui::BitmapRef icon{};
  };
  std::vector<Row> rows;
  std::vector<freeink::ui::ListItem> listItems;
};

bool use12HourClock();

// One row per task, with the first row of each section carrying its heading.
// Overdue rows name their day; rows under a day heading show only the time.
void addTaskSections(Rows& rows, const Snapshot& s, const std::vector<Section>& sections, int32_t today, bool showList);
void addTaskRow(Rows& rows, const Snapshot& s, const Task& task, int32_t today, bool showList, bool showDay,
                std::string heading = {});

// "2 of 3 today", "4 of 5 this week", "Not scheduled today".
std::string habitSubtitle(const Habit& h, const HabitDay& d);

// "Synced 5 min ago · 2 changes to send".
std::string syncStatus(const Store& store);

// Header band with back and, on touch boards, the add and sync buttons.
// Pass freeink::ui::NO_ACTION to leave a button out.
void buildHeader(UiAppHost::UiScreen& screen, const GfxRenderer& renderer, const MappedInputManager& input,
                 const char* title, freeink::ui::ActionId back, freeink::ui::ActionId add, freeink::ui::ActionId sync);

// Space below the list for the status line, and the line itself.
int statusLineReserve(const GfxRenderer& renderer);
void drawStatusLine(const GfxRenderer& renderer, const std::string& text);

}  // namespace waveform
