#pragma once

#include <string>
#include <vector>

#include "WaveformUi.h"
#include "activities/UiTabListActivity.h"

// Waveform on the reader: the phone app's tasks and habits, kept offline on
// the SD card and synced with the phone over WiFi (docs/waveform-sync.md).
// Tabs: Today | Upcoming | Habits | Lists. Tap a task to check it off, hold it
// for its subtasks; tap a habit to check in.
class WaveformActivity final : public UiTabListActivity {
 public:
  WaveformActivity(GfxRenderer& renderer, MappedInputManager& mappedInput);

  void onEnter() override;
  void onExit() override;

 private:
  enum Tab : uint8_t { TAB_TODAY, TAB_UPCOMING, TAB_HABITS, TAB_LISTS, TAB_COUNT };
  static constexpr freeink::ui::ActionId ACTION_BACK = ACTION_TAB_USER;
  static constexpr freeink::ui::ActionId ACTION_ADD = ACTION_BACK + 1;
  static constexpr freeink::ui::ActionId ACTION_SYNC = ACTION_ADD + 1;

  int listCount() const override { return rows.size(); }
  int tabCount() const override { return TAB_COUNT; }
  int activeTab() const override { return tab; }
  const char* tabLabel(int index) const override;
  void onTabAction(int index) override;
  void stepTab(int direction) override;
  bool handleButtons() override;
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  void drawChrome() override {}
  void drawFooter() override;

  void switchTo(int newTab);
  void rebuildRows();
  void openTask(const std::string& taskId);
  void openList(waveform::RowKind kind, const std::string& listId);
  void openAdd();
  void openSync();
  void swallowHeldReleases();

  static void backAction(const freeink::ui::ActionEvent&, void* user);
  static void addAction(const freeink::ui::ActionEvent&, void* user);
  static void syncAction(const freeink::ui::ActionEvent&, void* user);

  int tab = TAB_TODAY;
  int32_t today = 0;
  waveform::Rows rows;
  // Tasks toggled during this visit stay where they were (see taskSections).
  std::vector<std::string> sticky;
  std::string emptyMessage;
  std::string status;
  bool lockConfirmRelease = false;
  bool lockBackRelease = false;
};
