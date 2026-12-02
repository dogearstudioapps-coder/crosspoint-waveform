#include "WaveformActivity.h"

#include <GfxRenderer.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstdio>

#include "MappedInputManager.h"
#include "WaveformSyncActivity.h"
#include "WaveformTaskListActivity.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "waveform/WaveformStore.h"

namespace fui = freeink::ui;
using waveform::RowKind;
using waveform::Store;

namespace {
constexpr unsigned long HOLD_MS = 700;
constexpr size_t MAX_TASK_TEXT = 200;
const char* const TAB_LABELS[] = {"Today", "Upcoming", "Habits", "Lists"};

}  // namespace

WaveformActivity::WaveformActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
    : UiTabListActivity("Waveform", renderer, mappedInput, true) {}

void WaveformActivity::onEnter() {
  Store& store = Store::instance();
  if (!store.loaded()) store.load();
  UiTabListActivity::onEnter();
  app.on(ACTION_BACK, &WaveformActivity::backAction, this);
  app.on(ACTION_ADD, &WaveformActivity::addAction, this);
  app.on(ACTION_SYNC, &WaveformActivity::syncAction, this);
  tabPillMaxPad = 12;
  tab = TAB_HABITS;  // Waveform opens on Habits; Today is one tap away.
  sticky.clear();
  rebuildRows();
}

void WaveformActivity::onExit() {
  UiTabListActivity::onExit();
  Store::instance().unload();
}

const char* WaveformActivity::tabLabel(const int index) const {
  return index >= 0 && index < TAB_COUNT ? TAB_LABELS[index] : "";
}

void WaveformActivity::onTabAction(const int index) {
  switchTo(index);
  app.clearTapFlash();
}

void WaveformActivity::stepTab(const int direction) { switchTo((tab + direction + TAB_COUNT) % TAB_COUNT); }

void WaveformActivity::switchTo(const int newTab) {
  if (newTab == tab) return;
  tab = newTab;
  rebuildRows();
  auto& n = activeNav();
  n.selected = 0;
  n.followOnBuild = true;
  requestUpdate();
}

void WaveformActivity::rebuildRows() {
  Store& store = Store::instance();
  const waveform::Snapshot& s = store.snapshot();
  today = store.today();
  rows.clear();
  emptyMessage.clear();

  // Button-only boards cannot reach the header buttons, so the actions are rows.
  if (!mappedInput.hasTouch()) {
    rows.add(RowKind::Sync, "", "Sync with phone", waveform::syncStatus(store));
    if (tab != TAB_HABITS) rows.add(RowKind::Add, "", "Add task");
  }

  if (!s.valid && store.pendingCount() == 0) {
    emptyMessage = "Open Waveform on your phone, then tap Sync.";
  } else {
    switch (tab) {
      case TAB_TODAY:
        waveform::addTaskSections(rows, s, waveform::taskSections(s, waveform::TaskScope::Today, today, {}, &sticky),
                                  today, true);
        emptyMessage = "Nothing due today.";
        break;
      case TAB_UPCOMING:
        waveform::addTaskSections(rows, s, waveform::taskSections(s, waveform::TaskScope::Upcoming, today, {}, &sticky),
                                  today, true);
        emptyMessage = "Nothing due in the next 7 days.";
        break;
      case TAB_HABITS: {
        // Due today first, then habits scheduled on other weekdays.
        for (const bool wantScheduled : {true, false}) {
          bool first = true;
          for (const waveform::Habit& h : s.habits) {
            const waveform::HabitDay d = waveform::habitDay(s, h, today);
            if (d.scheduled != wantScheduled) continue;
            std::string heading;
            if (first) heading = wantScheduled ? "Today" : "Other days";
            first = false;
            rows.add(RowKind::Habit, h.id, h.name, waveform::habitSubtitle(h, d), {}, std::move(heading),
                     BaseTheme::checkboxIcon(d.done));
          }
        }
        emptyMessage = "No habits yet. Add them in Waveform on your phone.";
        break;
      }
      case TAB_LISTS: {
        char count[8];
        snprintf(count, sizeof(count), "%u", unsigned{waveform::openTaskCount(s, "")});
        rows.add(RowKind::Inbox, "", "Inbox", {}, count);
        for (const waveform::TaskList& l : s.lists) {
          snprintf(count, sizeof(count), "%u", unsigned{waveform::openTaskCount(s, l.id)});
          rows.add(RowKind::List, l.id, l.name, {}, count);
        }
        break;
      }
      default:
        break;
    }
  }
  rows.finish();
  status = waveform::syncStatus(store);
}

void WaveformActivity::activateIndex(const int index) {
  if (index < 0 || index >= rows.size()) return;
  const waveform::RowRef ref = rows.ref(index);
  Store& store = Store::instance();
  switch (ref.kind) {
    case RowKind::Task:
      store.toggleTask(ref.id);
      if (std::find(sticky.begin(), sticky.end(), ref.id) == sticky.end()) sticky.push_back(ref.id);
      rebuildRows();
      requestUpdate();
      break;
    case RowKind::Habit: {
      const waveform::Snapshot& s = store.snapshot();
      for (const waveform::Habit& h : s.habits) {
        if (h.id != ref.id) continue;
        const waveform::HabitDay d = waveform::habitDay(s, h, today);
        store.setHabitCount(h.id, today, waveform::nextHabitCount(d.count, h.target));
        break;
      }
      rebuildRows();
      requestUpdate();
      break;
    }
    case RowKind::Inbox:
    case RowKind::List:
      app.clearTapFlash();
      openList(ref.kind, ref.id);
      break;
    case RowKind::Sync:
      app.clearTapFlash();
      openSync();
      break;
    case RowKind::Add:
      app.clearTapFlash();
      openAdd();
      break;
  }
}

void WaveformActivity::onRowLongPress(const int index) {
  if (index < 0 || index >= rows.size() || rows.ref(index).kind != RowKind::Task) return;
  app.clearTapFlash();
  openTask(rows.ref(index).id);
}

bool WaveformActivity::handleButtons() {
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
    const int row = ringPos() - 1;
    if (row >= 0 && row < rows.size() && rows.ref(row).kind == RowKind::Task) openTask(rows.ref(row).id);
    return true;
  }
  if (mappedInput.wasReleased(Button::Confirm)) {
    if (ringPos() == 0) {
      stepTab(1);
    } else {
      activateIndex(ringPos() - 1);
    }
    return true;
  }
  return false;
}

void WaveformActivity::buildScreen(UiScreen& screen) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  waveform::buildHeader(screen, renderer, mappedInput, "Waveform", ACTION_BACK,
                        tab == TAB_HABITS ? fui::NO_ACTION : ACTION_ADD, ACTION_SYNC);
  const Rect area = UITheme::getContentArea(renderer);
  const auto bottomInset = static_cast<int16_t>(renderer.getScreenHeight() - area.y - area.height);
  screen.setContentMarginFromScreen(fui::Insets{
      static_cast<int16_t>(metrics.topPadding + metrics.headerHeight), 0,
      static_cast<int16_t>(bottomInset + metrics.buttonHintsHeight + waveform::statusLineReserve(renderer)), 0});
  buildTabBar(screen);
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
  props.labelText.maxLines = 2;
  syncTabListViewport(screen, props);
  screen.list(props);
}

void WaveformActivity::drawFooter() {
  waveform::drawStatusLine(renderer, status);
  const int row = ringPos() - 1;
  const char* confirm = "Select";
  if (row < 0) {
    confirm = "Next tab";
  } else if (row < rows.size()) {
    const RowKind kind = rows.ref(row).kind;
    if (kind == RowKind::Task || kind == RowKind::Habit) confirm = "Check";
  }
  const auto labels = mappedInput.mapLabels("Back", confirm, "Up", "Down");
  GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
}

void WaveformActivity::swallowHeldReleases() {
  lockConfirmRelease = mappedInput.isPressed(MappedInputManager::Button::Confirm);
  lockBackRelease = mappedInput.isPressed(MappedInputManager::Button::Back);
}

void WaveformActivity::openTask(const std::string& taskId) {
  auto child =
      makeUniqueNoThrow<WaveformTaskListActivity>(renderer, mappedInput, WaveformTaskListActivity::Mode::Task, taskId);
  if (!child) {
    LOG_ERR("WAVE", "OOM: task screen");
    return;
  }
  startActivityForResult(std::move(child), [this](const ActivityResult&) {
    swallowHeldReleases();
    rebuildRows();
  });
}

void WaveformActivity::openList(const RowKind kind, const std::string& listId) {
  const auto mode =
      kind == RowKind::Inbox ? WaveformTaskListActivity::Mode::Inbox : WaveformTaskListActivity::Mode::List;
  auto child = makeUniqueNoThrow<WaveformTaskListActivity>(renderer, mappedInput, mode, listId);
  if (!child) {
    LOG_ERR("WAVE", "OOM: list screen");
    return;
  }
  startActivityForResult(std::move(child), [this](const ActivityResult&) {
    swallowHeldReleases();
    rebuildRows();
  });
}

void WaveformActivity::openAdd() {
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
    // Like the phone: a task added from Today is due today unless its text says otherwise.
    Store::instance().addTask(text, "", tab == TAB_TODAY ? today : waveform::NO_DAY);
    rebuildRows();
  });
}

void WaveformActivity::openSync() {
  auto sync = makeUniqueNoThrow<WaveformSyncActivity>(renderer, mappedInput);
  if (!sync) {
    LOG_ERR("WAVE", "OOM: sync screen");
    return;
  }
  startActivityForResult(std::move(sync), [this](const ActivityResult&) {
    swallowHeldReleases();
    sticky.clear();
    rebuildRows();
  });
}

void WaveformActivity::backAction(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<WaveformActivity*>(user);
  self->app.clearTapFlash();
  self->finish();
}

void WaveformActivity::addAction(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<WaveformActivity*>(user);
  self->app.clearTapFlash();
  self->openAdd();
}

void WaveformActivity::syncAction(const fui::ActionEvent&, void* user) {
  auto* self = static_cast<WaveformActivity*>(user);
  self->app.clearTapFlash();
  self->openSync();
}
