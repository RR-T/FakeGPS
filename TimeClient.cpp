#include "TimeClient.h"
#include "TzTable.h"
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <sys/time.h>
#include <strings.h>
#include <limits.h>
#include <ctype.h>

static const char *NTP_SERVER_1 = "pool.ntp.org";
static const char *NTP_SERVER_2 = "time.google.com";
static const char *NTP_SERVER_3 = "time.cloudflare.com";

// Anything before this is "clock not set yet" (2024-01-01T00:00:00Z).
static const time_t MIN_VALID_EPOCH = 1704067200;
// Retry a failed "ip" timezone lookup this often.
static const unsigned long IP_RETRY_MS = 10UL * 60UL * 1000UL;

// Written from the SNTP callback (lwIP task), read from loop().
static volatile bool s_synced = false;
static volatile unsigned long s_lastSyncMs = 0;

static void onSntpSync(struct timeval *)
{
  s_lastSyncMs = millis();
  s_synced = true;
}

static const char *findPosixTz(const char *name)
{
  size_t lo = 0, hi = TZ_TABLE_LEN;
  while (lo < hi)
  {
    size_t mid = (lo + hi) / 2;
    int c = strcasecmp(name, TZ_TABLE[mid].name);
    if (c == 0)
      return TZ_TABLE[mid].posix;
    if (c < 0)
      hi = mid;
    else
      lo = mid + 1;
  }
  return nullptr;
}

// "EST5EDT,M3.2.0,M11.1.0", "<+0545>-5:45", "UTC0" - no '/', has a digit.
static bool looksLikePosixTz(const char *s)
{
  if (!s[0] || strchr(s, '/'))
    return false;
  if (!(isalpha((unsigned char)s[0]) || s[0] == '<'))
    return false;
  for (const char *p = s; *p; ++p)
    if (isdigit((unsigned char)*p))
      return true;
  return false;
}

static bool isIpMode(const char *tz)
{
  return strcasecmp(tz, "ip") == 0;
}

TimeClient::TimeClient()
  : tzState(TZ_PENDING),
    syncInterval(60UL * 60UL * 1000UL),
    lastIpAttemptMs(0),
    ipAttempted(false),
    started(false)
{
  strlcpy(tz, "ip", sizeof(tz));
  resolvedTz[0] = '\0';
  strlcpy(posixTz, "UTC0", sizeof(posixTz));
  lastErr[0] = '\0';
}

void TimeClient::begin(const char *timezone, unsigned long syncIntervalMs)
{
  sntp_set_time_sync_notification_cb(onSntpSync);
  syncInterval = syncIntervalMs < 60000UL ? 60000UL : syncIntervalMs;
  started = true;
  setTimezone(timezone);
  startSntp();
}

void TimeClient::startSntp()
{
  // configTzTime restarts SNTP with the current interval and sets TZ.
  sntp_set_sync_interval(syncInterval);
  configTzTime(posixTz, NTP_SERVER_1, NTP_SERVER_2, NTP_SERVER_3);
}

void TimeClient::setTimezone(const char *timezone)
{
  if (!timezone || !timezone[0])
    timezone = "ip";
  strlcpy(tz, timezone, sizeof(tz));
  resolvedTz[0] = '\0';
  ipAttempted = false;
  applyTimezone();
}

void TimeClient::applyTimezone()
{
  lastErr[0] = '\0';
  const char *name = tz;

  if (isIpMode(tz))
  {
    if (!resolvedTz[0])
    {
      // loop() looks it up; hasTime() stays false meanwhile.
      tzState = TZ_PENDING;
      strlcpy(posixTz, "UTC0", sizeof(posixTz));
      setenv("TZ", posixTz, 1);
      tzset();
      return;
    }
    name = resolvedTz;
  }
  else
  {
    strlcpy(resolvedTz, tz, sizeof(resolvedTz));
  }

  const char *posix = findPosixTz(name);
  if (!posix && looksLikePosixTz(name))
    posix = name;

  if (posix)
  {
    strlcpy(posixTz, posix, sizeof(posixTz));
    tzState = TZ_OK;
  }
  else
  {
    strlcpy(posixTz, "UTC0", sizeof(posixTz));
    tzState = TZ_FAILED;
    snprintf(lastErr, sizeof(lastErr), "unknown timezone '%s'", name);
  }
  setenv("TZ", posixTz, 1);
  tzset();

  Serial.print(F("Timezone "));
  Serial.print(name);
  Serial.print(F(" -> "));
  Serial.println(posixTz);
}

void TimeClient::setSyncInterval(unsigned long ms)
{
  if (ms < 60000UL)
    ms = 60000UL;
  syncInterval = ms;
  if (started)
    startSntp();
}

void TimeClient::forceSync()
{
  if (isIpMode(tz) && tzState == TZ_FAILED)
  {
    resolvedTz[0] = '\0';
    ipAttempted = false;
    tzState = TZ_PENDING;
  }
  if (started)
    startSntp();
}

void TimeClient::loop()
{
  if (!started || !isIpMode(tz) || resolvedTz[0])
    return;
  if (WiFi.status() != WL_CONNECTED)
    return;

  unsigned long nowMs = millis();
  if (ipAttempted && (nowMs - lastIpAttemptMs) < IP_RETRY_MS)
    return;
  ipAttempted = true;
  lastIpAttemptMs = nowMs;

  char name[sizeof(resolvedTz)];
  if (lookupIpTimezone(name, sizeof(name)))
  {
    strlcpy(resolvedTz, name, sizeof(resolvedTz));
    applyTimezone();
  }
  else
  {
    // No time is sent while this fails (see hasTime()); retried every IP_RETRY_MS.
    tzState = TZ_FAILED;
  }
}

// Blocking (a few seconds at most), but only runs at boot / after a failure.
bool TimeClient::lookupIpTimezone(char *out, size_t outLen)
{
  Serial.println(F("Timezone lookup via ip-api.com"));
  HTTPClient http;
  http.setConnectTimeout(4000);
  http.setTimeout(4000);
  if (!http.begin("http://ip-api.com/json/?fields=status,message,timezone"))
  {
    strlcpy(lastErr, "ip lookup: begin failed", sizeof(lastErr));
    return false;
  }
  int code = http.GET();
  String body = code > 0 ? http.getString() : String();
  http.end();

  if (code != HTTP_CODE_OK)
  {
    snprintf(lastErr, sizeof(lastErr), "ip lookup: HTTP %d", code);
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body))
  {
    strlcpy(lastErr, "ip lookup: bad JSON", sizeof(lastErr));
    return false;
  }
  const char *status = doc["status"] | "";
  if (strcmp(status, "success") != 0)
  {
    snprintf(lastErr, sizeof(lastErr), "ip lookup: %s", (const char *)(doc["message"] | "failed"));
    return false;
  }
  const char *name = doc["timezone"] | "";
  if (!name[0])
  {
    strlcpy(lastErr, "ip lookup: no timezone", sizeof(lastErr));
    return false;
  }
  strlcpy(out, name, outLen);
  return true;
}

// Only report time once the zone is known. The clock keeps its own time
// between GPS updates, so sending nothing is better than sending UTC.
bool TimeClient::hasTime() const
{
  return started && s_synced && tzState == TZ_OK && time(nullptr) > MIN_VALID_EPOCH;
}

bool TimeClient::now(struct tm &local, uint32_t *usec) const
{
  if (!hasTime())
    return false;
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  time_t t = tv.tv_sec;
  localtime_r(&t, &local);
  if (usec)
    *usec = (uint32_t)tv.tv_usec;
  return true;
}

bool TimeClient::lastSyncOk() const
{
  return s_synced && lastSyncAgeMs() <= syncInterval * 2UL;
}

unsigned long TimeClient::lastSyncAgeMs() const
{
  if (!s_synced)
    return ULONG_MAX;
  return millis() - s_lastSyncMs;
}

long TimeClient::utcOffsetSeconds() const
{
  time_t t = time(nullptr);
  struct tm lt, gt;
  localtime_r(&t, &lt);
  gmtime_r(&t, &gt);
  long days;
  if (lt.tm_year != gt.tm_year)
    days = lt.tm_year > gt.tm_year ? 1 : -1;
  else
    days = lt.tm_yday - gt.tm_yday;
  return days * 86400L + (lt.tm_hour - gt.tm_hour) * 3600L +
         (lt.tm_min - gt.tm_min) * 60L + (lt.tm_sec - gt.tm_sec);
}

String TimeClient::status() const
{
  char buf[200];
  if (!hasTime())
  {
    const char *why = !s_synced              ? "waiting for first NTP sync"
                      : tzState == TZ_PENDING ? "looking up timezone"
                                              : "timezone not resolved, no time sent";
    snprintf(buf, sizeof(buf), "WAIT: %s%s%s", why, lastErr[0] ? " - " : "", lastErr);
    return String(buf);
  }

  struct tm lt;
  now(lt);
  snprintf(buf, sizeof(buf), "%s %04d-%02d-%02d %02d:%02d:%02d tz=%s (%s) offset=%lds, NTP sync %lus ago%s%s",
           lastSyncOk() ? "OK" : "STALE",
           lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec,
           resolvedTz[0] ? resolvedTz : tz, posixTz, utcOffsetSeconds(),
           lastSyncAgeMs() / 1000UL, lastErr[0] ? " - " : "", lastErr);
  return String(buf);
}
