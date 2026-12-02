#pragma once

class GfxRenderer;

namespace waveform {

// Draws the habits sleep screen from the copy on the SD card: today's
// check-ins and a two-week strip per habit. Draws nothing and returns false
// before the first sync or when there are no habits. The caller refreshes.
bool drawHabitsSleepScreen(const GfxRenderer& renderer);

}  // namespace waveform
