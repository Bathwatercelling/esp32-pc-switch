#include <WiFi.h>
#include <WiFiUdp.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WebServer.h>
#include <mbedtls/md.h>
#include <lwip/etharp.h>
#include <lwip/tcpip.h>
#include "secrets.h"
#include "ca.h"

static const int ARP_WAIT_MS = 700;
static const int ARP_TRIES = 3;
static const int POLL_SECONDS = 25;
static const int BOOT_WAIT_SECONDS = 90;
static const int OFF_WAIT_SECONDS = 60;
static const int KEEPALIVE_MS = 2000;
static const unsigned long CONFIRM_MIN_MS = 3000;
static const unsigned long CONFIRM_MAX_MS = 30000;

WiFiClientSecure tls;
long long offset = 0;
WebServer server(8080);
volatile bool offRequested = false;
String pending;
unsigned long pendingAt = 0;

void wake() {
  uint8_t packet[102];
  memset(packet, 0xFF, 6);
  for (int i = 1; i <= 16; i++) memcpy(packet + i * 6, PC_MAC, 6);
  WiFiUDP udp;
  for (int i = 0; i < 3; i++) {
    udp.beginPacket(WiFi.broadcastIP(), 9);
    udp.write(packet, sizeof packet);
    udp.endPacket();
    delay(100);
  }
}

bool arpAnswers() {
  ip4_addr_t ip;
  ip.addr = (uint32_t)PC_IP;
  struct eth_addr *mac;
  const ip4_addr_t *found;
  LOCK_TCPIP_CORE();
  etharp_cleanup_netif(netif_default);
  etharp_request(netif_default, &ip);
  UNLOCK_TCPIP_CORE();
  delay(ARP_WAIT_MS);
  LOCK_TCPIP_CORE();
  bool on = etharp_find_addr(netif_default, &ip, &mac, &found) >= 0;
  UNLOCK_TCPIP_CORE();
  return on;
}

void connectWifi() {
  while (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  }
  WiFi.setSleep(false);
}

bool pcOn() {
  for (int misses = 0; misses < ARP_TRIES;) {
    connectWifi();
    if (arpAnswers()) return true;
    if (WiFi.status() == WL_CONNECTED) misses++;
  }
  return false;
}

String api(const char *method, const String &body) {
  connectWifi();
  HTTPClient http;
  http.setReuse(false);
  http.setTimeout((POLL_SECONDS + 10) * 1000);
  if (!http.begin(tls, String("https://api.telegram.org/bot") + BOT_TOKEN + "/" + method)) return "";
  http.addHeader("Content-Type", "application/json");
  String out = http.POST(body) == 200 ? http.getString() : "";
  http.end();
  return out;
}

void say(const char *text, const char *button = nullptr, const char *data = nullptr) {
  JsonDocument d;
  d["chat_id"] = (long long)CHAT_ID;
  d["text"] = text;
  if (button) {
    d["reply_markup"]["inline_keyboard"][0][0]["text"] = button;
    d["reply_markup"]["inline_keyboard"][0][0]["callback_data"] = data;
  }
  String body;
  serializeJson(d, body);
  api("sendMessage", body);
}

void run(const String &text) {
  if (text == "/on") {
    wake();
    if (pcOn()) return say("The PC is already on.");
    say("Wake packet sent, waiting for the PC...");
    for (unsigned long start = millis(); millis() - start < BOOT_WAIT_SECONDS * 1000UL;) {
      if (pcOn()) return say("The PC is on.");
      delay(1000);
    }
    say("The PC did not come up.");
  } else if (text == "/off") {
    if (!pcOn()) return say("The PC is already off.");
    offRequested = true;
    say("Shutting down...");
    bool on = true;
    for (unsigned long start = millis(); on && millis() - start < OFF_WAIT_SECONDS * 1000UL;) {
      delay(1000);
      on = pcOn();
    }
    offRequested = false;
    say(on ? "The PC did not respond." : "The PC is off.");
  }
}

void handle(const String &raw) {
  String text = raw.startsWith("/start ") ? "/" + raw.substring(7) : raw;
  if (text == "/on" || text == "/off") {
    if (text == "/on") say("Turn the PC on? Wait 3 s, then confirm.", "Yes, turn on", "/on");
    else say("Shut the PC down? Unsaved work will be lost. Wait 3 s, then confirm.", "Yes, shut down", "/off");
    pending = text;
    pendingAt = millis();
    return;
  }
  if (text == "/status") return say(pcOn() ? "The PC is on." : "The PC is off.");
  say("/on - turn the PC on\n/off - shut the PC down\n/status - check the PC");
}

void confirm(const char *id, const String &cmd) {
  unsigned long age = millis() - pendingAt;
  bool ok = pending.length() && cmd == pending && age >= CONFIRM_MIN_MS && age <= CONFIRM_MAX_MS;
  JsonDocument d;
  d["callback_query_id"] = id;
  d["text"] = ok ? "Confirmed" : cmd != pending || age > CONFIRM_MAX_MS ? "Expired, send the command again" : "Too fast, wait 3 s";
  String body;
  serializeJson(d, body);
  api("answerCallbackQuery", body);
  if (!ok) return;
  pending = "";
  run(cmd);
}

bool poll(int timeout, bool run) {
  String body = String("{\"offset\":") + offset + ",\"timeout\":" + timeout + ",\"allowed_updates\":[\"message\",\"callback_query\"]}";
  JsonDocument d;
  if (deserializeJson(d, api("getUpdates", body)) || !d["ok"]) return false;
  for (JsonObject u : d["result"].as<JsonArray>()) {
    offset = u["update_id"].as<long long>() + 1;
    if (!run) continue;
    if (u["callback_query"]["from"]["id"].as<long long>() == (long long)CHAT_ID) confirm(u["callback_query"]["id"] | "", u["callback_query"]["data"] | "");
    else if (u["message"]["chat"]["id"].as<long long>() == (long long)CHAT_ID) handle(u["message"]["text"] | "");
  }
  return true;
}

String sign(const String &msg) {
  uint8_t mac[32];
  mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t *)AGENT_KEY, strlen(AGENT_KEY), (const uint8_t *)msg.c_str(), msg.length(), mac);
  String hex;
  char b[3];
  for (uint8_t v : mac) {
    snprintf(b, sizeof b, "%02x", v);
    hex += b;
  }
  return hex;
}

void background(void *) {
  WiFiUDP udp;
  unsigned long last = 0;
  for (;;) {
    server.handleClient();
    if (WiFi.status() == WL_CONNECTED && millis() - last >= KEEPALIVE_MS) {
      last = millis();
      udp.beginPacket(WiFi.gatewayIP(), 9);
      udp.write((uint8_t)0);
      udp.endPacket();
    }
    delay(20);
  }
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);
  connectWifi();
  server.on("/off", [] {
    if (server.client().remoteIP() != PC_IP) return server.send(403, "text/plain", "");
    String n = server.arg("n");
    if (n.length() < 16 || n.length() > 64) return server.send(400, "text/plain", "");
    String flag = offRequested ? "1" : "0";
    server.send(200, "text/plain", flag + sign(n + flag));
  });
  server.begin();
  xTaskCreate(background, "background", 4096, nullptr, 1, nullptr);
  Serial.println(WiFi.localIP());
  tls.setCACert(TELEGRAM_CA);
  offset = -1;
  while (!poll(0, false)) delay(5000);
  if (offset < 0) offset = 0;
  say("PC switch ready.");
}

void loop() {
  if (!poll(POLL_SECONDS, true)) delay(5000);
}
