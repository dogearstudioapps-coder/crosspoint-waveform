#pragma once

#include <string>

#include "activities/Activity.h"
#include "waveform/WaveformSyncClient.h"

// Connects to WiFi (usually the phone's hotspot), finds the Waveform phone app,
// pairs once, then sends queued changes and stores the phone's snapshot.
class WaveformSyncActivity final : public Activity {
 public:
  WaveformSyncActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("WaveformSync", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool preventAutoSleep() override { return state != State::Failed && state != State::Done; }

 private:
  enum class State : uint8_t { Wifi, Finding, PairStart, PairWait, Syncing, Done, Failed };

  void find();
  void startPairing();
  void pollPairing();
  void sync();
  void fail(const char* title, std::string detail);

  State state = State::Wifi;
  waveform::SyncClient client;
  std::string host;
  std::string phoneName;
  std::string pairId;
  char code[8] = {};
  unsigned long pairDeadline = 0;
  unsigned long nextPoll = 0;
  unsigned long doneAt = 0;
  size_t sending = 0;
  const char* failTitle = "";
  std::string message;
  bool wifiStartedHere = false;
};
