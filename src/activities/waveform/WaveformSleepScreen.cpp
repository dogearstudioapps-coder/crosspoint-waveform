#include "WaveformSleepScreen.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "WaveformUi.h"
#include "fontIds.h"
#include "waveform/WaveformStore.h"

namespace waveform {

bool drawHabitsSleepScreen(const GfxRenderer& renderer) {
  Store& store = Store::instance();
  const bool wasLoaded = store.loaded();
  if (!wasLoaded) store.load();
  const Snapshot& s = store.snapshot();
  if (!s.valid || s.habits.empty()) {
    if (!wasLoaded) store.unload();
    return false;
  }

  constexpr int MARGIN = 24;
  constexpr int ROW_HEIGHT = 76;
  constexpr int BOX = 24;
  constexpr int CELL = 14;
  constexpr int CELL_STEP = CELL + 4;
  constexpr int STRIP_DAYS = 14;
  const int pageWidth = renderer.getScreenWidth();
  const int pageHeight = renderer.getScreenHeight();
  const int32_t today = store.today();

  // Due today first, then the rest, as on the Habits tab. One pointer per habit.
  std::vector<const Habit*> order;
  order.reserve(s.habits.size());
  int due = 0;
  int done = 0;
  for (const bool wantScheduled : {true, false}) {
    for (const Habit& h : s.habits) {
      const HabitDay d = habitDay(s, h, today);
      if (d.scheduled != wantScheduled) continue;
      order.push_back(&h);
      if (d.scheduled) {
        ++due;
        if (d.done) ++done;
      }
    }
  }

  renderer.clearScreen();
  int y = MARGIN;
  renderer.drawText(UI_12_FONT_ID, MARGIN, y, "Habits", true, EpdFontFamily::BOLD);
  char summary[32];
  snprintf(summary, sizeof(summary), "%d of %d done", done, due);
  renderer.drawText(UI_10_FONT_ID, pageWidth - MARGIN - renderer.getTextWidth(UI_10_FONT_ID, summary),
                    y + (renderer.getLineHeight(UI_12_FONT_ID) - renderer.getLineHeight(UI_10_FONT_ID)) / 2,
                    summary);
  y += renderer.getLineHeight(UI_12_FONT_ID) + 2;
  renderer.drawText(SMALL_FONT_ID, MARGIN, y, dateLabel(today).c_str());
  y += renderer.getLineHeight(SMALL_FONT_ID) + 12;
  renderer.drawLine(MARGIN, y, pageWidth - MARGIN, y, 2, true);
  y += 16;

  const int footerY = pageHeight - MARGIN - renderer.getLineHeight(SMALL_FONT_ID);
  const int maxRows = std::max(1, (footerY - 12 - y) / ROW_HEIGHT);
  const int total = static_cast<int>(order.size());
  const int shown = total > maxRows ? maxRows - 1 : total;  // keep a line for "+N more"
  const int textX = MARGIN + BOX + 14;

  for (int i = 0; i < shown; ++i) {
    const Habit& h = *order[static_cast<size_t>(i)];
    const HabitDay d = habitDay(s, h, today);

    const int boxY = y + 2;
    if (d.done) {
      renderer.fillRect(MARGIN, boxY, BOX, BOX);
      renderer.drawLine(MARGIN + 5, boxY + 12, MARGIN + 10, boxY + 17, 3, false);
      renderer.drawLine(MARGIN + 10, boxY + 17, MARGIN + 19, boxY + 7, 3, false);
    } else {
      renderer.drawRect(MARGIN, boxY, BOX, BOX, d.scheduled ? 2 : 1, true);
    }

    const std::string name = renderer.truncatedText(UI_10_FONT_ID, h.name.c_str(), pageWidth - MARGIN - textX);
    renderer.drawText(UI_10_FONT_ID, textX, y, name.c_str());

    // Oldest day on the left, today on the right with a mark under it.
    const int stripY = y + renderer.getLineHeight(UI_10_FONT_ID) + 8;
    for (int k = 0; k < STRIP_DAYS; ++k) {
      const HabitDay cell = habitDay(s, h, today - (STRIP_DAYS - 1 - k));
      const int x = textX + k * CELL_STEP;
      if (cell.done) {
        renderer.fillRect(x, stripY, CELL, CELL);
      } else if (cell.count > 0) {
        renderer.drawRect(x, stripY, CELL, CELL);
        renderer.fillRect(x, stripY + CELL / 2, CELL, CELL - CELL / 2);
      } else if (cell.scheduled) {
        renderer.drawRect(x, stripY, CELL, CELL);
      } else {
        renderer.fillRect(x + CELL / 2 - 1, stripY + CELL / 2 - 1, 2, 2);
      }
    }
    renderer.fillRect(textX + (STRIP_DAYS - 1) * CELL_STEP, stripY + CELL + 3, CELL, 2);

    const int subX = textX + STRIP_DAYS * CELL_STEP + 8;
    const std::string sub = habitSubtitle(h, d);
    if (!sub.empty() && subX < pageWidth - MARGIN) {
      const std::string fitted = renderer.truncatedText(SMALL_FONT_ID, sub.c_str(), pageWidth - MARGIN - subX);
      renderer.drawText(SMALL_FONT_ID, subX, stripY + (CELL - renderer.getLineHeight(SMALL_FONT_ID)) / 2,
                        fitted.c_str());
    }
    y += ROW_HEIGHT;
  }

  if (shown < total) {
    char more[32];
    snprintf(more, sizeof(more), "+%d more habits", total - shown);
    renderer.drawText(SMALL_FONT_ID, textX, y, more);
  }

  const std::string footer = std::string(tr(STR_SLEEPING)) + " \xC2\xB7 " + syncStatus(store);
  renderer.drawCenteredText(SMALL_FONT_ID, footerY, footer.c_str());

  if (!wasLoaded) store.unload();
  return true;
}

}  // namespace waveform
