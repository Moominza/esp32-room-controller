#include <Arduino.h>

// =====================================================
// PARADOX ETHERNET GATEWAY
// Version 0.4.0
// Arduino Leonardo ETH / ATmega32U4 / W5500
// =====================================================

#include <SPI.h>
#include <Ethernet.h>
#include <string.h>
#include <stdlib.h>

#if !defined(__AVR_ATmega32U4__)
#error Select Arduino Leonardo or Leonardo ETH
#endif

// ---------------- CONFIGURATION ----------------

const char VERSION[] = "0.4.0";

// IMPORTANT: Use your existing management password.
const char ADMIN_KEY[] = "CHANGE_ME";

byte mac[] = {
  0x02, 0x50, 0x50, 0x00, 0x00, 0x01
};

IPAddress ip(192, 168, 0, 160);
IPAddress gateway(192, 168, 0, 3);
IPAddress subnet(255, 255, 255, 0);

const uint16_t PAI_PORT = 10001;
const uint16_t ADMIN_PORT = 10002;

const byte ETH_CS = 10;
const byte SD_CS = 4;

unsigned long baudRate = 9600;

// Leonardo hardware UART
#define PANEL_SERIAL Serial1

// Independent native USB serial
#define DEBUG_SERIAL Serial

// ---------------- OPERATING MODES ----------------

enum GatewayMode {
  MODE_UART,
  MODE_ECHO
};

GatewayMode mode = MODE_UART;

bool traceEnabled = false;

// ---------------- ETHERNET ----------------

EthernetServer paiServer(PAI_PORT);
EthernetServer adminServer(ADMIN_PORT);

EthernetClient paiClient;
EthernetClient adminClient;

// ---------------- DIAGNOSTICS ----------------

uint32_t tcpRxBytes = 0;
uint32_t tcpTxBytes = 0;
uint32_t uartTxBytes = 0;
uint32_t uartRxBytes = 0;

uint32_t connections = 0;
uint32_t rejectedConnections = 0;
uint32_t writeErrors = 0;
uint32_t traceDropped = 0;

uint8_t buffer[64];

char adminBuffer[96];
byte adminLength = 0;

unsigned long adminStarted = 0;

// ---------------- USB HEX TRACE ----------------

// Best-effort USB diagnostics.
// Never wait for the USB Serial Monitor.

void tracePacket(char direction,
                 const uint8_t *data,
                 size_t length)
{
  if (!traceEnabled || !DEBUG_SERIAL)
    return;

  const char hex[] = "0123456789ABCDEF";

  while (length > 0)
  {
    char line[40];

    size_t n = length > 12 ? 12 : length;
    size_t pos = 0;

    line[pos++] = direction;
    line[pos++] = ':';
    line[pos++] = ' ';

    for (size_t i = 0; i < n; i++)
    {
      line[pos++] = hex[data[i] >> 4];
      line[pos++] = hex[data[i] & 0x0F];

      if (i < n - 1)
        line[pos++] = ' ';
    }

    line[pos++] = '\n';

    if (DEBUG_SERIAL.availableForWrite() >= pos)
    {
      DEBUG_SERIAL.write(
        (const uint8_t *)line, pos
      );
    }
    else
    {
      traceDropped += n;
    }

    data += n;
    length -= n;
  }
}

// ---------------- CLIENT MANAGEMENT ----------------

void closeClient(EthernetClient &c)
{
  if (c)
  {
    c.setConnectionTimeout(150);
    c.stop();
  }

  c = EthernetClient();
}

void cleanupClients()
{
  if (paiClient && !paiClient.connected())
    closeClient(paiClient);

  if (adminClient && !adminClient.connected())
    closeClient(adminClient);
}

void acceptClients()
{
  EthernetClient incoming = paiServer.accept();

  if (incoming)
  {
    incoming.setConnectionTimeout(150);

    if (!paiClient)
    {
      paiClient = incoming;
      connections++;
    }
    else
    {
      rejectedConnections++;
      incoming.stop();
    }
  }

  EthernetClient adminIncoming =
    adminServer.accept();

  if (adminIncoming)
  {
    adminIncoming.setConnectionTimeout(150);

    if (!adminClient)
    {
      adminClient = adminIncoming;
      adminLength = 0;
      adminStarted = millis();
    }
    else
    {
      adminIncoming.stop();
    }
  }
}

// ---------------- TCP TRANSMISSION ----------------

bool sendToTCP(const uint8_t *data, size_t length)
{
  if (!paiClient || !paiClient.connected())
    return false;

  size_t sent = paiClient.write(data, length);

  tcpTxBytes += sent;

  if (sent != length)
  {
    writeErrors++;
    closeClient(paiClient);
    return false;
  }

  return true;
}

// ---------------- GATEWAY ----------------

void serviceGateway()
{
  bool connected =
    paiClient && paiClient.connected();

  digitalWrite(LED_BUILTIN,
               connected ? HIGH : LOW);

  if (!connected)
  {
    // Discard stale data when no client is connected.
    while (PANEL_SERIAL.available())
      PANEL_SERIAL.read();

    return;
  }

  // Internal TCP echo diagnostic.
  if (mode == MODE_ECHO)
  {
    int space = paiClient.availableForWrite();

    if (space <= 0)
      return;

    size_t limit = sizeof(buffer);

    if (space < (int)limit)
      limit = space;

    size_t count = 0;

    while (paiClient.available() &&
           count < limit)
    {
      int value = paiClient.read();

      if (value < 0)
        break;

      buffer[count++] = (uint8_t)value;
      tcpRxBytes++;
    }

    if (count > 0)
      sendToTCP(buffer, count);

    return;
  }

  // ===========================================
  // ETHERNET -> PARADOX
  // ===========================================

  size_t count = 0;

  while (paiClient.available() &&
         PANEL_SERIAL.availableForWrite() > 0 &&
         count < sizeof(buffer))
  {
    int value = paiClient.read();

    if (value < 0)
      break;

    tcpRxBytes++;

    PANEL_SERIAL.write((uint8_t)value);

    uartTxBytes++;

    buffer[count++] = (uint8_t)value;
  }

  if (count > 0)
    tracePacket('T', buffer, count);

  // ===========================================
  // PARADOX -> ETHERNET
  // ===========================================

  int space = paiClient.availableForWrite();

  if (space <= 0)
    return;

  size_t limit = sizeof(buffer);

  if (space < (int)limit)
    limit = space;

  count = 0;

  while (PANEL_SERIAL.available() &&
         count < limit)
  {
    int value = PANEL_SERIAL.read();

    if (value < 0)
      break;

    buffer[count++] = (uint8_t)value;
    uartRxBytes++;
  }

  if (count > 0)
  {
    sendToTCP(buffer, count);
    tracePacket('R', buffer, count);
  }
}

// ---------------- STATUS REPORT ----------------

void printStatus()
{
  adminClient.print(F("Firmware: "));
  adminClient.println(VERSION);

  adminClient.println(F("Board: Leonardo ETH"));

  adminClient.print(F("IP: "));
  adminClient.println(Ethernet.localIP());

  adminClient.print(F("Ethernet hardware: "));

  switch (Ethernet.hardwareStatus())
  {
    case EthernetW5100:
      adminClient.println(F("W5100"));
      break;

    case EthernetW5200:
      adminClient.println(F("W5200"));
      break;

    case EthernetW5500:
      adminClient.println(F("W5500"));
      break;

    default:
      adminClient.println(F("Not detected"));
      break;
  }

  adminClient.print(F("Mode: "));

  if (mode == MODE_UART)
    adminClient.println(F("UART"));
  else
    adminClient.println(F("ECHO"));

  adminClient.print(F("Baud: "));
  adminClient.println(baudRate);

  adminClient.print(F("PAI connected: "));
  adminClient.println(paiClient.connected() ? 1 : 0);

  adminClient.print(F("TCP RX bytes: "));
  adminClient.println(tcpRxBytes);

  adminClient.print(F("TCP TX bytes: "));
  adminClient.println(tcpTxBytes);

  adminClient.print(F("UART TX bytes: "));
  adminClient.println(uartTxBytes);

  adminClient.print(F("UART RX bytes: "));
  adminClient.println(uartRxBytes);

  adminClient.print(F("Connections: "));
  adminClient.println(connections);

  adminClient.print(F("Rejected connections: "));
  adminClient.println(rejectedConnections);

  adminClient.print(F("Write errors: "));
  adminClient.println(writeErrors);

  adminClient.print(F("USB trace enabled: "));
  adminClient.println(traceEnabled ? 1 : 0);

  adminClient.print(F("Trace dropped bytes: "));
  adminClient.println(traceDropped);

  adminClient.print(F("Uptime seconds: "));
  adminClient.println(millis() / 1000UL);
}

// ---------------- REMOTE COMMANDS ----------------

void executeCommand(char *command)
{
  char *key = strtok(command, " ");
  char *cmd = strtok(NULL, " ");

  if (!key || !cmd ||
      strcmp(ADMIN_KEY, "CHANGE_ME") == 0 ||
      strcmp(key, ADMIN_KEY) != 0)
  {
    adminClient.println(F("ERROR: Access denied"));
    return;
  }

  if (strcmp(cmd, "STATUS") == 0)
  {
    printStatus();
    return;
  }

  if (strcmp(cmd, "HELP") == 0)
  {
    adminClient.println(F("STATUS"));
    adminClient.println(F("ECHO"));
    adminClient.println(F("UART"));
    adminClient.println(F("BAUD 9600"));
    adminClient.println(F("BAUD 19200"));
    adminClient.println(F("BAUD 38400"));
    adminClient.println(F("BAUD 57600"));
    adminClient.println(F("BAUD 115200"));
    adminClient.println(F("TRACE ON"));
    adminClient.println(F("TRACE OFF"));
    adminClient.println(F("CLEAR"));
    return;
  }

  if (strcmp(cmd, "CLEAR") == 0)
  {
    tcpRxBytes = 0;
    tcpTxBytes = 0;
    uartTxBytes = 0;
    uartRxBytes = 0;
    connections = 0;
    rejectedConnections = 0;
    writeErrors = 0;
    traceDropped = 0;

    adminClient.println(F("OK: Counters cleared"));
    return;
  }

  // USB tracing can be changed while PAI is running.

  if (strcmp(cmd, "TRACE") == 0)
  {
    char *value = strtok(NULL, " ");

    if (value && strcmp(value, "ON") == 0)
    {
      traceEnabled = true;
      adminClient.println(F("OK: USB trace enabled"));
    }
    else if (value && strcmp(value, "OFF") == 0)
    {
      traceEnabled = false;
      adminClient.println(F("OK: USB trace disabled"));
    }
    else
    {
      adminClient.println(F("ERROR: Use TRACE ON or OFF"));
    }

    return;
  }

  // Prevent UART configuration changes
  // while a data client is connected.

  if (paiClient && paiClient.connected())
  {
    adminClient.println(F("ERROR: Stop PAI first"));
    return;
  }

  if (strcmp(cmd, "ECHO") == 0)
  {
    mode = MODE_ECHO;

    adminClient.println(F("OK: ECHO mode"));
    return;
  }

  if (strcmp(cmd, "UART") == 0)
  {
    while (PANEL_SERIAL.available())
      PANEL_SERIAL.read();

    mode = MODE_UART;

    adminClient.println(F("OK: UART mode"));
    return;
  }

  if (strcmp(cmd, "BAUD") == 0)
  {
    char *value = strtok(NULL, " ");

    if (!value)
    {
      adminClient.println(F("ERROR: Missing baud rate"));
      return;
    }

    unsigned long newBaud = atol(value);

    if (newBaud != 9600 &&
        newBaud != 19200 &&
        newBaud != 38400 &&
        newBaud != 57600 &&
        newBaud != 115200 &&
        newBaud != 55556 &&   // 55556 on the wire
        newBaud != 57601)
    {
      adminClient.println(F("ERROR: Invalid baud rate"));
      return;
    }

    PANEL_SERIAL.flush();
    PANEL_SERIAL.end();

    baudRate = newBaud;

    PANEL_SERIAL.begin(baudRate, SERIAL_8N1);

    adminClient.print(F("OK: Baud "));
    adminClient.println(baudRate);

    return;
  }

  adminClient.println(F("ERROR: Unknown command"));
}

// ---------------- ADMIN SERVER ----------------

void serviceAdmin()
{
  if (!adminClient)
    return;

  if (millis() - adminStarted > 3000UL)
  {
    closeClient(adminClient);
    return;
  }

  while (adminClient.available())
  {
    int value = adminClient.read();

    if (value < 0)
      break;

    char c = (char)value;

    if (c == '\r')
      continue;

    if (c == '\n')
    {
      adminBuffer[adminLength] = '\0';

      executeCommand(adminBuffer);

      adminLength = 0;

      closeClient(adminClient);
      return;
    }

    if (adminLength < sizeof(adminBuffer) - 1)
    {
      adminBuffer[adminLength++] = c;
    }
    else
    {
      adminClient.println(F("ERROR: Command too long"));
      closeClient(adminClient);
      return;
    }
  }
}

// ---------------- SETUP ----------------

void setup()
{
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);

  // Disable the onboard SD card.
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);

  // W5500 Ethernet chip select.
  pinMode(ETH_CS, OUTPUT);
  digitalWrite(ETH_CS, HIGH);

  Ethernet.init(ETH_CS);

  // Independent USB diagnostics.
  DEBUG_SERIAL.begin(115200);

  // Do NOT wait for USB Serial Monitor.
  // The gateway must operate without a PC.

  // Physical UART connected to Paradox.
  PANEL_SERIAL.begin(baudRate, SERIAL_8N1);

  Ethernet.begin(
    mac,
    ip,
    gateway,
    gateway,
    subnet
  );

  delay(1000);

  paiServer.begin();
  adminServer.begin();

  if (DEBUG_SERIAL)
  {
    DEBUG_SERIAL.println(
      F("Paradox Gateway V0.4.0")
    );

    DEBUG_SERIAL.print(F("IP: "));
    DEBUG_SERIAL.println(Ethernet.localIP());

    DEBUG_SERIAL.println(F("UART: Serial1"));
    DEBUG_SERIAL.println(F("Ready"));
  }
}

// ---------------- MAIN LOOP ----------------

void loop()
{
  cleanupClients();
  acceptClients();

  serviceGateway();
  serviceAdmin();
}
