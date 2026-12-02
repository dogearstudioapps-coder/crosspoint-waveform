#include "WaveformUi.h"

#include <FreeInkUIIcon.h>
#include <GfxRenderer.h>

#include <cstdio>
#include <utility>

#include "CrossPointSettings.h"
#include "MappedInputManager.h"
#include "components/UITheme.h"
#include "components/icons/headerIcons.h"
#include "components/icons/listIcons.h"
#include "components/icons/waveformIcons.h"
#include "fontIds.h"
#include "waveform/WaveformStore.h"

namespace fui = freeink::ui;

namespace waveform {

void Rows::clear() {
  rows.clear();
  listItems.clear();
}

void Rows::add(const RowKind kind, std::string id, std::string label, std::string subtitle, std::string value,
               std::string heading, const fui::BitmapRef icon) {
  Row row;
  row.ref = {kind, std::move(id)};
  row.label = std::move(label);
  row.subtitle = std::move(subtitle);
  row.value = std::move(value);
  row.heading = std::move(heading);
  row.icon = icon;
  rows.push_back(std::move(row));
}

void Rows::finish() {
  listItems.clear();
  listItems.reserve(rows.size());
  for (size_t i = 0; i < rows.size(); ++i) {
    const Row& row = rows[i];
    fui::ListItem item;
    item.label = row.label.c_str();
    item.subtitle = row.subtitle.empty() ? nullptr : row.subtitle.c_str();
    item.value = row.value.empty() ? nullptr : row.value.c_str();
    item.sectionHeading = row.heading.empty() ? nullptr : row.heading.c_str();
    item.icon = row.icon;
    item.actionValue = static_cast<int16_t>(i);
    listItems.push_back(item);
  }
}

bool use12HourClock() { return SETTINGS.clockFormat == 1; }

void addTaskRow(Rows& rows, const Snapshot& s, const Task& task, const int32_t today, const bool showList,
                const bool showDay, std::string heading) {
  const SubtaskCount sub = countSubtasks(s, task.id);
  std::string value;
  if (sub.total > 0) {
    char buf[12];
    snprintf(buf, sizeof(buf), "%u/%u", unsigned{sub.done}, unsigned{sub.total});
    value = buf;
  }
  rows.add(RowKind::Task, task.id, task.title, taskSubtitle(s, task, today, showList, showDay, use12HourClock()),
           std::move(value), std::move(heading), BaseTheme::checkboxIcon(task.done));
}

void addTaskSections(Rows& rows, const Snapshot& s, const std::vector<Section>& sections, const int32_t today,
                     const bool showList) {
  for (const Section& section : sections) {
    // Under "Today"/"Tomorrow"/a weekday the heading already names the day.
    const bool showDay = section.overdue || section.title == "Later" || section.title == "Next 7 days";
    bool first = true;
    for (const uint16_t index : section.tasks) {
      addTaskRow(rows, s, s.tasks[index], today, showList, showDay, first ? section.title : std::string());
      first = false;
    }
  }
}

std::string habitSubtitle(const Habit& h, const HabitDay& d) {
  char buf[64];
  if (h.schedule == SCHEDULE_WEEKLY) {
    if (h.target > 1) {
      snprintf(buf, sizeof(buf), "%u of %u this week \xC2\xB7 %u of %u today", unsigned{d.doneThisWeek},
               unsigned{h.perWeek}, unsigned{d.count}, unsigned{h.target});
    } else {
      snprintf(buf, sizeof(buf), "%u of %u this week", unsigned{d.doneThisWeek}, unsigned{h.perWeek});
    }
    return buf;
  }
  if (!d.scheduled) return "Not scheduled today";
  if (h.target > 1) {
    snprintf(buf, sizeof(buf), "%u of %u today", unsigned{d.count}, unsigned{h.target});
    return buf;
  }
  return d.done ? "Done today" : "";
}

std::string syncStatus(const Store& store) {
  std::string out;
  const int64_t last = store.lastSyncAt();
  const int64_t now = Store::nowMs();
  if (!store.snapshot().valid) {
    out = "Not synced yet";
  } else if (last <= 0 || now <= 0 || now < last) {
    out = "Synced";
  } else {
    const int64_t minutes = (now - last) / 60000;
    char buf[32];
    if (minutes < 1) {
      snprintf(buf, sizeof(buf), "Synced just now");
    } else if (minutes < 60) {
      snprintf(buf, sizeof(buf), "Synced %d min ago", static_cast<int>(minutes));
    } else if (minutes < 48 * 60) {
      snprintf(buf, sizeof(buf), "Synced %d h ago", static_cast<int>(minutes / 60));
    } else {
      snprintf(buf, sizeof(buf), "Synced %d days ago", static_cast<int>(minutes / (24 * 60)));
    }
    out = buf;
  }
  const size_t pending = store.pendingCount();
  if (pending > 0) {
    char buf[32];
    snprintf(buf, sizeof(buf), " \xC2\xB7 %u %s to send", static_cast<unsigned>(pending),
             pending == 1 ? "change" : "changes");
    out += buf;
  }
  return out;
}

void buildHeader(UiAppHost::UiScreen& screen, const GfxRenderer& renderer, const MappedInputManager& input,
                 const char* title, const fui::ActionId back, const fui::ActionId add, const fui::ActionId sync) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const auto& theme = screen.theme();
  fui::HeaderProps header;
  header.title = title;
  header.titleText = theme.titleText;
  header.titleText.align = theme.headerTitleAlign;
  header.sidePadding = theme.headerSidePadding;
  header.minTouchSize = theme.minTouchSize;
  header.styles = theme.popup;
  if (header.styles.normal.border.kind == fui::PaintKind::None && theme.headerUnderline > 0) {
    header.styles.normal.border = fui::Paint::solid(fui::Color::Black);
    header.styles.normal.borderWidth = theme.headerUnderline;
  }
  header.trailingStyles = fui::plainStyles(fui::Paint::solid(fui::Color::Black));
  header.borderEdges = fui::EdgeBottom;
  GUI.applyHeaderStatus(renderer, header);
  if (input.hasTouch()) {
    if (back != fui::NO_ACTION) {
      header.leadingIcon = fui::bitmapFromIcon(icon_header_back_32);
      header.leadingAction = back;
    }
    if (sync != fui::NO_ACTION) {
      header.trailingIcon = fui::bitmapFromIcon(icon_refresh_cw_32);
      header.trailingAction = sync;
    }
    if (add != fui::NO_ACTION) {
      if (sync != fui::NO_ACTION) {
        header.trailingAdjacentIcon = fui::bitmapFromIcon(icon_wave_plus_32);
        header.trailingAdjacentAction = add;
      } else {
        header.trailingIcon = fui::bitmapFromIcon(icon_wave_plus_32);
        header.trailingAction = add;
      }
    }
  }
  const auto frameRect = screen.frame().screen();
  const fui::Rect band = BaseTheme::headerBand(renderer,
                                               fui::Rect{frameRect.x, static_cast<int16_t>(metrics.topPadding),
                                                         frameRect.width, static_cast<int16_t>(metrics.headerHeight)},
                                               header);
  fui::header(screen.frame(), band, header);
}

int statusLineReserve(const GfxRenderer& renderer) { return renderer.getLineHeight(SMALL_FONT_ID) + 6; }

void drawStatusLine(const GfxRenderer& renderer, const std::string& text) {
  if (text.empty()) return;
  const auto& metrics = UITheme::getInstance().getMetrics();
  const Rect area = UITheme::getContentArea(renderer);
  const int x = area.x + metrics.contentSidePadding;
  const int y = area.y + area.height - metrics.buttonHintsHeight - renderer.getLineHeight(SMALL_FONT_ID);
  const std::string fitted =
      renderer.truncatedText(SMALL_FONT_ID, text.c_str(), area.width - 2 * metrics.contentSidePadding);
  renderer.drawText(SMALL_FONT_ID, x, y, fitted.c_str(), true);
}

}  // namespace waveform
