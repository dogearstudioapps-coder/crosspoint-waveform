#pragma once

#include <cstdint>
#include <string>

namespace waveform {

constexpr uint16_t SYNC_PORT = 8765;

struct HttpResult {
  int status = -1;  // -1 = no connection / incomplete response
  std::string body;
};

// Plain-HTTP client for the Waveform phone app (docs/waveform-sync.md). Blocking;
// call from an activity's loop with the "working" screen already painted.
class SyncClient {
 public:
  // Tries the saved address, the WiFi gateway (the phone on its own hotspot),
  // then an mDNS query for _waveform._tcp. On success `host` is "ip:port".
  bool locatePhone(const std::string& savedHost, std::string& host, std::string& phoneName);

  HttpResult startPairing(const std::string& host, const std::string& deviceId, const std::string& deviceName,
                          const std::string& code);
  HttpResult pollPairing(const std::string& host, const std::string& pairId);
  HttpResult sync(const std::string& host, const std::string& token, const std::string& body);

 private:
  bool probe(const std::string& host, std::string& phoneName);
  HttpResult request(const char* method, const std::string& host, const std::string& path, const std::string& body,
                     const std::string& token, uint32_t timeoutMs);
};

}  // namespace waveform
