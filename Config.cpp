#include "Config.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

static const char *CONFIG_PATH = "/config.json";

void configSetDefaults(AppConfig &cfg)
{
  strncpy(cfg.portalPassword, "nixie", sizeof(cfg.portalPassword) - 1);
  cfg.portalPassword[sizeof(cfg.portalPassword) - 1] = '\0';
  strncpy(cfg.hostname, "nixieclock", sizeof(cfg.hostname) - 1);
  cfg.hostname[sizeof(cfg.hostname) - 1] = '\0';
  strncpy(cfg.timezone, "ip", sizeof(cfg.timezone) - 1);
  cfg.timezone[sizeof(cfg.timezone) - 1] = '\0';
  cfg.syncIntervalMs = 60UL * 60UL * 1000UL;
  cfg.pirEnabled = false;
  cfg.pirTimeoutMs = 60UL * 60UL * 1000UL;
  cfg.blankHour = 0;
  cfg.blankMinute = 0;
}

bool configLoad(AppConfig &cfg)
{
  configSetDefaults(cfg);

  if (!LittleFS.begin())
  {
    Serial.println(F("LittleFS mount failed"));
    return false;
  }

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

  StaticJsonDocument<512> doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err)
  {
    Serial.println(F("Config JSON parse failed"));
    return false;
  }

  if (doc.containsKey("portalPassword"))
    strncpy(cfg.portalPassword, doc["portalPassword"] | "nixie", sizeof(cfg.portalPassword) - 1);
  if (doc.containsKey("hostname"))
    strncpy(cfg.hostname, doc["hostname"] | "nixieclock", sizeof(cfg.hostname) - 1);
  if (doc.containsKey("timezone"))
    strncpy(cfg.timezone, doc["timezone"] | "ip", sizeof(cfg.timezone) - 1);
  if (doc.containsKey("syncIntervalMs"))
    cfg.syncIntervalMs = doc["syncIntervalMs"] | cfg.syncIntervalMs;
  if (doc.containsKey("pirEnabled"))
    cfg.pirEnabled = doc["pirEnabled"] | false;
  if (doc.containsKey("pirTimeoutMs"))
    cfg.pirTimeoutMs = doc["pirTimeoutMs"] | cfg.pirTimeoutMs;
  if (doc.containsKey("blankHour"))
    cfg.blankHour = constrain((int)(doc["blankHour"] | 0), 0, 23);
  if (doc.containsKey("blankMinute"))
    cfg.blankMinute = constrain((int)(doc["blankMinute"] | 0), 0, 59);

  cfg.portalPassword[sizeof(cfg.portalPassword) - 1] = '\0';
  cfg.hostname[sizeof(cfg.hostname) - 1] = '\0';
  cfg.timezone[sizeof(cfg.timezone) - 1] = '\0';

  if (cfg.syncIntervalMs < 60000UL)
    cfg.syncIntervalMs = 60000UL;
  if (cfg.pirTimeoutMs < 1000UL)
    cfg.pirTimeoutMs = 1000UL;
  if (cfg.hostname[0] == '\0')
    strncpy(cfg.hostname, "nixieclock", sizeof(cfg.hostname) - 1);
  if (cfg.timezone[0] == '\0')
    strncpy(cfg.timezone, "ip", sizeof(cfg.timezone) - 1);
  if (cfg.portalPassword[0] == '\0')
    strncpy(cfg.portalPassword, "nixie", sizeof(cfg.portalPassword) - 1);

  return true;
}

bool configSave(const AppConfig &cfg)
{
  if (!LittleFS.begin())
    return false;

  StaticJsonDocument<512> doc;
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
