#ifndef __TIME_CLIENT_H__
#define __TIME_CLIENT_H__

#include <Arduino.h>
#include <time.h>

// Wall-clock time from the ESP32's built-in SNTP client, with the timezone
// (and DST rules) applied locally from a POSIX TZ string. SNTP runs in the
// background, so nothing here blocks except the one-off "ip" zone lookup.
class TimeClient {
  public:
    TimeClient();

    // Start SNTP. Call once WiFi is up.
    void begin(const char *timezone, unsigned long syncIntervalMs);
    // Call from loop(): resolves the "ip" timezone when needed.
    void loop();

    // "ip", an IANA name (Europe/London), or a raw POSIX TZ string.
    void setTimezone(const char *timezone);
    void setSyncInterval(unsigned long ms);
    void forceSync();

    // True once NTP has synced and the timezone has been resolved. While the
    // zone is unknown nothing is sent, so the clock keeps its own time.
    bool hasTime() const;
    // Local time now. usec gets the sub-second part. False if !hasTime().
    bool now(struct tm &local, uint32_t *usec = nullptr) const;

    bool lastSyncOk() const;             // NTP synced within 2 intervals
    unsigned long lastSyncAgeMs() const; // ms since last NTP sync
    const char *lastError() const { return lastErr; }
    const char *timezone() const { return tz; }
    const char *resolvedTimezone() const { return resolvedTz; }
    const char *posixTimezone() const { return posixTz; }
    long utcOffsetSeconds() const;
    unsigned long syncIntervalMs() const { return syncInterval; }
    String status() const;

  private:
    enum TzState { TZ_PENDING, TZ_OK, TZ_FAILED };

    void applyTimezone();
    bool lookupIpTimezone(char *out, size_t outLen);
    void startSntp();

    char tz[65];
    char resolvedTz[65];
    char posixTz[65];
    char lastErr[64];
    TzState tzState;
    unsigned long syncInterval;
    unsigned long lastIpAttemptMs;
    bool ipAttempted;
    bool started;
};

#endif
