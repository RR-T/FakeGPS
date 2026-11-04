#include "WebPortal.h"
#include <ESP8266WiFi.h>
#include <string.h>
#include <time.h>

static PortalRuntime *rt = nullptr;
static ESP8266WebServer *srv = nullptr;

const char *portalCss()
{
  return
    ":root{--bg:#140f0c;--fg:#f3e6d8;--muted:#a89078;--accent:#ff8a1f;--line:#3a2c22;--ok:#6dce7a;--bad:#ff6b5a}"
    "*{box-sizing:border-box}body{margin:0;font:15px/1.45 system-ui,sans-serif;background:var(--bg);color:var(--fg)}"
    "header{padding:1rem 1.1rem;border-bottom:1px solid var(--line);background:linear-gradient(180deg,#1d1510,#140f0c)}"
    "h1{margin:0;font-size:1.35rem;letter-spacing:.04em;color:var(--accent)}"
    "h1 span{color:var(--fg);font-weight:500}main{padding:1rem 1.1rem 2rem;max-width:42rem}"
    "section{margin:0 0 1.25rem;padding:0 0 .2rem;border-bottom:1px solid var(--line)}"
    "h2{margin:.2rem 0 .6rem;font-size:.95rem;text-transform:uppercase;letter-spacing:.08em;color:var(--muted)}"
    "label{display:block;margin:.45rem 0 .2rem;color:var(--muted);font-size:.85rem}"
    "input,select,button{font:inherit}input[type=text],input[type=password],input[type=number],select{"
    "width:100%;padding:.45rem .55rem;border:1px solid var(--line);border-radius:4px;background:#1b1410;color:var(--fg)}"
    "button,.btn{display:inline-block;margin:.35rem .35rem .35rem 0;padding:.45rem .8rem;border:0;border-radius:4px;"
    "background:var(--accent);color:#1a1008;font-weight:600;cursor:pointer;text-decoration:none}"
    "button.secondary{background:#2a211a;color:var(--fg);border:1px solid var(--line)}"
    "dl{display:grid;grid-template-columns:9rem 1fr;gap:.25rem .75rem;margin:0 0 .8rem}"
    "dt{color:var(--muted)}dd{margin:0}.ok{color:var(--ok)}.bad{color:var(--bad)}.row{display:flex;flex-wrap:wrap;gap:.4rem;align-items:center}"
    "#msg{min-height:1.2em;margin:.4rem 0;color:var(--accent)}";
}

static bool checkAuth()
{
  if (!rt || !rt->cfg)
    return false;
  if (!srv->authenticate("admin", rt->cfg->portalPassword))
  {
    srv->requestAuthentication();
    return false;
  }
  return true;
}

static String htmlEscape(const String &in)
{
  String out;
  out.reserve(in.length() + 8);
  for (size_t i = 0; i < in.length(); i++)
  {
    char c = in[i];
    if (c == '&') out += F("&amp;");
    else if (c == '<') out += F("&lt;");
    else if (c == '>') out += F("&gt;");
    else if (c == '"') out += F("&quot;");
    else out += c;
  }
  return out;
}

static String formatUptime(unsigned long ms)
{
  unsigned long s = ms / 1000UL;
  unsigned long m = s / 60UL;
  unsigned long h = m / 60UL;
  char buf[32];
  snprintf(buf, sizeof(buf), "%luh %lum %lus", h, m % 60UL, s % 60UL);
  return String(buf);
}

static void handleRoot()
{
  if (!checkAuth())
    return;

  AppConfig &c = *rt->cfg;
  TimeClient &timeClient = *rt->timeClient;
  unsigned long now = millis();
  unsigned long sinceMotion = (rt->lastMotionMs && *rt->lastMotionMs)
                                ? (now - *rt->lastMotionMs) : 0;

  char timeBuf[32] = "-";
  if (timeClient.hasTime())
  {
    time_t t = (time_t)timeClient.GetCurrentTime();
    struct tm *tmtime = gmtime(&t);
    snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d:%02d",
             tmtime->tm_hour, tmtime->tm_min, tmtime->tm_sec);
  }

  String page;
  page.reserve(4500);
  page += F("<!DOCTYPE html><html><head><meta charset=utf-8><meta name=viewport content=\"width=device-width,initial-scale=1\">");
  page += F("<title>NixieClock</title><style>");
  page += portalCss();
  page += F("</style></head><body><header><h1>NixieClock <span>FakeGPS</span></h1></header><main>");
  page += F("<div id=msg></div>");

  page += F("<section><h2>Status</h2><dl>");
  page += F("<dt>Local time</dt><dd id=t>");
  page += timeBuf;
  page += F("</dd><dt>Blanked</dt><dd id=b class=");
  page += (*rt->blanked) ? F("ok") : F("");
  page += F(">");
  page += (*rt->blanked) ? F("yes") : F("no");
  page += F("</dd><dt>Last sync</dt><dd class=");
  page += timeClient.lastSyncOk() ? F("ok") : F("bad");
  page += F(">");
  page += timeClient.lastSyncOk() ? F("ok") : F("fail");
  if (timeClient.lastError()[0])
  {
    page += F(" - ");
    page += htmlEscape(timeClient.lastError());
  }
  page += F("</dd><dt>WiFi</dt><dd>");
  page += htmlEscape(WiFi.SSID());
  page += F(" / ");
  page += WiFi.localIP().toString();
  page += F("</dd><dt>RSSI</dt><dd id=r>");
  page += String(WiFi.RSSI());
  page += F(" dBm</dd><dt>PIR enabled</dt><dd>");
  page += c.pirEnabled ? F("yes") : F("no");
  page += F("</dd><dt>PIR pin</dt><dd id=p>");
  page += (*rt->pirPinState) ? F("HIGH") : F("LOW");
  page += F("</dd><dt>Since motion</dt><dd id=m>");
  page += c.pirEnabled ? formatUptime(sinceMotion) : String(F("n/a"));
  page += F("</dd><dt>Timezone</dt><dd>");
  page += htmlEscape(c.timezone);
  if (timeClient.resolvedTimezone()[0] && strcmp(c.timezone, timeClient.resolvedTimezone()) != 0)
  {
    page += F(" → ");
    page += htmlEscape(timeClient.resolvedTimezone());
  }
  page += F("</dd><dt>UTC offset</dt><dd>");
  page += String(timeClient.utcOffsetSeconds());
  page += F(" s</dd></dl></section>");

  page += F("<section><h2>Time</h2><form method=POST action=/save>");
  page += F("<label>Timezone (<code>ip</code> or IANA, e.g. Europe/London)</label><input name=timezone type=text value=\"");
  page += htmlEscape(c.timezone);
  page += F("\"><label>Sync interval (minutes)</label><input name=syncMin type=number min=1 max=1440 value=");
  page += String(c.syncIntervalMs / 60000UL);
  page += F("><div class=row><button type=submit>Save</button>");
  page += F("<button class=secondary formaction=/sync formmethod=POST>Sync now</button></div></form></section>");

  page += F("<section><h2>PIR / blanking</h2><form method=POST action=/save>");
  page += F("<label><input type=checkbox name=pirEnabled value=1");
  if (c.pirEnabled)
    page += F(" checked");
  page += F("> Enable PIR blanking</label>");
  page += F("<label>PIR timeout (minutes)</label><input name=pirMin type=number min=1 max=10080 value=");
  page += String(c.pirTimeoutMs / 60000UL);
  page += F("><label>Blank time (HH)</label><input name=blankHour type=number min=0 max=23 value=");
  page += String(c.blankHour);
  page += F("><label>Blank time (MM)</label><input name=blankMinute type=number min=0 max=59 value=");
  page += String(c.blankMinute);
  page += F("><button type=submit>Save</button></form></section>");

  page += F("<section><h2>Tests</h2><div class=row>");
  page += F("<button class=secondary type=button onclick=\"fetch('/api/test/time').then(r=>r.text()).then(t=>msg.textContent=t)\">NTP / offset test</button>");
  page += F("<button class=secondary type=button onclick=\"fetch('/api/test/nmea-real',{method:'POST'}).then(()=>msg.textContent='Sent real NMEA')\">Send real NMEA</button>");
  page += F("<button class=secondary type=button onclick=\"fetch('/api/test/nmea-blank',{method:'POST'}).then(()=>msg.textContent='Sent blank NMEA')\">Send blank NMEA</button>");
  page += F("</div><p style=color:var(--muted);font-size:.85rem>PIR pin updates live below via status poll.</p></section>");

  page += F("<section><h2>Device</h2><form method=POST action=/save>");
  page += F("<label>Portal password</label><input name=portalPassword type=password placeholder=\"leave blank to keep\">");
  page += F("<label>Hostname (mDNS)</label><input name=hostname type=text value=\"");
  page += htmlEscape(c.hostname);
  page += F("\"><div class=row><button type=submit>Save</button>");
  page += F("<button class=secondary formaction=/reboot formmethod=POST>Reboot</button>");
  page += F("<button class=secondary formaction=/wifi-setup formmethod=POST>Open WiFi setup</button></div></form>");
  page += F("<p style=color:var(--muted);font-size:.85rem>Portal: http://");
  page += htmlEscape(c.hostname);
  page += F(".local - WiFi setup also via double-reset.</p></section>");

  page += F("<script>const msg=document.getElementById('msg');"
            "setInterval(()=>fetch('/api/status').then(r=>r.json()).then(j=>{"
            "t.textContent=j.time;b.textContent=j.blanked?'yes':'no';b.className=j.blanked?'ok':'';"
            "r.textContent=j.rssi+' dBm';p.textContent=j.pir?'HIGH':'LOW';"
            "m.textContent=j.pirEnabled?(j.sinceMotion||'0s'):'n/a';"
            "}),2000);</script></main></body></html>");

  srv->send(200, "text/html", page);
}

static void handleApiStatus()
{
  if (!checkAuth())
    return;

  unsigned long now = millis();
  char timeBuf[16] = "--:--:--";
  if (rt->timeClient->hasTime())
  {
    time_t t = (time_t)rt->timeClient->GetCurrentTime();
    struct tm *tmtime = gmtime(&t);
    snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d:%02d",
             tmtime->tm_hour, tmtime->tm_min, tmtime->tm_sec);
  }

  unsigned long since = (rt->lastMotionMs && *rt->lastMotionMs) ? (now - *rt->lastMotionMs) : 0;
  char sinceBuf[24];
  snprintf(sinceBuf, sizeof(sinceBuf), "%lus", since / 1000UL);

  String json = F("{\"time\":\"");
  json += timeBuf;
  json += F("\",\"blanked\":");
  json += (*rt->blanked) ? F("true") : F("false");
  json += F(",\"rssi\":");
  json += String(WiFi.RSSI());
  json += F(",\"pir\":");
  json += (*rt->pirPinState) ? F("true") : F("false");
  json += F(",\"pirEnabled\":");
  json += rt->cfg->pirEnabled ? F("true") : F("false");
  json += F(",\"sinceMotion\":\"");
  json += sinceBuf;
  json += F("\"}");
  srv->send(200, "application/json", json);
}

static void handleSave()
{
  if (!checkAuth())
    return;

  AppConfig &c = *rt->cfg;
  bool touched = false;

  if (srv->hasArg("timezone"))
  {
    strncpy(c.timezone, srv->arg("timezone").c_str(), sizeof(c.timezone) - 1);
    c.timezone[sizeof(c.timezone) - 1] = '\0';
    if (c.timezone[0] == '\0')
      strncpy(c.timezone, "ip", sizeof(c.timezone) - 1);
    rt->timeClient->setTimezone(c.timezone);
    touched = true;
  }
  if (srv->hasArg("syncMin"))
  {
    unsigned long mins = srv->arg("syncMin").toInt();
    if (mins < 1)
      mins = 1;
    if (mins > 1440)
      mins = 1440;
    c.syncIntervalMs = mins * 60000UL;
    rt->timeClient->setAskFrequency(c.syncIntervalMs);
    touched = true;
  }
  // PIR form posts blankHour/pirMin; unchecked checkbox omits pirEnabled
  if (srv->hasArg("pirMin") || srv->hasArg("blankHour") || srv->hasArg("blankMinute"))
  {
    c.pirEnabled = srv->hasArg("pirEnabled");
    if (srv->hasArg("pirMin"))
    {
      unsigned long mins = srv->arg("pirMin").toInt();
      if (mins < 1)
        mins = 1;
      c.pirTimeoutMs = mins * 60000UL;
    }
    if (srv->hasArg("blankHour"))
      c.blankHour = constrain(srv->arg("blankHour").toInt(), 0, 23);
    if (srv->hasArg("blankMinute"))
      c.blankMinute = constrain(srv->arg("blankMinute").toInt(), 0, 59);
    touched = true;
  }
  if (srv->hasArg("portalPassword"))
  {
    String pw = srv->arg("portalPassword");
    if (pw.length() > 0)
    {
      strncpy(c.portalPassword, pw.c_str(), sizeof(c.portalPassword) - 1);
      c.portalPassword[sizeof(c.portalPassword) - 1] = '\0';
      touched = true;
    }
  }
  if (srv->hasArg("hostname"))
  {
    strncpy(c.hostname, srv->arg("hostname").c_str(), sizeof(c.hostname) - 1);
    c.hostname[sizeof(c.hostname) - 1] = '\0';
    for (char *p = c.hostname; *p; ++p)
    {
      if (*p >= 'A' && *p <= 'Z')
        *p = *p - 'A' + 'a';
      else if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-'))
        *p = '-';
    }
    if (c.hostname[0] == '\0')
      strncpy(c.hostname, "nixieclock", sizeof(c.hostname) - 1);
    touched = true;
  }

  if (touched)
    configSave(c);

  srv->sendHeader("Location", "/", true);
  srv->send(302, "text/plain", "");
}

static void handleSync()
{
  if (!checkAuth())
    return;
  rt->timeClient->forceSync();
  srv->sendHeader("Location", "/", true);
  srv->send(302, "text/plain", "");
}

static void handleReboot()
{
  if (!checkAuth())
    return;
  srv->send(200, "text/plain", F("Rebooting..."));
  delay(500);
  ESP.restart();
}

static void handleWifiSetup()
{
  if (!checkAuth())
    return;
  srv->send(200, "text/plain", F("Entering WiFi setup..."));
  delay(300);
  if (rt->requestWifiPortal)
    rt->requestWifiPortal();
}

static void handleTestWta()
{
  if (!checkAuth())
    return;
  srv->send(200, "text/plain", rt->timeClient->testFetch());
}

static void handleTestNmeaReal()
{
  if (!checkAuth())
    return;
  if (rt->emitRealNmea)
    rt->emitRealNmea();
  srv->send(200, "text/plain", F("ok"));
}

static void handleTestNmeaBlank()
{
  if (!checkAuth())
    return;
  if (rt->emitBlankNmea)
    rt->emitBlankNmea();
  srv->send(200, "text/plain", F("ok"));
}

void webPortalBegin(ESP8266WebServer &server, PortalRuntime &runtime)
{
  srv = &server;
  rt = &runtime;

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/test/time", HTTP_GET, handleTestWta);
  server.on("/api/test/nmea-real", HTTP_POST, handleTestNmeaReal);
  server.on("/api/test/nmea-blank", HTTP_POST, handleTestNmeaBlank);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/sync", HTTP_POST, handleSync);
  server.on("/reboot", HTTP_POST, handleReboot);
  server.on("/wifi-setup", HTTP_POST, handleWifiSetup);
  server.begin();
}

void webPortalHandle(ESP8266WebServer &server)
{
  server.handleClient();
}
