# FakeGPS (NixieClock fork)

ESP8266 Fake-GPS time server for [PV Electronics](https://www.pvelectronics.co.uk) Nixie clocks.

Fork of [xSnowHeadx/FakeGPS](https://github.com/xSnowHeadx/FakeGPS): same NMEA time feed over WiFi, plus a LAN config portal and optional PIR auto-blanking.

![IN-8_Nixie-Clock](pictures/IN-8_Nixie-Clock.png)

## What it does

The module gets UTC from **NTP** (`pool.ntp.org`), applies a timezone offset (with DST), and emits `$GPRMC` NMEA sentences at 9600 baud on **TXD1 (D4)** for the clock’s GPS input. Set the clock’s UTC offset to **0** - local time is already applied on the ESP.

Timezone modes:

- **`ip` (default)** - current UTC offset + zone name from [ip-api.com](http://ip-api.com) (geolocation of your public IP; offset already includes DST)
- **Manual IANA** - e.g. `Europe/London`; current `raw_offset + dst_offset` from [worldtime.timezone.io](http://worldtime.timezone.io) so DST still tracks when you override location

Offset is refreshed on the same schedule as NTP sync (default hourly). No `+1` second fudge.

On first boot (or when WiFi setup is forced) it opens SoftAP **`NixieClock-AP`** (open, no WiFi password). After joining your LAN it serves a password-protected portal at **`http://nixieclock.local`**.

## Fork features

- Always-on LAN portal (status, settings, tests) - HTTP Basic, user `admin`
- NTP + IP geo or manual IANA timezone (auto DST via offset refresh)
- HC-SR501 PIR blanking: after a timeout with no presence, keep sending a spoofed blank time so the clock’s blank window turns the tubes off
- Live status refresh (time, PIR pin, RSSI, blanked, since-motion, UTC offset)
- Double-reset or portal **Open WiFi setup** to re-enter the captive AP
- Static UI mockups in [`preview/`](preview/) (open `preview/index.html` or serve that folder locally)

## Blanking with PIR

1. On the **clock**, set a short blank/blackout window that includes the FakeGPS blank time (e.g. clock `00:00`-`00:30`, FakeGPS blank `00:00`).
2. In the portal, enable PIR and set the timeout (default **60 minutes**).
3. When motion stops past that timeout, FakeGPS keeps emitting the blank time every minute so the display stays off until someone is detected again.

PIR is **off** by default so a missing sensor does not blank the clock.

## Hardware

| Role | Connection |
|------|------------|
| ESP8266 | [NodeMCU](https://www.aliexpress.com/item/1PCS-ESP8266-NodeMCU-V3-Lua-WIFI-module-memory-32M-Flash-USB-serial-CH340G/32820380705.html) (or similar) |
| Clock GPS input | 3.5 mm stereo plug: **5V**, **GND**, signal from **TXD1 / GPIO2 / D4** @ 9600 baud |
| PIR (optional) | HC-SR501 **OUT → D5 (GPIO14)**, VCC → VIN/5V, GND → GND |

Clock settings: GPS format, 9600 baud, UTC offset 0.

![FakeGPS case](pictures/FakeGPS_Case.jpg)

## First setup

1. Flash the sketch (see [Software](#software--libraries)). Prefer a flash layout with **LittleFS** space - config is stored as `/config.json`.
2. Power the board. With no saved WiFi (or after double-reset / **Open WiFi setup**), join SoftAP **`NixieClock-AP`** and open `http://192.168.4.1`.
3. Select your WiFi and set:
   - **Portal password** - LAN UI login (firmware default `nixie` if never changed)
   - **Hostname** - mDNS name, default `nixieclock` → `http://nixieclock.local`
   - **Timezone** - `ip` or an IANA zone such as `Europe/London`
4. Save. The module joins your network.

Then open `http://<hostname>.local` (or the IP from Serial). Login: **`admin`** / your portal password.

## Portal defaults

| Setting | Default |
|---------|---------|
| Hostname | `nixieclock` |
| Portal password | `nixie` |
| Timezone | `ip` |
| Sync interval | 60 minutes |
| PIR enabled | off |
| PIR timeout | 60 minutes |
| Blank time | `00:00` |

LAN portal sections: **Status**, **Time** (timezone, sync interval, Sync now), **PIR / blanking**, **Tests** (NTP/offset, send real/blank NMEA), **Device** (password, hostname, reboot, WiFi setup).

## Software / libraries

Arduino IDE + [ESP8266 core](https://github.com/esp8266/Arduino). Sketch: `fake_GPS.ino` with `TimeClient.*`, `Config.*`, `WebPortal.*`.

**Bundled with the core:** ESP8266WiFi, ESP8266WebServer, ESP8266HTTPClient, ESP8266mDNS, DNSServer, LittleFS

**Install separately:**

- [WiFiManager](https://github.com/tzapu/WiFiManager) (tzapu)
- [ArduinoJson](https://arduinojson.org/) **v6.x**
- [NTPClient](https://github.com/arduino-libraries/NTPClient)
- [DoubleResetDetector](https://github.com/datacute/DoubleResetDetector)

## Notes

- Setup SoftAP is **open** (no WPA). Protect the LAN portal with the shared password.
- ESP8266 SoftAP/STA does not reliably support **WPA3-only** networks - use WPA2 or mixed WPA2/WPA3 on the router.
- Double-reset within ~10 seconds forces the WiFi config portal again.
- Changing hostname in the portal may need a reboot before mDNS picks it up.
- ip-api free use is for non-commercial projects; keep sync intervals modest (default 1 hour is fine).

## Upstream

Original project and write-up: [xSnowHeadx/FakeGPS](https://github.com/xSnowHeadx/FakeGPS) (SnowHead, 2022). Later upstream also moved off WorldTimeAPI to NTP + IP offset; this fork keeps a LAN portal/PIR layer on that model.
