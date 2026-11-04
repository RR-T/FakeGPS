#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>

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

#endif
