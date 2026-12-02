#include "WaveformSyncActivity.h"

#include <ArduinoJson.h>
#include <BoardConfig.h>
#include <GfxRenderer.h>
#include <HalMemory.h>
#include <Logging.h>
#include <WiFi.h>
#include <esp_random.h>

#include <cstdio>
#include <utility>
#include <vector>

#include "MappedInputManager.h"
#include "SilentRestart.h"
#include "activities/network/WifiSelectionActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "network/WifiPowerSaveGuard.h"
#include "waveform/WaveformStore.h"

using waveform::Store;

namespace {
constexpr unsigned long POLL_MS = 2000;
// The phone drops a pairing request after 2 minutes; give it a little longer.
constexpr unsigned long PAIR_WAIT_MS = 130000;
constexpr unsigned long DONE_SHOW_MS = 1500;

const char* deviceName() { return BoardConfig::isX4Pro() ? "X4 Pro" : "CrossPoint reader"; }

// Greedy word wrap for the centred status text.
std::vector<std::string> wrap(const GfxRenderer& renderer, const int fontId, const std::string& text,
                              const int maxWidth) {
  std::vector<std::string> lines;
  std::string line;
  size_t pos = 0;
  while (pos < text.size()) {
    size_t end = text.find(' ', pos);
    if (end == std::string::npos) end = text.size();
    const std::string word = text.substr(pos, end - pos);
    const std::string candidate = line.empty() ? word : line + " " + word;
    if (!line.empty() && renderer.getTextWidth(fontId, candidate.c_str()) > maxWidth) {
      lines.push_back(line);
      line = word;
    } else {
      line = candidate;
    }
    pos = end + 1;
  }
  if (!line.empty()) lines.push_back(line);
  return lines;
}
}  // namespace

void WaveformSyncActivity::onEnter() {
  Activity::onEnter();
  if (!Store::instance().loaded()) Store::instance().load();
  if (WiFi.status() == WL_CONNECTED) {
    state = State::Finding;
    requestUpdate();
    return;
  }
  state = State::Wifi;
  wifiStartedHere = true;
  startActivityForResult(std::make_unique<WifiSelectionActivity>(renderer, mappedInput),
                         [this](const ActivityResult& result) {
                           if (result.isCancelled) {
                             ActivityResult cancelled;
                             cancelled.isCancelled = true;
                             setResult(std::move(cancelled));
                             finish();
                             return;
                           }
                           state = State::Finding;
                         });
}

void WaveformSyncActivity::onExit() {
  Activity::onExit();
  if (!wifiStartedHere || WiFi.getMode() == WIFI_MODE_NULL) return;
  if (HalMemory::getPsramHeap().totalBytes > 0) {
    // PSRAM boards keep enough heap after a WiFi session: switch the radio off
    // and stay on the Waveform screen.
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
  } else {
    // Tight boards reboot to clear WiFi heap fragmentation, like other WiFi screens.
    WiFi.disconnect(false);
    delay(30);
    silentRestart();
  }
}

void WaveformSyncActivity::loop() {
  using Button = MappedInputManager::Button;
  switch (state) {
    case State::Wifi:
      return;
    case State::Finding:
      requestUpdateAndWait();
      find();
      return;
    case State::PairStart:
      requestUpdateAndWait();
      startPairing();
      return;
    case State::PairWait:
      if (mappedInput.wasReleased(Button::Back)) {
        finish();
        return;
      }
      if (millis() >= nextPoll) pollPairing();
      return;
    case State::Syncing:
      requestUpdateAndWait();
      sync();
      return;
    case State::Done:
      if (mappedInput.wasReleased(Button::Back) || mappedInput.wasReleased(Button::Confirm) ||
          millis() - doneAt >= DONE_SHOW_MS) {
        finish();
      }
      return;
    case State::Failed: {
      if (mappedInput.wasReleased(Button::Back)) {
        finish();
        return;
      }
      int x = 0;
      int y = 0;
      if (mappedInput.wasReleased(Button::Confirm) || mappedInput.wasScreenTapped(x, y)) {
        state = State::Finding;
        requestUpdate();
      }
      return;
    }
  }
}

void WaveformSyncActivity::fail(const char* title, std::string detail) {
  LOG_INF("WAVE", "Sync stopped: %s (%s)", title, detail.c_str());
  failTitle = title;
  message = std::move(detail);
  state = State::Failed;
  requestUpdate();
}

void WaveformSyncActivity::find() {
  if (WiFi.status() != WL_CONNECTED) {
    fail("Not connected to WiFi", "Join your phone's hotspot, then try again.");
    return;
  }
  WifiPowerSaveGuard psGuard;
  Store& store = Store::instance();
  if (!client.locatePhone(store.host(), host, phoneName)) {
    fail("Can't find Waveform on your phone",
         "Open Waveform on the phone and keep it on screen. This reader must be on the phone's hotspot or the same "
         "WiFi.");
    return;
  }
  store.setHost(host);
  state = store.token().empty() ? State::PairStart : State::Syncing;
  requestUpdate();
}

void WaveformSyncActivity::startPairing() {
  WifiPowerSaveGuard psGuard;
  snprintf(code, sizeof(code), "%04u", static_cast<unsigned>(esp_random() % 10000));
  const waveform::HttpResult r = client.startPairing(host, Store::instance().deviceId(), deviceName(), code);
  JsonDocument doc;
  if (r.status != 200 || deserializeJson(doc, r.body)) {
    fail("Pairing didn't start", r.status < 0 ? "Lost the connection to the phone." : "The phone refused the request.");
    return;
  }
  pairId = doc["pairId"] | "";
  if (pairId.empty()) {
    fail("Pairing didn't start", "The phone sent an unexpected answer.");
    return;
  }
  pairDeadline = millis() + PAIR_WAIT_MS;
  nextPoll = millis() + POLL_MS;
  state = State::PairWait;
  requestUpdate();
}

void WaveformSyncActivity::pollPairing() {
  nextPoll = millis() + POLL_MS;
  if (static_cast<long>(millis() - pairDeadline) > 0) {
    fail("Pairing timed out", "Try again and tap Pair on your phone.");
    return;
  }
  WifiPowerSaveGuard psGuard;
  const waveform::HttpResult r = client.pollPairing(host, pairId);
  if (r.status == 404) {
    fail("Pairing request expired", "Try again and tap Pair on your phone.");
    return;
  }
  if (r.status != 200) return;  // a dropped poll: keep waiting
  JsonDocument doc;
  if (deserializeJson(doc, r.body)) return;
  const std::string answer = doc["state"] | "";
  if (answer == "approved") {
    const std::string token = doc["token"] | "";
    if (token.empty()) {
      fail("Pairing failed", "The phone approved but sent no key.");
      return;
    }
    Store::instance().setToken(token);
    state = State::Syncing;
    requestUpdate();
  } else if (answer == "denied") {
    fail("Pairing declined", "The request was denied on the phone.");
  }
}

void WaveformSyncActivity::sync() {
  WifiPowerSaveGuard psGuard;
  Store& store = Store::instance();
  sending = store.pendingCount();
  const std::string body = waveform::syncRequestBody(store.outbox(), Store::nowMs());
  const waveform::HttpResult r = client.sync(host, store.token(), body);
  if (r.status == 401) {
    // The phone forgot this reader (removed, or the app was reinstalled): pair again.
    store.setToken("");
    state = State::PairStart;
    requestUpdate();
    return;
  }
  if (r.status != 200) {
    fail("Sync failed", r.status < 0 ? "Lost the connection to the phone. Your changes are kept for next time."
                                     : "The phone answered with an error. Your changes are kept for next time.");
    return;
  }
  std::string error;
  if (!store.applySyncResponse(r.body, error)) {
    fail("Sync failed", "Couldn't read the phone's answer: " + error);
    return;
  }
  char buf[64];
  if (sending == 0) {
    snprintf(buf, sizeof(buf), "Up to date with %s.", phoneName.c_str());
  } else {
    snprintf(buf, sizeof(buf), "Sent %u %s to %s.", static_cast<unsigned>(sending), sending == 1 ? "change" : "changes",
             phoneName.c_str());
  }
  message = buf;
  doneAt = millis();
  state = State::Done;
  requestUpdate();
}

void WaveformSyncActivity::render(RenderLock&&) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int width = renderer.getScreenWidth();
  const int height = renderer.getScreenHeight();
  renderer.clearScreen();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, width, metrics.headerHeight}, "Sync with phone");

  const int textWidth = width - 2 * (metrics.contentSidePadding + 16);
  const int lineHeight = renderer.getLineHeight(UI_10_FONT_ID) + 4;
  int y = height / 2 - 60;
  auto title = [&](const char* text) {
    renderer.drawCenteredText(UI_12_FONT_ID, y, text, true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(UI_12_FONT_ID) + 12;
  };
  auto body = [&](const std::string& text) {
    for (const std::string& line : wrap(renderer, UI_10_FONT_ID, text, textWidth)) {
      renderer.drawCenteredText(UI_10_FONT_ID, y, line.c_str());
      y += lineHeight;
    }
  };

  switch (state) {
    case State::Wifi:
    case State::Finding:
      title("Looking for your phone");
      body("Keep Waveform open on the phone's screen.");
      break;
    case State::PairStart:
      title("Contacting your phone");
      break;
    case State::PairWait:
      title("Approve on your phone");
      renderer.drawCenteredText(NOTOSANS_18_FONT_ID, y + 8, code, true, EpdFontFamily::BOLD);
      y += renderer.getLineHeight(NOTOSANS_18_FONT_ID) + 28;
      body("Tap Pair in Waveform on the phone after checking it shows this code.");
      break;
    case State::Syncing: {
      title("Syncing");
      const size_t pending = Store::instance().pendingCount();
      if (pending > 0) {
        char buf[40];
        snprintf(buf, sizeof(buf), "Sending %u %s", static_cast<unsigned>(pending),
                 pending == 1 ? "change" : "changes");
        body(buf);
      }
      break;
    }
    case State::Done:
      title("Synced");
      body(message);
      break;
    case State::Failed:
      title(failTitle);
      body(message);
      y += 12;
      body(mappedInput.hasTouch() ? "Tap to try again." : "Press Select to try again.");
      break;
  }

  if (state == State::Failed || state == State::PairWait || state == State::Done) {
    const auto labels = mappedInput.mapLabels("Back", state == State::Failed ? "Retry" : "", "", "");
    GUI.drawButtonHints(renderer, labels.btn1, labels.btn2, labels.btn3, labels.btn4);
  }
  renderer.displayBuffer();
}
