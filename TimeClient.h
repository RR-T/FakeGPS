#ifndef __TIME_CLIENT_H__
#define __TIME_CLIENT_H__

#include <Arduino.h>

class TimeClient {
  public:
    TimeClient();
    void Setup(void);
    void setTimezone(const char *tz);
    void setAskFrequency(unsigned long ms);
    void forceSync(void);
    unsigned long GetCurrentTime();
    byte GetHours();
    byte GetMinutes();
    byte GetSeconds();
    void PrintTime();

    bool hasTime() const { return lastEpoch != 0; }
    bool lastSyncOk() const { return syncOk; }
    unsigned long lastSyncMillis() const { return lastSyncAt; }
    const char *lastError() const { return lastErr; }
    const char *timezone() const { return tz; }
    const char *resolvedTimezone() const { return resolvedTz; }
    long utcOffsetSeconds() const { return utcOffsetSec; }
    unsigned long askFrequencyMs() const { return askFrequency; }
    String testFetch();

  private:
    bool syncNow();
    bool fetchUtcOffset();

    char tz[65];
    char resolvedTz[65];
    long utcOffsetSec;
    unsigned long askFrequency;
    unsigned long timeToAsk;
    unsigned long lastEpoch;
    unsigned long lastEpochTimeStamp;
    unsigned long currentTime;
    bool syncOk;
    unsigned long lastSyncAt;
    char lastErr[48];
    bool military;
};

#endif
