#include "HomeSpan.h"
#include <WiFiUdp.h>
#include <WebServer.h>
#include <mbedtls/md.h>
#include <lwip/etharp.h>
#include <lwip/tcpip.h>
#include "secrets.h"

static const int ARP_WAIT_MS = 700;
static const int MAX_MISSES = 3;
static const unsigned long CHECK_MS = 5000;
static const unsigned long SETTLE_MS = 120000;
static const unsigned long OFF_WAIT_MS = 60000;
static const int KEEPALIVE_MS = 2000;

WebServer server(8080);
volatile bool offRequested = false;
unsigned long offAt = 0;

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

bool pcOn() {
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

struct PcSwitch : Service::Switch {
  SpanCharacteristic *power = new Characteristic::On();
  unsigned long lastCheck = 0;
  int misses = MAX_MISSES;

  boolean update() override {
    if (power->getNewVal()) {
      offRequested = false;
      wake();
    } else {
      offRequested = true;
      offAt = millis();
    }
    return true;
  }

  void loop() override {
    if (offRequested && millis() - offAt > OFF_WAIT_MS) offRequested = false;
    if (millis() - lastCheck < CHECK_MS || WiFi.status() != WL_CONNECTED) return;
    lastCheck = millis();
    bool answers = pcOn();
    if (WiFi.status() != WL_CONNECTED) return;
    misses = answers ? 0 : min(misses + 1, MAX_MISSES);
    bool on = misses < MAX_MISSES;
    if (!on) offRequested = false;
    if (power->timeVal() >= SETTLE_MS && on != power->getVal()) power->setVal(on);
  }
};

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

void online(int count) {
  WiFi.setSleep(false);
  Serial.println(WiFi.localIP());
  if (count > 1) return;
  server.on("/off", [] {
    if (server.client().remoteIP() != PC_IP) return server.send(403, "text/plain", "");
    String n = server.arg("n");
    if (n.length() < 16 || n.length() > 64) return server.send(400, "text/plain", "");
    String flag = offRequested ? "1" : "0";
    server.send(200, "text/plain", flag + sign(n + flag));
  });
  server.begin();
  xTaskCreate(background, "background", 4096, nullptr, 1, nullptr);
}

void setup() {
  Serial.begin(115200);
  homeSpan.setWifiCredentials(WIFI_SSID, WIFI_PASS);
  homeSpan.setPairingCode(PAIRING_CODE);
  homeSpan.setConnectionCallback(online);
  homeSpan.begin(Category::Switches, "PC Switch");
  new SpanAccessory();
  new Service::AccessoryInformation();
  new Characteristic::Identify();
  new Characteristic::Name("PC");
  new PcSwitch();
}

void loop() {
  homeSpan.poll();
}
