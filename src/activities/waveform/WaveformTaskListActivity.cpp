#include "WaveformTaskListActivity.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <utility>

#include "MappedInputManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "waveform/WaveformStore.h"

namespace fui = freeink::ui;
using waveform::RowKind;
using waveform::Store;

namespace {
constexpr unsigned long HOLD_MS = 700;
constexpr size_t MAX_TASK_TEXT = 200;
}  // namespace

WaveformTaskListActivity::WaveformTaskListActivity(GfxRenderer& renderer, MappedInputManager& mappedInput,
                                                   const Mode mode, std::string id)
    : UiListActivity("WaveformList", renderer, mappedInput, true), mode(mode), id(std::move(id)) {}

void WaveformTaskListActivity::onEnter() {
  UiListActivity::onEnter();
  app.on(ACTION_BACK, &WaveformTaskListActivity::backAction, this);
  app.on(ACTION_ADD, &WaveformTaskListActivity::addAction, this);
  rebuildRows();
}

void WaveformTaskListActivity::rebuildRows() {
  Store& store = Store::instance();
  const waveform::Snapshot& s = store.snapshot();
  today = store.today();
  rows.clear();
  emptyMessage.clear();

  switch (mode) {
    case Mode::Inbox:
      title = "Inbox";
      if (!mappedInput.hasTouch()) rows.add(RowKind::Add, "", "Add task");
      waveform::addTaskSections(rows, s, waveform::taskSections(s, waveform::TaskScope::Inbox, today, {}, &sticky),
                                today, false);
      emptyMessage = "The Inbox is empty.";
      break;
    case Mode::List: {
      const waveform::TaskList* list = waveform::findList(s, id);
      title = list ? list->name : "List";
      if (!mappedInput.hasTouch()) rows.add(RowKind::Add, "", "Add task");
      waveform::addTaskSections(rows, s, waveform::taskSections(s, waveform::TaskScope::List, today, id, &sticky),
                                today, false);
      emptyMessage = "No open tasks in this list.";
      break;
    }
    case Mode::Task: {
      title = "Task";
      const waveform::Task* task = waveform::findTask(s, id);
      if (!task) {
        emptyMessage = "This task is no longer in Waveform.";
        break;
      }
      waveform::addTaskRow(rows, s, *task, today, true, true);
      bool first = true;
      for (const uint16_t index : waveform::subtasksOf(s, id)) {
        waveform::addTaskRow(rows, s, s.tasks[index], today, false, true, first ? "Subtasks" : "");
        first = false;
      }
      break;
    }
  }
  rows.finish();
  status = waveform::syncStatus(store);
}

void WaveformTaskListActivity::activateIndex(const int index) {
  if (index < 0 || index >= rows.size()) return;
  const waveform::RowRef ref = rows.ref(index);
  if (ref.kind == RowKind::Add) {
    app.clearTapFlash();
    openAdd();
    return;
  }
  if (ref.kind != RowKind::Task) return;
  Store::instance().toggleTask(ref.id);
  if (std::find(sticky.begin(), sticky.end(), ref.id) == sticky.end()) sticky.push_back(ref.id);
  rebuildRows();
  requestUpdate();
}

void WaveformTaskListActivity::onRowLongPress(const int index) {
  // Subtasks have no subtasks of their own; the task screen is one level deep.
  if (mode == Mode::Task || index < 0 || index >= rows.size() || rows.ref(index).kind != RowKind::Task) return;
  app.clearTapFlash();
  openTask(rows.ref(index).id);
}

bool WaveformTaskListActivity::handleButtons() {
  using Button = MappedInputManager::Button;
  if (lockConfirmRelease && mappedInput.wasReleased(Button::Confirm)) {
    lockConfirmRelease = false;
    return true;
  }
  if (lockBackRelease && mappedInput.wasReleased(Button::Back)) {
    lockBackRelease = false;
    return true;
  }
  if (mappedInput.wasReleased(Button::Back)) {
    finish();
    return true;
  }
  if (mappedInput.wasLongPressed(Button::Confirm, HOLD_MS)) {
    onRowLongPress(nav.selected);
    return true;
  }
  if (mappedInput.wasReleased(Button::Confirm)) {
    activateIndex(nav.selected);
    return true;
  }
  return false;
}

void WaveformTaskListActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  waveform::buildHeader(screen, renderer, mappedInput, title.c_str(), ACTION_BACK,
                        canAdd() ? ACTION_ADD : fui::NO_ACTION, fui::NO_ACTION);
  const Rect area = UITheme::getContentArea(renderer);
  const auto bottomInset = static_cast<int16_t>(renderer.getScreenHeight() - area.y - area.height);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
      static_cast<int16_t>(bottomInset + metrics.buttonHintsHeight + waveform::statusLineReserve(renderer)), 0});
  screen.spacer(static_cast<int16_t>(metrics.verticalSpacing));
  if (rows.size() == 0) {
    screen.centeredText(emptyMessage.c_str());
    return;
  }
  fui::ListProps props;
  props.items = rows.items();
  props.count = static_cast<uint16_t>(rows.size());
  props.action = ACTION_ROW;
  props.inputMask = fui::InputTouch | fui::InputLongPress;
  props.valueInset = 8;
  props.labelText = mappedInput.hasTouch() ? screen.theme().bodyText : screen.theme().smallText;
  props.labelText.maxLines = 3;
  syncListViewport(screen, props);
  screen.list(props);
}

void WaveformTaskListActivity::drawFooter() {
  waveform::drawStatusLine(renderer, status);
  const auto labels = mappedInput.mapLabels("Back", "Check", "Up", "Down");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void WaveformTaskListActivity::swallowHeldReleases() {
  lockConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  lockBackRelease = mappedInput.isPressed(MappedInputManager::Button::Back);
}

void WaveformTaskListActivity::openTask(const std::string& taskId) {
  auto child = makeUniqueNoThrow<WaveformTaskListActivity>(renderer, mappedInput, Mode::Task, taskId);
  if (!child) {
    LOG_ERR("WAVE", "OOM: task screen");
    return;
  }
  startActivityForResult(std::move(child), [this](const ActivityResult&) {
    swallowHeldReleases();
    rebuildRows();
  });
}

void WaveformTaskListActivity::openAdd() {
  auto keyboard =
      makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "New task", "", MAX_TASK_TEXT, InputType::Text);
  if (!keyboard) {
    LOG_ERR("WAVE", "OOM: keyboard");
    return;
  }
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    swallowHeldReleases();
    if (result.isCancelled) return;
    const std::string& text = std::get<KeyboardResult>(result.data).text;
    if (text.find_first_not_of(' ') == std::string::npos) return;
    Store::instance().addTask(text, mode == Mode::List ? id : std::string(), waveform::NO_DAY);
    rebuildRows();
  });
}

void WaveformTaskListActivity::backAction(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<WaveformTaskListActivity*>(user);
  self->app.clearTapFlash();
  self->finish();
}

void WaveformTaskListActivity::addAction(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<WaveformTaskListActivity*>(user);
  self->app.clearTapFlash();
  self->openAdd();
}
