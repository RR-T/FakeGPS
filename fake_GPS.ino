#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <WiFiManager.h>
#include <ESP8266mDNS.h>
#include <LittleFS.h>
#include <DoubleResetDetector.h>
#include <time.h>

#include "Config.h"
#include "TimeClient.h"
#include "WebPortal.h"

#define PIR_PIN D5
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
ESP8266WebServer server(80);
DoubleResetDetector drd(DRD_TIMEOUT, DRD_ADDRESS);

bool blanked = false;
int pirPinState = 0;
unsigned long lastMotionMs = 0;
unsigned long lastNmeaMs = 0;
unsigned long nextNmeaDueMs = 0;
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

void saveWmCallback()
{
  shouldSaveWmConfig = true;
}

void requestWifiPortal()
{
  if (!LittleFS.begin())
    LittleFS.begin();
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
      strncpy(cfg.portalPassword, v, sizeof(cfg.portalPassword) - 1);
      cfg.portalPassword[sizeof(cfg.portalPassword) - 1] = '\0';
    }
  }
  if (paramHostname)
  {
    const char *v = paramHostname->getValue();
    if (v && v[0])
    {
      strncpy(cfg.hostname, v, sizeof(cfg.hostname) - 1);
      cfg.hostname[sizeof(cfg.hostname) - 1] = '\0';
      for (char *p = cfg.hostname; *p; ++p)
      {
        if (*p >= 'A' && *p <= 'Z')
          *p = *p - 'A' + 'a';
      }
    }
  }
  if (paramTimezone)
  {
    const char *v = paramTimezone->getValue();
    if (v && v[0])
    {
      strncpy(cfg.timezone, v, sizeof(cfg.timezone) - 1);
      cfg.timezone[sizeof(cfg.timezone) - 1] = '\0';
    }
  }
}

bool connectWifi()
{
  WiFiManager wifiManager;
  wifiManager.setDebugOutput(true);
  wifiManager.setConfigPortalTimeout(180);
  wifiManager.setMinimumSignalQuality(8);
  wifiManager.setRemoveDuplicateAPs(true);
  wifiManager.setTitle("NixieClock");
  wifiManager.setCustomHeadElement(WM_HEAD_CSS);
  wifiManager.setSaveConfigCallback(saveWmCallback);

  paramPassword = new WiFiManagerParameter("portalPassword", "Portal password", cfg.portalPassword, 32);
  paramHostname = new WiFiManagerParameter("hostname", "Hostname (mDNS)", cfg.hostname, 32);
  paramTimezone = new WiFiManagerParameter("timezone", "Timezone (ip or IANA)", cfg.timezone, 64);
  wifiManager.addParameter(paramPassword);
  wifiManager.addParameter(paramHostname);
  wifiManager.addParameter(paramTimezone);

  bool forcePortal = consumeForcePortalFlag() || drd.detectDoubleReset();
  bool ok = false;

  if (forcePortal)
  {
    Serial.println(F("Starting config portal (forced)"));
    // Open SoftAP (no PSK)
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

  delete paramPassword;
  delete paramHostname;
  delete paramTimezone;
  paramPassword = paramHostname = paramTimezone = nullptr;

  drd.stop();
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

  digitalWrite(LED_BUILTIN, HIGH);
  delay(40);
  digitalWrite(LED_BUILTIN, LOW);
}

void emitRealNmea()
{
  if (!timeClient.hasTime())
    return;
  time_t t = (time_t)timeClient.GetCurrentTime();
  struct tm *tmtime = gmtime(&t);
  emitNmeaSentence(tmtime->tm_hour, tmtime->tm_min, tmtime->tm_sec,
                   tmtime->tm_mday, tmtime->tm_mon + 1, tmtime->tm_year % 100);
}

void emitBlankNmea()
{
  int mday = 1, mon = 1, yearYY = 0;
  if (timeClient.hasTime())
  {
    time_t t = (time_t)timeClient.GetCurrentTime();
    struct tm *tmtime = gmtime(&t);
    mday = tmtime->tm_mday;
    mon = tmtime->tm_mon + 1;
    yearYY = tmtime->tm_year % 100;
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

static void maybeEmitNmea()
{
  unsigned long now = millis();
  timeClient.GetCurrentTime();

  if (!timeClient.hasTime() && !blanked)
    return;

  bool due = firstNmea || (now >= nextNmeaDueMs);
  if (!due)
    return;

  if (blanked)
    emitBlankNmea();
  else
    emitRealNmea();

  firstNmea = false;

  // Aim for top of next minute of the displayed clock time
  if (blanked)
  {
    nextNmeaDueMs = now + 60000UL;
  }
  else
  {
    time_t t = (time_t)timeClient.GetCurrentTime();
    struct tm *tmtime = gmtime(&t);
    int sec = tmtime->tm_sec;
    unsigned long waitMs = (60UL - (unsigned long)sec) * 1000UL;
    if (waitMs < 500UL)
      waitMs = 60000UL;
    nextNmeaDueMs = now + waitMs;
  }
}

void setup()
{
  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, HIGH);
  pinMode(PIR_PIN, INPUT);
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println(F("NixieClock FakeGPS"));

  if (!LittleFS.begin())
  {
    Serial.println(F("Formatting LittleFS..."));
    LittleFS.format();
    LittleFS.begin();
  }

  configLoad(cfg);
  timeClient.Setup();
  timeClient.setTimezone(cfg.timezone);
  timeClient.setAskFrequency(cfg.syncIntervalMs);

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
  Serial1.begin(9600);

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
  webPortalBegin(server, portalRt);

  lastMotionMs = millis();
  timeClient.forceSync();
  digitalWrite(LED_BUILTIN, LOW);
}

void loop()
{
  drd.loop();
  webPortalHandle(server);
  MDNS.update();
  updatePirAndBlanking();
  maybeEmitNmea();

  if (timeClient.hasTime() && timeClient.lastSyncOk())
  {
    // LED off when healthy; on when stale > sync interval * 2
    unsigned long age = millis() - timeClient.lastSyncMillis();
    if (age > (cfg.syncIntervalMs * 2UL))
      digitalWrite(LED_BUILTIN, HIGH);
  }

  delay(10);
}
