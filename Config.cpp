#include "Config.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

static const char *CONFIG_PATH = "/config.json";

void configSetDefaults(AppConfig &cfg)
{
  strlcpy(cfg.portalPassword, DEFAULT_PORTAL_PASSWORD, sizeof(cfg.portalPassword));
  strlcpy(cfg.hostname, "nixieclock", sizeof(cfg.hostname));
  strlcpy(cfg.timezone, "ip", sizeof(cfg.timezone));
  cfg.syncIntervalMs = 60UL * 60UL * 1000UL;
  cfg.pirEnabled = false;
  cfg.pirTimeoutMs = 60UL * 60UL * 1000UL;
  cfg.blankHour = 0;
  cfg.blankMinute = 0;
}

bool configPasswordAcceptable(const char *pw)
{
  size_t len = pw ? strlen(pw) : 0;
  return len >= MIN_PORTAL_PASSWORD_LEN && len < sizeof(AppConfig::portalPassword) &&
         strcmp(pw, DEFAULT_PORTAL_PASSWORD) != 0;
}

bool configUsingDefaultPassword(const AppConfig &cfg)
{
  return strcmp(cfg.portalPassword, DEFAULT_PORTAL_PASSWORD) == 0;
}

static void copyStr(char *dst, size_t len, JsonVariantConst v)
{
  if (v.is<const char *>())
    strlcpy(dst, v.as<const char *>(), len);
}

bool configLoad(AppConfig &cfg)
{
  configSetDefaults(cfg);

  // LittleFS is mounted once in setup(); never format here.
  if (!LittleFS.exists(CONFIG_PATH))
  {
    Serial.println(F("No config file, using defaults"));
    return configSave(cfg);
  }

  File f = LittleFS.open(CONFIG_PATH, "r");
  if (!f)
  {
    Serial.println(F("Failed to open config"));
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err)
  {
    Serial.println(F("Config JSON parse failed"));
    return false;
  }

  copyStr(cfg.portalPassword, sizeof(cfg.portalPassword), doc["portalPassword"]);
  copyStr(cfg.hostname, sizeof(cfg.hostname), doc["hostname"]);
  copyStr(cfg.timezone, sizeof(cfg.timezone), doc["timezone"]);
  if (doc["syncIntervalMs"].is<unsigned long>())
    cfg.syncIntervalMs = doc["syncIntervalMs"].as<unsigned long>();
  if (doc["pirEnabled"].is<bool>())
    cfg.pirEnabled = doc["pirEnabled"].as<bool>();
  if (doc["pirTimeoutMs"].is<unsigned long>())
    cfg.pirTimeoutMs = doc["pirTimeoutMs"].as<unsigned long>();
  if (doc["blankHour"].is<int>())
    cfg.blankHour = constrain(doc["blankHour"].as<int>(), 0, 23);
  if (doc["blankMinute"].is<int>())
    cfg.blankMinute = constrain(doc["blankMinute"].as<int>(), 0, 59);

  if (cfg.syncIntervalMs < 60000UL)
    cfg.syncIntervalMs = 60000UL;
  if (cfg.pirTimeoutMs < 1000UL)
    cfg.pirTimeoutMs = 1000UL;
  if (cfg.hostname[0] == '\0')
    strlcpy(cfg.hostname, "nixieclock", sizeof(cfg.hostname));
  if (cfg.timezone[0] == '\0')
    strlcpy(cfg.timezone, "ip", sizeof(cfg.timezone));
  if (cfg.portalPassword[0] == '\0')
    strlcpy(cfg.portalPassword, DEFAULT_PORTAL_PASSWORD, sizeof(cfg.portalPassword));

  return true;
}

bool configSave(const AppConfig &cfg)
{
  JsonDocument doc;
  doc["portalPassword"] = cfg.portalPassword;
  doc["hostname"] = cfg.hostname;
  doc["timezone"] = cfg.timezone;
  doc["syncIntervalMs"] = cfg.syncIntervalMs;
  doc["pirEnabled"] = cfg.pirEnabled;
  doc["pirTimeoutMs"] = cfg.pirTimeoutMs;
  doc["blankHour"] = cfg.blankHour;
  doc["blankMinute"] = cfg.blankMinute;

  File f = LittleFS.open(CONFIG_PATH, "w");
  if (!f)
  {
    Serial.println(F("Failed to write config"));
    return false;
  }
  serializeJson(doc, f);
  f.close();
  Serial.println(F("Config saved"));
  return true;
}
