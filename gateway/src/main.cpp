#include <Arduino.h>
#include <EEPROM.h>
#include <Ethernet.h>
#include <SPI.h>
#include <avr/wdt.h>
#include <stdio.h>
#include <BoardConfig.h>
#include <GatewayCore.h>

#if !defined(__AVR_ATmega32U4__)
#error This gateway requires an ATmega32U4 Leonardo
#endif

namespace
{
using namespace gateway_board;
const char kVersion[] = "0.5.2";
#ifndef GATEWAY_MIN_KEY_LENGTH
#define GATEWAY_MIN_KEY_LENGTH 16
#endif
constexpr size_t kMinimumKeyLength = GATEWAY_MIN_KEY_LENGTH;
static_assert(kMinimumKeyLength >= 4 && kMinimumKeyLength <= 32, "Invalid key length policy");
EthernetServer dataServer(kDataPort), adminServer(kAdminPort);
EthernetClient dataClient, adminClient;
gateway::Line usbLine, adminLine;
char adminKey[33] = {};
// One bounded response, shared by USB and TCP. Neither may block the bridge.
char reply[640];
uint16_t replySize = 0, replyOffset = 0;
bool replyUsb = false;
uint32_t replyStarted = 0, adminStarted = 0;
uint32_t tcpRx = 0, tcpTx = 0, uartRx = 0, uartTx = 0;
uint32_t discarded = 0, accepted = 0, rejected = 0, writeErrors = 0;
uint32_t authFailures = 0, adminTimeouts = 0, maxLoopUs = 0;
uint8_t resetCause __attribute__((section(".noinit")));
uint8_t buffer[32];
}

// Disable a watchdog inherited from an earlier application before setup().
void earlyWatchdog() __attribute__((naked, section(".init3"), used));
void earlyWatchdog() { resetCause = MCUSR; MCUSR = 0; wdt_disable(); }

namespace
{
void close(EthernetClient& client)
{
  if (client) { client.setConnectionTimeout(5); client.stop(); }
  client = EthernetClient();
}

void loadKey()
{
  uint8_t record[35];
  for (uint8_t i = 0; i < sizeof(record); ++i) record[i] = EEPROM.read(i + 1);
  uint16_t crc = gateway::crc16(record, 33);
  if (EEPROM.read(0) != 0xA5 || record[32] != 0 ||
      record[33] != uint8_t(crc) || record[34] != uint8_t(crc >> 8)) return;
  memcpy(adminKey, record, 33);
  if (!gateway::validKey(adminKey, kMinimumKeyLength)) adminKey[0] = 0;
}

void storeKey(const char* key)
{
  uint8_t record[35] = {};
  memcpy(record, key, strlen(key));
  uint16_t crc = gateway::crc16(record, 33);
  record[33] = uint8_t(crc); record[34] = uint8_t(crc >> 8);
  EEPROM.update(0, 0); // Interrupted provisioning disables remote management.
  for (uint8_t i = 0; i < sizeof(record); ++i) {
    EEPROM.update(i + 1, record[i]); wdt_reset();
  }
  EEPROM.update(0, 0xA5);
  memcpy(adminKey, record, 33);
  memset(record, 0, sizeof(record));
}

void message(const __FlashStringHelper* value, bool usb)
{
  strncpy_P(reply, reinterpret_cast<PGM_P>(value), sizeof(reply) - 1);
  reply[sizeof(reply) - 1] = 0;
  replySize = strlen(reply); replyOffset = 0; replyUsb = usb; replyStarted = millis();
}

void status(bool usb)
{
  const auto hardware = Ethernet.hardwareStatus();
  const auto link = Ethernet.linkStatus();
  // No raw panel traffic or credential values are ever returned.
  int n = snprintf_P(reply, sizeof(reply), PSTR(
    "Firmware: %s\nBoard: Leonardo ETH\nIP: 192.168.0.160\n"
    "Ethernet hardware: %s\nLink: %s\nMode: UART\nBaud: %lu\n"
    "Data client connected: %u\nTCP RX bytes: %lu\nTCP TX bytes: %lu\n"
    "UART RX bytes: %lu\nUART TX bytes: %lu\nDiscarded UART bytes: %lu\n"
    "Connections: %lu\nRejected connections: %lu\nWrite errors: %lu\n"
    "Auth failures: %lu\nAdmin timeouts: %lu\nManagement configured: %u\n"
    "Maximum loop us: %lu\nReset flags: %u\nUptime seconds: %lu\n"
    "Updates: USB only\nPanel status: not interpreted\n"),
    kVersion,
    hardware == EthernetW5500 ? "W5500" : hardware == EthernetW5100 ? "W5100" :
      hardware == EthernetW5200 ? "W5200" : "not detected",
    link == LinkON ? "up" : link == LinkOFF ? "down" : "unknown",
    static_cast<unsigned long>(kPanelBaud), dataClient.connected() ? 1u : 0u,
    static_cast<unsigned long>(tcpRx), static_cast<unsigned long>(tcpTx),
    static_cast<unsigned long>(uartRx), static_cast<unsigned long>(uartTx),
    static_cast<unsigned long>(discarded), static_cast<unsigned long>(accepted),
    static_cast<unsigned long>(rejected), static_cast<unsigned long>(writeErrors),
    static_cast<unsigned long>(authFailures), static_cast<unsigned long>(adminTimeouts),
    adminKey[0] ? 1u : 0u, static_cast<unsigned long>(maxLoopUs), unsigned(resetCause),
    static_cast<unsigned long>(millis() / 1000));
  replySize = n > 0 ? uint16_t(n < int(sizeof(reply)) ? n : sizeof(reply) - 1) : 0;
  replyOffset = 0; replyUsb = usb; replyStarted = millis();
}

void command(const char* line, bool usb)
{
  const char* cmd = usb ? line : gateway::authenticate(line, adminKey, kMinimumKeyLength);
  if (!cmd) { ++authFailures; message(F("ERROR: Access denied\n"), usb); return; }
  if (!strcmp(cmd, "STATUS")) status(usb);
  else if (!strcmp(cmd, "HELP"))
    message(usb ? F("STATUS\nHELP\nSETKEY <key: printable non-space characters>\n") :
                  F("STATUS\nHELP\n"), usb);
  else if (usb && !strncmp(cmd, "SETKEY ", 7)) {
    if (dataClient.connected()) message(F("ERROR: Stop data client before provisioning\n"), true);
    else if (gateway::validKey(cmd + 7, kMinimumKeyLength)) { storeKey(cmd + 7); message(F("OK: Key stored; value hidden\n"), true); }
    else message(F("ERROR: Key rejected by configured length/character policy\n"), true);
  } else message(F("ERROR: Unknown command\n"), usb);
}

void bridge()
{
  if (dataClient && !dataClient.connected()) close(dataClient);
  EthernetClient incoming = dataServer.accept();
  if (incoming) {
    if (dataClient) { ++rejected; close(incoming); }
    else {
      // Never deliver buffered bytes from a preceding connection as current.
      for (uint8_t i = 0; i < 128 && Serial1.available(); ++i) { Serial1.read(); ++discarded; }
      dataClient = incoming; ++accepted;
    }
  }
  digitalWrite(LED_BUILTIN, dataClient.connected() ? HIGH : LOW);
  if (!dataClient) {
    for (uint8_t i = 0; i < 128 && Serial1.available(); ++i) { Serial1.read(); ++discarded; }
    return;
  }
  // No parsing or invented panel commands: only the existing client's bytes.
  for (uint8_t i = 0; i < sizeof(buffer) && dataClient.available() && Serial1.availableForWrite() > 0; ++i) {
    int c = dataClient.read();
    if (c < 0) break;
    ++tcpRx; Serial1.write(uint8_t(c)); ++uartTx;
  }
  int room = dataClient.availableForWrite();
  uint8_t n = 0;
  while (n < sizeof(buffer) && n < room && Serial1.available()) {
    buffer[n++] = uint8_t(Serial1.read()); ++uartRx;
  }
  if (n) {
    size_t sent = dataClient.write(buffer, n);
    tcpTx += sent;
    if (sent != n) { ++writeErrors; discarded += n - sent; close(dataClient); }
  }
}

void diagnostics()
{
  if (adminClient && !adminClient.connected()) {
    close(adminClient);
    if (replySize && !replyUsb) replySize = 0;
  }
  EthernetClient incoming = adminServer.accept();
  if (incoming) {
    if (adminClient || (replySize && replyUsb)) close(incoming);
    else { adminClient = incoming; adminStarted = millis(); adminLine.reset(); }
  }
  if (adminClient && gateway::expired(millis(), adminStarted, 3000)) {
    ++adminTimeouts; close(adminClient); if (!replyUsb) replySize = 0;
  }
  if (replySize) {
    if (gateway::expired(millis(), replyStarted, 2000)) {
      if (!replyUsb) close(adminClient);
      replySize = 0; return;
    }
    int space = replyUsb ? (Serial ? Serial.availableForWrite() : 0) : adminClient.availableForWrite();
    uint16_t n = replySize - replyOffset;
    if (n > 32) n = 32;
    if (space < int(n)) n = space > 0 ? uint16_t(space) : 0;
    if (n) {
      size_t sent = replyUsb ? Serial.write(reinterpret_cast<uint8_t*>(reply + replyOffset), n) :
                              adminClient.write(reinterpret_cast<uint8_t*>(reply + replyOffset), n);
      replyOffset += sent;
      if (sent != n || replyOffset == replySize) {
        if (!replyUsb) close(adminClient);
        replySize = 0;
      }
    }
    return;
  }
  // Bound work even for clients that send unlimited bytes without a newline.
  for (uint8_t i = 0; i < 32 && adminClient.available(); ++i) {
    auto result = adminLine.feed(char(adminClient.read()));
    if (result != gateway::Line::Pending) {
      if (result == gateway::Line::Complete) command(adminLine.text(), false);
      else message(F("ERROR: Command too long or invalid\n"), false);
      adminLine.reset(); return;
    }
  }
  for (uint8_t i = 0; i < 32 && Serial.available(); ++i) {
    auto result = usbLine.feed(char(Serial.read()));
    if (result != gateway::Line::Pending) {
      if (result == gateway::Line::Complete) command(usbLine.text(), true);
      else message(F("ERROR: Command too long or invalid\n"), true);
      usbLine.reset(); return;
    }
  }
}
}

void setup()
{
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(kSdCs, OUTPUT); digitalWrite(kSdCs, HIGH);
  pinMode(kEthernetCs, OUTPUT); digitalWrite(kEthernetCs, HIGH);
  Serial.begin(115200); // Never wait for a USB host.
  Serial1.begin(kPanelBaud, SERIAL_8N1);
  loadKey();
  Ethernet.init(kEthernetCs);
  uint8_t mac[6]; memcpy(mac, kMac, sizeof(mac));
  Ethernet.begin(mac, IPAddress(kIp), IPAddress(kRouter), IPAddress(kRouter), IPAddress(kSubnet));
  Ethernet.setRetransmissionTimeout(100);
  Ethernet.setRetransmissionCount(2);
  dataServer.begin(); adminServer.begin();
  wdt_enable(WDTO_2S);
}

void loop()
{
  // Caterina's CDC close-at-1200 request arms a short watchdog reset. Do not
  // keep feeding it, or normal future USB uploads can never enter bootloader.
  if (Serial.baud() == 1200 && !Serial.dtr()) return;
  uint32_t started = micros();
  wdt_reset();
  bridge(); diagnostics();
  uint32_t elapsed = micros() - started;
  if (elapsed > maxLoopUs) maxLoopUs = elapsed;
}
