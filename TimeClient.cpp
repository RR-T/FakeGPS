#include "TimeClient.h"
#include <ESP8266HTTPClient.h>
#include <ArduinoJson.h>
#include <WiFiClient.h>
#include <WiFiUdp.h>
#include <NTPClient.h>
#include <time.h>

static WiFiUDP ntpUDP;
static NTPClient ntpClient(ntpUDP, "pool.ntp.org", 0, 60000);
static HTTPClient http;
static WiFiClient wifiClient;

TimeClient::TimeClient()
  : utcOffsetSec(0),
    askFrequency(60UL * 60UL * 1000UL),
    timeToAsk(0),
    lastEpoch(0),
    lastEpochTimeStamp(0),
    currentTime(0),
    syncOk(false),
    lastSyncAt(0),
    military(true)
{
  strncpy(tz, "ip", sizeof(tz) - 1);
  tz[sizeof(tz) - 1] = '\0';
  resolvedTz[0] = '\0';
  lastErr[0] = '\0';
}

void TimeClient::Setup(void)
{
  ntpClient.begin();
  ntpClient.setUpdateInterval(askFrequency);
  timeToAsk = 0;
}

void TimeClient::setTimezone(const char *timezone)
{
  if (!timezone || !timezone[0])
    timezone = "ip";
  strncpy(tz, timezone, sizeof(tz) - 1);
  tz[sizeof(tz) - 1] = '\0';
  resolvedTz[0] = '\0';
}

void TimeClient::setAskFrequency(unsigned long ms)
{
  if (ms < 60000UL)
    ms = 60000UL;
  askFrequency = ms;
  ntpClient.setUpdateInterval(askFrequency);
}

void TimeClient::forceSync(void)
{
  timeToAsk = 0;
  syncOk = false;
}

bool TimeClient::fetchUtcOffset()
{
  char url[128];

  if (strcmp(tz, "ip") == 0)
  {
    // Current UTC offset (seconds, DST included) + IANA name from public IP
    strncpy(url, "http://ip-api.com/json/?fields=status,message,offset,timezone", sizeof(url) - 1);
    url[sizeof(url) - 1] = '\0';
  }
  else
  {
    // Manual IANA zone: offset fields include DST for "now"
    snprintf(url, sizeof(url), "http://worldtime.timezone.io/api/timezone/%s", tz);
  }

  Serial.print(F("Offset lookup "));
  Serial.println(url);

  http.begin(wifiClient, url);
  http.setTimeout(8000);
  int httpCode = http.GET();
  String body;
  if (httpCode > 0)
    body = http.getString();
  http.end();

  if (httpCode != HTTP_CODE_OK)
  {
    snprintf(lastErr, sizeof(lastErr), "offset HTTP %d", httpCode);
    return false;
  }
  if (body.length() == 0)
  {
    strncpy(lastErr, "empty offset body", sizeof(lastErr) - 1);
    return false;
  }

  StaticJsonDocument<768> doc;
  DeserializationError err = deserializeJson(doc, body.c_str());
  if (err)
  {
    strncpy(lastErr, "offset JSON fail", sizeof(lastErr) - 1);
    return false;
  }

  if (strcmp(tz, "ip") == 0)
  {
    const char *status = doc["status"] | "";
    if (strcmp(status, "success") != 0)
    {
      const char *msg = doc["message"] | "ip-api fail";
      strncpy(lastErr, msg, sizeof(lastErr) - 1);
      lastErr[sizeof(lastErr) - 1] = '\0';
      return false;
    }
    utcOffsetSec = doc["offset"] | 0;
    const char *name = doc["timezone"] | "";
    if (name[0])
    {
      strncpy(resolvedTz, name, sizeof(resolvedTz) - 1);
      resolvedTz[sizeof(resolvedTz) - 1] = '\0';
    }
  }
  else
  {
    int raw_offset = doc["raw_offset"] | 0;
    int dst_offset = doc["dst_offset"] | 0;
    utcOffsetSec = (long)raw_offset + (long)dst_offset;
    strncpy(resolvedTz, tz, sizeof(resolvedTz) - 1);
    resolvedTz[sizeof(resolvedTz) - 1] = '\0';
    if (doc.containsKey("timezone"))
    {
      const char *name = doc["timezone"] | tz;
      strncpy(resolvedTz, name, sizeof(resolvedTz) - 1);
      resolvedTz[sizeof(resolvedTz) - 1] = '\0';
    }
  }

  Serial.print(F("UTC offset s="));
  Serial.println(utcOffsetSec);
  return true;
}

bool TimeClient::syncNow()
{
  Serial.println(F("NTP sync"));
  if (!ntpClient.forceUpdate())
  {
    // forceUpdate can fail on first try; attempt update()
    if (!ntpClient.update())
    {
      strncpy(lastErr, "NTP update failed", sizeof(lastErr) - 1);
      syncOk = false;
      return false;
    }
  }

  unsigned long utc = ntpClient.getEpochTime();
  if (utc < 100000UL)
  {
    strncpy(lastErr, "NTP time invalid", sizeof(lastErr) - 1);
    syncOk = false;
    return false;
  }

  if (!fetchUtcOffset())
  {
    syncOk = false;
    return false;
  }

  // Local wall time as epoch-like value for gmtime formatting (no +1 fudge)
  lastEpoch = utc + (unsigned long)utcOffsetSec;
  lastEpochTimeStamp = millis();
  lastSyncAt = lastEpochTimeStamp;
  syncOk = true;
  lastErr[0] = '\0';
  Serial.print(F("Local epoch="));
  Serial.println(lastEpoch);
  return true;
}

unsigned long TimeClient::GetCurrentTime()
{
  unsigned long timeNow = millis();
  if (timeNow >= timeToAsk)
  {
    timeToAsk = timeNow + askFrequency;
    syncNow();
  }

  if (lastEpoch != 0)
  {
    unsigned long elapsedMillis = millis() - lastEpochTimeStamp;
    currentTime = lastEpoch + (elapsedMillis / 1000UL);
  }
  return currentTime;
}

String TimeClient::testFetch()
{
  if (!syncNow())
  {
    String err = F("FAIL: ");
    err += lastErr;
    return err;
  }

  time_t t = (time_t)lastEpoch;
  struct tm *tmtime = gmtime(&t);
  char buf[128];
  snprintf(buf, sizeof(buf), "OK %04d-%02d-%02d %02d:%02d:%02d tz=%s offset=%lds",
           tmtime->tm_year + 1900, tmtime->tm_mon + 1, tmtime->tm_mday,
           tmtime->tm_hour, tmtime->tm_min, tmtime->tm_sec,
           resolvedTz[0] ? resolvedTz : tz, utcOffsetSec);
  return String(buf);
}

byte TimeClient::GetHours()
{
  int hours = (currentTime % 86400L) / 3600;
  if (!military)
  {
    if (hours == 0)
      hours = 12;
    if (hours > 12)
      hours -= 12;
  }
  return hours;
}

byte TimeClient::GetMinutes()
{
  return (currentTime % 3600) / 60;
}

byte TimeClient::GetSeconds()
{
  return currentTime % 60;
}

void TimeClient::PrintTime()
{
  Serial.print(F("The local time is: "));
  byte hh = GetHours();
  byte mm = GetMinutes();
  byte ss = GetSeconds();
  Serial.print(hh);
  Serial.print(':');
  if (mm < 10)
    Serial.print('0');
  Serial.print(mm);
  Serial.print(':');
  if (ss < 10)
    Serial.print('0');
  Serial.println(ss);
}
