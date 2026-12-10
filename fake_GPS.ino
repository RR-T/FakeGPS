#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <WiFiManager.h>
#include <ESPmDNS.h>
#include <LittleFS.h>
// ESP_DoubleResetDetector (khoih-prog): keeps its flag in LittleFS on ESP32
#define ESP_DRD_USE_LITTLEFS true
#define ESP_DRD_USE_SPIFFS false
#define ESP_DRD_USE_EEPROM false
#define DOUBLERESETDETECTOR_DEBUG false
#include <ESP_DoubleResetDetector.h>
#include <time.h>

#include "BoardPins.h"
#include "Version.h"
#include "Config.h"
#include "TimeClient.h"
#include "WebPortal.h"

#define DRD_TIMEOUT 10
#define DRD_ADDRESS 0
#define WM_AP_NAME "NixieClock-AP"

static const char *WM_HEAD_CSS =
  "<style>"
  ":root{--wm-accent:#ff8a1f;--wm-bg:#140f0c;--wm-fg:#f3e6d8}"
  "body{background:var(--wm-bg)!important;color:var(--wm-fg)!important}"
  "h1,h2,.msg{color:var(--wm-accent)!important}"
  "button,.button{background:var(--wm-accent)!important;color:#1a1008!important;border:0!important}"
  "a{color:var(--wm-accent)!important}"
  "</style>";

AppConfig cfg;
TimeClient timeClient;
WebServer server(80);
// Created in setup() after LittleFS is mounted
DoubleResetDetector *drd = nullptr;

bool blanked = false;
int pirPinState = 0;
unsigned long lastMotionMs = 0;
unsigned long lastNmeaMs = 0;
long lastNmeaMinute = -1;     // minute (epoch / 60) of the last timed sentence
bool lastBlankedState = false;
bool firstNmea = true;
bool shouldSaveWmConfig = false;

WiFiManagerParameter *paramPassword = nullptr;
WiFiManagerParameter *paramHostname = nullptr;
WiFiManagerParameter *paramTimezone = nullptr;

void emitNmeaSentence(int hour, int minute, int second, int mday, int mon, int yearYY);
void emitRealNmea();
void emitBlankNmea();
void requestWifiPortal();
void saveWmCallback();
bool connectWifi();
void startMdns();
void restartMdns();
bool mountFs();

void saveWmCallback()
{
  shouldSaveWmConfig = true;
}

bool mountFs()
{
  if (LittleFS.begin(false))
    return true;
  Serial.println(F("LittleFS mount failed, formatting..."));
  return LittleFS.begin(true);
}

void requestWifiPortal()
{
  File f = LittleFS.open("/forceportal", "w");
  if (f)
  {
    f.print("1");
    f.close();
  }
  delay(200);
  ESP.restart();
}

static bool consumeForcePortalFlag()
{
  if (!LittleFS.exists("/forceportal"))
    return false;
  LittleFS.remove("/forceportal");
  return true;
}

void applyWmParamsToConfig()
{
  if (paramPassword)
  {
    const char *v = paramPassword->getValue();
    if (v && v[0])
    {
      if (configPasswordAcceptable(v))
        strlcpy(cfg.portalPassword, v, sizeof(cfg.portalPassword));
      else
        Serial.println(F("Portal password ignored: needs 8-32 chars, not the default"));
    }
  }
  if (paramHostname)
  {
    const char *v = paramHostname->getValue();
    if (v && v[0])
    {
      strlcpy(cfg.hostname, v, sizeof(cfg.hostname));
      for (char *p = cfg.hostname; *p; ++p)
      {
        if (*p >= 'A' && *p <= 'Z')
          *p = *p - 'A' + 'a';
        else if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-'))
          *p = '-';
      }
    }
  }
  if (paramTimezone)
  {
    const char *v = paramTimezone->getValue();
    if (v && v[0])
    {
      strlcpy(cfg.timezone, v, sizeof(cfg.timezone));
    }
  }
}

bool connectWifi()
{
  // Hostname must be set before the STA interface starts
  WiFi.setHostname(cfg.hostname);
  WiFi.mode(WIFI_STA);

  WiFiManager wifiManager;
  wifiManager.setDebugOutput(true);
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setMinimumSignalQuality(8);
  wifiManager.setRemoveDuplicateAPs(true);
  wifiManager.setTitle("NixieClock");
  wifiManager.setCustomHeadElement(WM_HEAD_CSS);
  wifiManager.setSaveConfigCallback(saveWmCallback);
  wifiManager.setHostname(cfg.hostname);

  // Never prefill the password: the setup AP is open, so anyone nearby could read it.
  WiFiManagerParameter pwParam("portalPassword", "Portal password (8-32 chars, blank = keep)", "", 32);
  WiFiManagerParameter hostParam("hostname", "Hostname (mDNS)", cfg.hostname, 32);
  WiFiManagerParameter tzParam("timezone", "Timezone (ip, IANA name or POSIX TZ)", cfg.timezone, 64);
  paramPassword = &pwParam;
  paramHostname = &hostParam;
  paramTimezone = &tzParam;
  wifiManager.addParameter(paramPassword);
  wifiManager.addParameter(paramHostname);
  wifiManager.addParameter(paramTimezone);

  bool forcePortal = consumeForcePortalFlag() || (drd && drd->detectDoubleReset());
  bool ok = false;

  if (forcePortal)
  {
    Serial.println(F("Starting config portal (forced)"));
    ok = wifiManager.startConfigPortal(WM_AP_NAME);
  }
  else
  {
    ok = wifiManager.autoConnect(WM_AP_NAME);
  }

  if (shouldSaveWmConfig)
  {
    applyWmParamsToConfig();
    configSave(cfg);
    shouldSaveWmConfig = false;
  }

  // Parameters are locals; clear the pointers before they go out of scope.
  paramPassword = paramHostname = paramTimezone = nullptr;

  if (drd)
    drd->stop();
  return ok && (WiFi.status() == WL_CONNECTED);
}

void startMdns()
{
  if (MDNS.begin(cfg.hostname))
  {
    MDNS.addService("http", "tcp", 80);
    Serial.print(F("mDNS: http://"));
    Serial.print(cfg.hostname);
    Serial.println(F(".local"));
  }
  else
  {
    Serial.println(F("mDNS failed"));
  }
}

// Called by the portal after the hostname changes. The DHCP hostname only
// changes on the next WiFi connect (reboot).
void restartMdns()
{
  MDNS.end();
  startMdns();
}

void emitNmeaSentence(int hour, int minute, int second, int mday, int mon, int yearYY)
{
  char tstr[128];
  snprintf(tstr, sizeof(tstr),
           "$GPRMC,%02d%02d%02d,A,0000.0000,N,00000.0000,E,0.0,0.0,%02d%02d%02d,0.0,E,S",
           hour, minute, second, mday, mon, yearYY % 100);

  unsigned char cs = 0;
  for (size_t i = 1; tstr[i] != '\0'; i++)
    cs ^= (unsigned char)tstr[i];

  char out[140];
  snprintf(out, sizeof(out), "%s*%02X", tstr, cs);
  Serial.println(out);
  Serial1.println(out);
  lastNmeaMs = millis();

  digitalWrite(LED_BUILTIN, LED_ON);
  delay(40);
  digitalWrite(LED_BUILTIN, LED_OFF);
}

void emitRealNmea()
{
  struct tm lt;
  if (!timeClient.now(lt))
    return;
  emitNmeaSentence(lt.tm_hour, lt.tm_min, lt.tm_sec,
                   lt.tm_mday, lt.tm_mon + 1, lt.tm_year % 100);
}

void emitBlankNmea()
{
  int mday = 1, mon = 1, yearYY = 0;
  struct tm lt;
  if (timeClient.now(lt))
  {
    mday = lt.tm_mday;
    mon = lt.tm_mon + 1;
    yearYY = lt.tm_year % 100;
  }
  emitNmeaSentence(cfg.blankHour, cfg.blankMinute, 0, mday, mon, yearYY);
}

static void updatePirAndBlanking()
{
  pirPinState = digitalRead(PIR_PIN);
  if (pirPinState == HIGH)
    lastMotionMs = millis();

  if (!cfg.pirEnabled)
  {
    blanked = false;
    return;
  }

  if (lastMotionMs == 0)
    lastMotionMs = millis();

  blanked = (millis() - lastMotionMs) > cfg.pirTimeoutMs;
}

// One sentence per minute, sent as soon as the minute rolls over (within one
// loop pass, ~10 ms), carrying the real seconds. Also sent at once when
// blanking starts or stops. Compares minute numbers rather than millis()
// deadlines, so nothing goes wrong when millis() wraps after ~49.7 days.
static void maybeEmitNmea()
{
  bool blankChanged = blanked != lastBlankedState;
  lastBlankedState = blanked;

  if (!timeClient.hasTime())
  {
    // No time yet: only a blank sentence makes sense, once a minute.
    if (blanked && (firstNmea || blankChanged || millis() - lastNmeaMs >= 60000UL))
    {
      emitBlankNmea();
      firstNmea = false;
    }
    return;
  }

  long minute = (long)(time(nullptr) / 60);
  if (minute == lastNmeaMinute && !blankChanged)
    return;
  lastNmeaMinute = minute;
  firstNmea = false;

  if (blanked)
    emitBlankNmea();
  else
    emitRealNmea();
}

void setup()
{
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LED_ON);
  pinMode(PIR_PIN, INPUT);

  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println(F("NixieClock FakeGPS " FW_VERSION " (XIAO ESP32S3 Plus)"));

  if (!mountFs())
  {
    Serial.println(F("LittleFS unavailable"));
  }

  drd = new DoubleResetDetector(DRD_TIMEOUT, DRD_ADDRESS);

  configLoad(cfg);

  if (!connectWifi())
  {
    Serial.println(F("WiFi failed, restarting"));
    delay(3000);
    ESP.restart();
  }

  Serial.print(F("IP: "));
  Serial.println(WiFi.localIP());
  Serial.print(F("RSSI: "));
  Serial.println(WiFi.RSSI());

  startMdns();
  timeClient.begin(cfg.timezone, cfg.syncIntervalMs);

  // USB CDC stays on Serial; NMEA on UART1 TX (see BoardPins.h)
  Serial1.begin(9600, SERIAL_8N1, NMEA_RX_PIN, NMEA_TX_PIN);
  Serial.print(F("NMEA TX GPIO"));
  Serial.println((int)NMEA_TX_PIN);
  Serial.print(F("PIR GPIO"));
  Serial.println((int)PIR_PIN);

  static PortalRuntime portalRt;
  portalRt.cfg = &cfg;
  portalRt.timeClient = &timeClient;
  portalRt.blanked = &blanked;
  portalRt.pirPinState = &pirPinState;
  portalRt.lastMotionMs = &lastMotionMs;
  portalRt.lastNmeaMs = &lastNmeaMs;
  portalRt.emitRealNmea = emitRealNmea;
  portalRt.emitBlankNmea = emitBlankNmea;
  portalRt.requestWifiPortal = requestWifiPortal;
  portalRt.hostnameChanged = restartMdns;
  webPortalBegin(server, portalRt);

  lastMotionMs = millis();
  digitalWrite(LED_BUILTIN, LED_OFF);
}

void loop()
{
  if (drd)
    drd->loop();
  webPortalHandle(server);
  updatePirAndBlanking();
  timeClient.loop();
  maybeEmitNmea();

  // LED lit while there is no usable time or NTP has gone stale.
  // (emitNmeaSentence() also blinks it briefly on each sentence.)
  bool healthy = timeClient.hasTime() && timeClient.lastSyncOk();
  digitalWrite(LED_BUILTIN, healthy ? LED_OFF : LED_ON);

  delay(10);
}
