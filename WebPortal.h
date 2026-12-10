#ifndef WEB_PORTAL_H
#define WEB_PORTAL_H

#include <WebServer.h>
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
  void (*hostnameChanged)();
};

void webPortalBegin(WebServer &server, PortalRuntime &rt);
void webPortalHandle(WebServer &server);
const char *portalCss();

#endif
