#pragma once

#include <string>
#include <vector>

#include "WaveformUi.h"
#include "activities/UiListActivity.h"

// One Waveform list (the Inbox or a named list), or one task with its subtasks.
// Tap checks a task off; in a list, hold a task to open its subtasks.
class WaveformTaskListActivity final : public UiListActivity {
 public:
  enum class Mode : uint8_t { Inbox, List, Task };

  WaveformTaskListActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, Mode mode, std::string id);

  void onEnter() override;

 private:
  static constexpr freeink::ui::ActionId ACTION_BACK = ACTION_USER;
  static constexpr freeink::ui::ActionId ACTION_ADD = ACTION_BACK + 1;

  int listCount() const override { return rows.size(); }
  void buildScreen(UiScreen& screen) override;
  void activateIndex(int index) override;
  void onRowLongPress(int index) override;
  bool handleButtons() override;
  void drawChrome() override {}
  void drawFooter() override;

  void rebuildRows();
  void openTask(const std::string& taskId);
  void openAdd();
  void swallowHeldReleases();
  bool canAdd() const { return mode != Mode::Task; }

  static void backAction(const freeink::ui::ActionEvent&, void* user);
  static void addAction(const freeink::ui::ActionEvent&, void* user);

  const Mode mode;
  const std::string id;
  std::string title;
  std::string emptyMessage;
  std::string status;
  int32_t today = 0;
  waveform::Rows rows;
  std::vector<std::string> sticky;
  bool lockConfirmRelease = false;
  bool lockBackRelease = false;
};
