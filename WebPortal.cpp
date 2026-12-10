#include "WebPortal.h"
#include "Version.h"
#include <WiFi.h>
#include <Update.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <limits.h>
#include <string.h>
#include <time.h>

static PortalRuntime *rt = nullptr;
static WebServer *srv = nullptr;

// Per-boot token embedded in portal pages. A page on another site can make
// the browser POST here with cached Basic-auth credentials, but cannot read
// this token or set the X-CSRF-Token header, so state-changing requests
// without it are refused.
static char csrfToken[33];
static const char *CSRF_HEADER = "X-CSRF-Token";

// OTA upload state, set by the upload callback and read by the final handler.
static bool otaGotFile = false;
static bool otaAllowed = false;
static String otaErr;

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
    "input[type=file]{max-width:100%;color:var(--fg)}progress{width:100%;accent-color:var(--accent)}"
    "button,.btn{display:inline-block;margin:.35rem .35rem .35rem 0;padding:.45rem .8rem;border:0;border-radius:4px;"
    "background:var(--accent);color:#1a1008;font-weight:600;cursor:pointer;text-decoration:none}"
    "button.secondary{background:#2a211a;color:var(--fg);border:1px solid var(--line)}"
    "dl{display:grid;grid-template-columns:9rem 1fr;gap:.25rem .75rem;margin:0 0 .8rem}"
    "dt{color:var(--muted)}dd{margin:0}.ok{color:var(--ok)}.bad{color:var(--bad)}.row{display:flex;flex-wrap:wrap;gap:.4rem;align-items:center}"
    ".note{color:var(--muted);font-size:.85rem}"
    "#msg{min-height:1.2em;margin:.4rem 0;color:var(--accent)}";
}

static bool usingDefaultPassword()
{
  return configUsingDefaultPassword(*rt->cfg);
}

static bool authed()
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

static bool csrfOk()
{
  String t = srv->hasHeader(CSRF_HEADER) ? srv->header(CSRF_HEADER) : srv->arg("csrf");
  return t.length() == sizeof(csrfToken) - 1 && t.equals(csrfToken);
}

static void sendPasswordRequired()
{
  srv->send(403, "text/plain", F("Set a new portal password first (open the portal home page)."));
}

// Read-only pages and APIs.
static bool guardGet()
{
  if (!authed())
    return false;
  if (usingDefaultPassword())
  {
    sendPasswordRequired();
    return false;
  }
  return true;
}

// State-changing requests: auth + CSRF token, and (unless allowed) a
// non-default password.
static bool guardPost(bool allowWithDefaultPassword = false)
{
  if (!authed())
    return false;
  if (!csrfOk())
  {
    srv->send(403, "text/plain", F("Missing or stale security token - reload the page and try again."));
    return false;
  }
  if (!allowWithDefaultPassword && usingDefaultPassword())
  {
    sendPasswordRequired();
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
    else if (c == '\'') out += F("&#39;");
    else out += c;
  }
  return out;
}

static String formatDuration(uint32_t s)
{
  char buf[32];
  uint32_t d = s / 86400UL;
  uint32_t h = (s / 3600UL) % 24UL;
  uint32_t m = (s / 60UL) % 60UL;
  if (d)
    snprintf(buf, sizeof(buf), "%lud %luh %lum", (unsigned long)d, (unsigned long)h, (unsigned long)m);
  else
    snprintf(buf, sizeof(buf), "%luh %lum %lus", (unsigned long)h, (unsigned long)m, (unsigned long)(s % 60UL));
  return String(buf);
}

// 64-bit microsecond timer: does not wrap like millis().
static uint32_t uptimeSeconds()
{
  return (uint32_t)(esp_timer_get_time() / 1000000LL);
}

static uint32_t sinceMotionSeconds()
{
  if (!rt->lastMotionMs || !*rt->lastMotionMs)
    return 0;
  return (millis() - *rt->lastMotionMs) / 1000UL;
}

static void formatClock(char *buf, size_t len)
{
  struct tm lt;
  if (rt->timeClient->now(lt))
    snprintf(buf, len, "%02d:%02d:%02d", lt.tm_hour, lt.tm_min, lt.tm_sec);
  else
    strlcpy(buf, "--:--:--", len);
}

static String csrfField()
{
  String s = F("<input type=hidden name=csrf value=");
  s += csrfToken;
  s += '>';
  return s;
}

static void pageStart(String &page)
{
  page += F("<!DOCTYPE html><html><head><meta charset=utf-8><meta name=viewport content=\"width=device-width,initial-scale=1\">");
  page += F("<title>NixieClock</title><style>");
  page += portalCss();
  page += F("</style></head><body><header><h1>NixieClock <span>FakeGPS</span></h1></header><main>");
}

static void handleSetPasswordPage()
{
  String page;
  page.reserve(2500);
  pageStart(page);
  page += F("<section><h2>Set a portal password</h2>"
            "<p>The default password has to be changed before the portal can be used. "
            "Use 8-32 characters. Your browser will then ask you to log in again as "
            "<code>admin</code> with the new password.</p><form method=POST action=/save>");
  page += csrfField();
  page += F("<label>New password</label><input name=portalPassword type=password minlength=8 maxlength=32 required autofocus>"
            "<button type=submit>Save</button></form></section></main></body></html>");
  srv->send(200, "text/html", page);
}

static void handleRoot()
{
  if (!authed())
    return;
  if (usingDefaultPassword())
  {
    handleSetPasswordPage();
    return;
  }

  AppConfig &c = *rt->cfg;
  TimeClient &tc = *rt->timeClient;

  char timeBuf[16];
  formatClock(timeBuf, sizeof(timeBuf));

  String page;
  page.reserve(7000);
  pageStart(page);
  page += F("<div id=msg></div>");

  page += F("<section><h2>Status</h2><dl>");
  page += F("<dt>Local time</dt><dd id=t>");
  page += timeBuf;
  page += F("</dd><dt>Blanked</dt><dd id=b class=");
  page += (*rt->blanked) ? F("ok") : F("");
  page += F(">");
  page += (*rt->blanked) ? F("yes") : F("no");
  page += F("</dd><dt>Last NTP sync</dt><dd class=");
  page += tc.lastSyncOk() ? F("ok") : F("bad");
  page += F(">");
  if (tc.lastSyncAgeMs() == ULONG_MAX)
    page += F("never");
  else
  {
    page += tc.lastSyncOk() ? F("ok, ") : F("stale, ");
    page += formatDuration(tc.lastSyncAgeMs() / 1000UL);
    page += F(" ago");
  }
  if (tc.lastError()[0])
  {
    page += F("</dd><dt>Time error</dt><dd class=bad>");
    page += htmlEscape(tc.lastError());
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
  page += c.pirEnabled ? formatDuration(sinceMotionSeconds()) : String(F("n/a"));
  page += F("</dd><dt>Timezone</dt><dd>");
  page += htmlEscape(c.timezone);
  if (tc.resolvedTimezone()[0] && strcmp(c.timezone, tc.resolvedTimezone()) != 0)
  {
    page += F(" &rarr; ");
    page += htmlEscape(tc.resolvedTimezone());
  }
  page += F("</dd><dt>POSIX TZ</dt><dd><code>");
  page += htmlEscape(tc.posixTimezone());
  page += F("</code></dd><dt>UTC offset</dt><dd>");
  page += String(tc.utcOffsetSeconds());
  page += F(" s</dd><dt>Uptime</dt><dd id=u>");
  page += formatDuration(uptimeSeconds());
  page += F("</dd><dt>Firmware</dt><dd>");
  page += F(FW_VERSION);
  page += F("</dd></dl></section>");

  page += F("<section><h2>Time</h2><form method=POST action=/save>");
  page += csrfField();
  page += F("<label>Timezone: <code>ip</code>, an IANA name (e.g. Europe/London), or a POSIX TZ string</label><input name=timezone type=text value=\"");
  page += htmlEscape(c.timezone);
  page += F("\"><label>NTP sync interval (minutes)</label><input name=syncMin type=number min=1 max=1440 value=");
  page += String(c.syncIntervalMs / 60000UL);
  page += F("><div class=row><button type=submit>Save</button>");
  page += F("<button class=secondary formaction=/sync formmethod=POST>Sync now</button></div></form></section>");

  page += F("<section><h2>PIR / blanking</h2><form method=POST action=/save>");
  page += csrfField();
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
  page += F("<button class=secondary type=button onclick=\"fetch('/api/test/time').then(r=>r.text()).then(t=>msg.textContent=t)\">Time status</button>");
  page += F("<button class=secondary type=button onclick=\"post('/api/test/nmea-real','Sent real NMEA')\">Send real NMEA</button>");
  page += F("<button class=secondary type=button onclick=\"post('/api/test/nmea-blank','Sent blank NMEA')\">Send blank NMEA</button>");
  page += F("</div><p class=note>PIR pin updates live above via status poll.</p></section>");

  page += F("<section><h2>Device</h2><form method=POST action=/save>");
  page += csrfField();
  page += F("<label>Portal password (8-32 characters)</label><input name=portalPassword type=password minlength=8 maxlength=32 placeholder=\"leave blank to keep\">");
  page += F("<label>Hostname (mDNS)</label><input name=hostname type=text value=\"");
  page += htmlEscape(c.hostname);
  page += F("\"><div class=row><button type=submit>Save</button>");
  page += F("<button class=secondary formaction=/reboot formmethod=POST>Reboot</button>");
  page += F("<button class=secondary formaction=/wifi-setup formmethod=POST>Open WiFi setup</button></div></form>");
  page += F("<p class=note>Portal: http://");
  page += htmlEscape(c.hostname);
  page += F(".local - WiFi setup also via double-reset.</p></section>");

  page += F("<section><h2>Firmware</h2><p>Running <b>");
  page += F(FW_VERSION);
  page += F("</b>. Space for an update: ");
  page += String(ESP.getFreeSketchSpace() / 1024UL);
  page += F(" KB.</p><input type=file id=fw accept=.bin><div class=row>"
            "<button type=button onclick=upFw()>Upload and update</button></div>"
            "<progress id=fwp max=100 value=0 hidden></progress>"
            "<p class=note>Upload the <code>fake_GPS.ino.bin</code> application image (not the merged/bootloader image). "
            "The device reboots when the upload has been verified. Settings are kept.</p></section>");

  page += F("<script>const msg=document.getElementById('msg');const CSRF='");
  page += csrfToken;
  page += F("';"
            "function post(u,m){fetch(u,{method:'POST',headers:{'X-CSRF-Token':CSRF}})"
            ".then(r=>r.text().then(t=>msg.textContent=r.ok?(m||t):t)).catch(()=>msg.textContent='Request failed')}"
            "function upFw(){const f=fw.files[0];if(!f){msg.textContent='Choose a .bin file first';return}"
            "const fd=new FormData();fd.append('firmware',f,f.name);const x=new XMLHttpRequest();"
            "x.open('POST','/update');x.setRequestHeader('X-CSRF-Token',CSRF);"
            "x.upload.onprogress=e=>{if(e.lengthComputable){fwp.hidden=false;fwp.value=e.loaded*100/e.total}};"
            "x.onload=()=>{msg.textContent=x.responseText;if(x.status==200)setTimeout(()=>location.reload(),15000)};"
            "x.onerror=()=>msg.textContent='Upload failed (connection lost)';"
            "msg.textContent='Uploading...';x.send(fd)}"
            "setInterval(()=>fetch('/api/status').then(r=>r.json()).then(j=>{"
            "t.textContent=j.time;b.textContent=j.blanked?'yes':'no';b.className=j.blanked?'ok':'';"
            "r.textContent=j.rssi+' dBm';p.textContent=j.pir?'HIGH':'LOW';"
            "m.textContent=j.pirEnabled?j.sinceMotion:'n/a';u.textContent=j.uptime;"
            "}).catch(()=>{}),2000);</script></main></body></html>");

  srv->send(200, "text/html", page);
}

static void handleApiStatus()
{
  if (!guardGet())
    return;

  char timeBuf[16];
  formatClock(timeBuf, sizeof(timeBuf));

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
  json += formatDuration(sinceMotionSeconds());
  json += F("\",\"uptime\":\"");
  json += formatDuration(uptimeSeconds());
  json += F("\",\"version\":\"" FW_VERSION "\"}");
  srv->send(200, "application/json", json);
}

static void redirectHome()
{
  srv->sendHeader("Location", "/", true);
  srv->send(303, "text/plain", "");
}

static void handleSave()
{
  if (!guardPost(true))
    return;

  AppConfig &c = *rt->cfg;
  bool touched = false;

  if (srv->hasArg("portalPassword") && srv->arg("portalPassword").length() > 0)
  {
    String pw = srv->arg("portalPassword");
    if (!configPasswordAcceptable(pw.c_str()))
    {
      srv->send(400, "text/plain", F("Password must be 8-32 characters and not the default. Go back and try again."));
      return;
    }
    strlcpy(c.portalPassword, pw.c_str(), sizeof(c.portalPassword));
    touched = true;
  }

  // Until the default password is replaced, only the password can be set.
  if (usingDefaultPassword())
  {
    if (!touched)
    {
      sendPasswordRequired();
      return;
    }
  }
  else
  {
    if (srv->hasArg("timezone"))
    {
      strlcpy(c.timezone, srv->arg("timezone").c_str(), sizeof(c.timezone));
      if (c.timezone[0] == '\0')
        strlcpy(c.timezone, "ip", sizeof(c.timezone));
      rt->timeClient->setTimezone(c.timezone);
      touched = true;
    }
    if (srv->hasArg("syncMin"))
    {
      long mins = srv->arg("syncMin").toInt();
      mins = constrain(mins, 1L, 1440L);
      c.syncIntervalMs = (unsigned long)mins * 60000UL;
      rt->timeClient->setSyncInterval(c.syncIntervalMs);
      touched = true;
    }
    // PIR form posts blankHour/pirMin; unchecked checkbox omits pirEnabled
    if (srv->hasArg("pirMin") || srv->hasArg("blankHour") || srv->hasArg("blankMinute"))
    {
      c.pirEnabled = srv->hasArg("pirEnabled");
      if (srv->hasArg("pirMin"))
      {
        long mins = srv->arg("pirMin").toInt();
        mins = constrain(mins, 1L, 10080L);
        c.pirTimeoutMs = (unsigned long)mins * 60000UL;
      }
      if (srv->hasArg("blankHour"))
        c.blankHour = constrain(srv->arg("blankHour").toInt(), 0, 23);
      if (srv->hasArg("blankMinute"))
        c.blankMinute = constrain(srv->arg("blankMinute").toInt(), 0, 59);
      touched = true;
    }
    if (srv->hasArg("hostname"))
    {
      char host[sizeof(c.hostname)];
      strlcpy(host, srv->arg("hostname").c_str(), sizeof(host));
      for (char *p = host; *p; ++p)
      {
        if (*p >= 'A' && *p <= 'Z')
          *p = *p - 'A' + 'a';
        else if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-'))
          *p = '-';
      }
      if (host[0] == '\0')
        strlcpy(host, "nixieclock", sizeof(host));
      if (strcmp(host, c.hostname) != 0)
      {
        strlcpy(c.hostname, host, sizeof(c.hostname));
        touched = true;
        if (rt->hostnameChanged)
          rt->hostnameChanged();
      }
    }
  }

  if (touched)
    configSave(c);

  redirectHome();
}

static void handleSync()
{
  if (!guardPost())
    return;
  rt->timeClient->forceSync();
  redirectHome();
}

static void handleReboot()
{
  if (!guardPost())
    return;
  srv->send(200, "text/plain", F("Rebooting..."));
  delay(500);
  ESP.restart();
}

static void handleWifiSetup()
{
  if (!guardPost())
    return;
  srv->send(200, "text/plain", F("Entering WiFi setup..."));
  delay(300);
  if (rt->requestWifiPortal)
    rt->requestWifiPortal();
}

static void handleTestTime()
{
  if (!guardGet())
    return;
  srv->send(200, "text/plain", rt->timeClient->status());
}

static void handleTestNmeaReal()
{
  if (!guardPost())
    return;
  if (rt->emitRealNmea)
    rt->emitRealNmea();
  srv->send(200, "text/plain", F("ok"));
}

static void handleTestNmeaBlank()
{
  if (!guardPost())
    return;
  if (rt->emitBlankNmea)
    rt->emitBlankNmea();
  srv->send(200, "text/plain", F("ok"));
}

// Streams the uploaded image straight into the inactive OTA partition.
// Auth and CSRF are checked on the first chunk, before anything is written:
// Update.end() marks the new image bootable, so a request that is refused
// only in the final handler would already be too late.
static void handleUpdateUpload()
{
  HTTPUpload &up = srv->upload();
  switch (up.status)
  {
    case UPLOAD_FILE_START:
      otaGotFile = true;
      otaErr = "";
      otaAllowed = srv->authenticate("admin", rt->cfg->portalPassword) && csrfOk() && !usingDefaultPassword();
      if (!otaAllowed)
      {
        otaErr = F("not authorised");
        return;
      }
      Serial.printf("OTA: receiving %s\n", up.filename.c_str());
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH))
        otaErr = Update.errorString();
      break;

    case UPLOAD_FILE_WRITE:
      if (!otaAllowed || otaErr.length())
        return;
      if (Update.write(up.buf, up.currentSize) != up.currentSize)
      {
        otaErr = Update.errorString();
        Update.abort();
      }
      break;

    case UPLOAD_FILE_END:
      if (!otaAllowed || otaErr.length())
        return;
      if (Update.end(true))
        Serial.printf("OTA: %u bytes written\n", (unsigned)up.totalSize);
      else
        otaErr = Update.errorString();
      break;

    case UPLOAD_FILE_ABORTED:
      if (otaAllowed && Update.isRunning())
        Update.abort();
      otaErr = F("upload aborted");
      break;
  }
}

static void handleUpdateDone()
{
  bool gotFile = otaGotFile;
  bool allowed = otaAllowed;
  String err = otaErr;
  otaGotFile = otaAllowed = false;
  otaErr = "";

  if (!guardPost())
    return;
  if (!gotFile)
  {
    srv->send(400, "text/plain", F("No firmware file received."));
    return;
  }
  if (!allowed)
  {
    srv->send(403, "text/plain", F("Not authorised."));
    return;
  }
  if (err.length())
  {
    Serial.print(F("OTA failed: "));
    Serial.println(err);
    srv->send(500, "text/plain", String(F("Update failed: ")) + err);
    return;
  }

  srv->sendHeader("Connection", "close");
  srv->send(200, "text/plain", F("Update OK - rebooting. This page reloads in 15 s."));
  delay(1000);
  ESP.restart();
}

void webPortalBegin(WebServer &server, PortalRuntime &runtime)
{
  srv = &server;
  rt = &runtime;

  // WiFi is up by now, so esp_random() is a true RNG.
  for (int i = 0; i < 4; i++)
    snprintf(csrfToken + i * 8, 9, "%08lx", (unsigned long)esp_random());

  static const char *headerKeys[] = {CSRF_HEADER};
  server.collectHeaders(headerKeys, 1);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/test/time", HTTP_GET, handleTestTime);
  server.on("/api/test/nmea-real", HTTP_POST, handleTestNmeaReal);
  server.on("/api/test/nmea-blank", HTTP_POST, handleTestNmeaBlank);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/sync", HTTP_POST, handleSync);
  server.on("/reboot", HTTP_POST, handleReboot);
  server.on("/wifi-setup", HTTP_POST, handleWifiSetup);
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.begin();
}

void webPortalHandle(WebServer &server)
{
  server.handleClient();
}
