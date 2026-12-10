#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

// Shipped default. The LAN portal refuses everything except setting a new
// password until this has been changed.
#define DEFAULT_PORTAL_PASSWORD "nixie"
#define MIN_PORTAL_PASSWORD_LEN 8

struct AppConfig {
  char portalPassword[33];
  char hostname[33];
  char timezone[65];
  unsigned long syncIntervalMs;
  bool pirEnabled;
  unsigned long pirTimeoutMs;
  uint8_t blankHour;
  uint8_t blankMinute;
};

void configSetDefaults(AppConfig &cfg);
bool configLoad(AppConfig &cfg);
bool configSave(const AppConfig &cfg);
// 8..32 chars and not the default.
bool configPasswordAcceptable(const char *pw);
bool configUsingDefaultPassword(const AppConfig &cfg);

#endif
