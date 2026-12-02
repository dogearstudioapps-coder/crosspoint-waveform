#include "WaveformSyncClient.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <Logging.h>
#include <SecureHttpClient.h>
#include <WiFi.h>

#include <cstdio>

namespace waveform {

namespace {
constexpr uint32_t PROBE_TIMEOUT_MS = 2500;
constexpr uint32_t PAIR_TIMEOUT_MS = 5000;
constexpr uint32_t SYNC_TIMEOUT_MS = 20000;

std::string hostFor(const IPAddress& ip) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%u.%u.%u.%u:%u", ip[0], ip[1], ip[2], ip[3], SYNC_PORT);
  return buf;
}
}  // namespace

HttpResult SyncClient::request(const char* method, const std::string& host, const std::string& path,
                               const std::string& body, const std::string& token, const uint32_t timeoutMs) {
  HttpResult result;
  freeink::SecureHttpClient http;
  http.setTimeout(timeoutMs);
  http.setReuse(false);  // the phone closes every connection
  if (!http.begin("http://" + host + path)) return result;
  http.addHeader("Accept", "application/json");
  if (!token.empty()) http.addHeader("Authorization", "Bearer " + token);
  if (!body.empty()) http.addHeader("Content-Type", "application/json");
  const int status = http.sendRequest(method, body);
  if (status > 0 && http.responseComplete()) {
    result.status = status;
    result.body = http.getString();
  } else if (status > 0) {
    LOG_ERR("WAVE", "%s %s: incomplete response (HTTP %d)", method, path.c_str(), status);
  }
  http.end();
  return result;
}

bool SyncClient::probe(const std::string& host, std::string& phoneName) {
  const HttpResult r = request("GET", host, "/waveform/v1/hello", "", "", PROBE_TIMEOUT_MS);
  if (r.status != 200) return false;
  JsonDocument doc;
  if (deserializeJson(doc, r.body) || std::string(doc["app"] | "") != "waveform") return false;
  phoneName = doc["name"] | "phone";
  return true;
}

bool SyncClient::locatePhone(const std::string& savedHost, std::string& host, std::string& phoneName) {
  if (!savedHost.empty() && probe(savedHost, phoneName)) {
    host = savedHost;
    return true;
  }

  const IPAddress gateway = WiFi.gatewayIP();
  if (gateway != IPAddress(0, 0, 0, 0)) {
    const std::string candidate = hostFor(gateway);
    if (candidate != savedHost && probe(candidate, phoneName)) {
      host = candidate;
      return true;
    }
  }

  // Same home WiFi: Waveform advertises itself over mDNS while it is open.
  bool found = false;
  if (MDNS.begin("crosspoint-waveform")) {
    const int n = MDNS.queryService("waveform", "tcp");
    for (int i = 0; i < n && !found; ++i) {
      char candidate[24];
      const IPAddress ip = MDNS.address(i);
      snprintf(candidate, sizeof(candidate), "%u.%u.%u.%u:%u", ip[0], ip[1], ip[2], ip[3], MDNS.port(i));
      if (probe(candidate, phoneName)) {
        host = candidate;
        found = true;
      }
    }
    MDNS.end();
  }
  if (!found) LOG_INF("WAVE", "Phone not found (gateway %s)", WiFi.gatewayIP().toString().c_str());
  return found;
}

HttpResult SyncClient::startPairing(const std::string& host, const std::string& deviceId, const std::string& deviceName,
                                    const std::string& code) {
  JsonDocument doc;
  doc["deviceId"] = deviceId;
  doc["deviceName"] = deviceName;
  doc["code"] = code;
  std::string body;
  serializeJson(doc, body);
  return request("POST", host, "/waveform/v1/pair", body, "", PAIR_TIMEOUT_MS);
}

HttpResult SyncClient::pollPairing(const std::string& host, const std::string& pairId) {
  return request("GET", host, "/waveform/v1/pair/" + pairId, "", "", PAIR_TIMEOUT_MS);
}

HttpResult SyncClient::sync(const std::string& host, const std::string& token, const std::string& body) {
  return request("POST", host, "/waveform/v1/sync", body, token, SYNC_TIMEOUT_MS);
}

}  // namespace waveform
