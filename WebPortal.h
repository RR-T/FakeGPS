#ifndef WEB_PORTAL_H
#define WEB_PORTAL_H

#include <ESP8266WebServer.h>
#include "Config.h"
#include "TimeClient.h"

struct PortalRuntime {
  AppConfig *cfg;
  TimeClient *timeClient;
  bool *blanked;
  int *pirPinState;
  unsigned long *lastMotionMs;
  unsigned long *lastNmeaMs;
  void (*emitRealNmea)();
  void (*emitBlankNmea)();
  void (*requestWifiPortal)();
};

void webPortalBegin(ESP8266WebServer &server, PortalRuntime &rt);
void webPortalHandle(ESP8266WebServer &server);
const char *portalCss();

#endif
