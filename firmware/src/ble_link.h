// Bluetooth LE link to the host: the same newline-delimited JSON as USB, over
// the Nordic UART Service. Pairing is required: the display shows a passkey
// that is typed on the computer, and only an authenticated link is listened to
// (a host can put data on screen and receives the shake gestures).
#pragma once
#include <Arduino.h>
#include <BLEDevice.h>
#include <BLESecurity.h>
#include <BLEServer.h>
#include <esp_mac.h>
#include <freertos/stream_buffer.h>

namespace ble {

static const char *SERVICE = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
static const char *RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";  // host -> display
static const char *TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";  // display -> host

static char name[16];                  // "tokenbox-xxxx"
static volatile bool linked = false;   // connected, encrypted and authenticated
static volatile uint32_t passkey = 0;  // non-zero while pairing: show it
static volatile bool connected = false;
static volatile bool advertising = false;
static bool allowed = false;  // off while a USB host is talking
static volatile uint32_t connectedAt = 0;
static volatile uint16_t conn = 0, mtu = 23;
static BLEServer *server;
static BLECharacteristic *tx;
static StreamBufferHandle_t rxBuf;

class ServerCb : public BLEServerCallbacks {
  void onConnect(BLEServer *, ble_gap_conn_desc *d) override {
    conn = d->conn_handle;
    mtu = 23;
    connectedAt = millis();
    connected = true;
    advertising = false;
  }
  void onDisconnect(BLEServer *, ble_gap_conn_desc *) override {
    connected = linked = advertising = false;
    passkey = 0;
  }
  void onMtuChanged(BLEServer *, ble_gap_conn_desc *, uint16_t m) override { mtu = m; }
};

class SecurityCb : public BLESecurityCallbacks {
  void onPassKeyNotify(uint32_t key) override { passkey = key; }
  void onAuthenticationComplete(ble_gap_conn_desc *d) override {
    passkey = 0;
    linked = d->sec_state.encrypted && d->sec_state.authenticated;
    if (!linked) server->disconnect(d->conn_handle);
  }
};

class RxCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic *c) override {
    if (linked) xStreamBufferSend(rxBuf, c->getData(), c->getLength(), pdMS_TO_TICKS(200));
  }
};

static void begin() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_BT);
  snprintf(name, sizeof name, "tokenbox-%02x%02x", mac[4], mac[5]);
  rxBuf = xStreamBufferCreate(8192, 1);

  BLEDevice::init(name);
  BLEDevice::setMTU(517);
  BLESecurity *sec = new BLESecurity();
  sec->setPassKey(false);  // random, new for every pairing
  sec->regenPassKeyOnConnect(true);
  sec->setCapability(ESP_IO_CAP_OUT);
  sec->setAuthenticationMode(true, true, true);  // bond, passkey, secure connections
  BLEDevice::setSecurityCallbacks(new SecurityCb());

  server = BLEDevice::createServer();
  server->setCallbacks(new ServerCb());
  server->advertiseOnDisconnect(false);  // poll() decides
  BLEService *svc = server->createService(SERVICE);
  BLECharacteristic *rx = svc->createCharacteristic(
      RX, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_ENC |
              BLECharacteristic::PROPERTY_WRITE_AUTHEN);
  rx->setCallbacks(new RxCb());
  tx = svc->createCharacteristic(TX, BLECharacteristic::PROPERTY_NOTIFY);
  svc->start();
  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE);
  adv->setScanResponse(true);  // the name does not fit next to the 128-bit UUID
}

// Advertise only when allowed. Also drops a peer that connected but never
// finished pairing, so it cannot keep the real host out (a minute is allowed
// for typing the passkey).
static void poll(bool allow) {
  static uint32_t droppedAt = 0;
  allowed = allow;
  if (connected) {
    bool stale = !linked && millis() - connectedAt > 60000;
    if ((!allowed || stale) && millis() - droppedAt > 1000) {
      droppedAt = millis();
      server->disconnect(conn);
    }
  } else if (allowed != advertising) {
    advertising = allowed;
    if (allowed) BLEDevice::startAdvertising();
    else BLEDevice::stopAdvertising();
  }
}

static int read() {
  uint8_t c;
  return xStreamBufferReceive(rxBuf, &c, 1, 0) == 1 ? c : -1;
}

static void send(const char *s) {
  if (!linked) return;
  size_t len = strlen(s), max = mtu - 3;
  for (size_t i = 0; i < len; i += max) {
    tx->setValue((uint8_t *)s + i, min(max, len - i));
    tx->notify();
  }
}

}  // namespace ble
