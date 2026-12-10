# FakeGPS (NixieClock fork)

ESP32-S3 Fake-GPS time server for [PV Electronics](https://www.pvelectronics.co.uk) Nixie clocks, targeting the [Seeed XIAO ESP32S3 Plus](https://www.seeedstudio.com/XIAO-ESP32S3-Plus-p-6415.html).

Fork of [xSnowHeadx/FakeGPS](https://github.com/xSnowHeadx/FakeGPS): NMEA time feed over WiFi, plus a LAN config portal and optional PIR auto-blanking. Ported from ESP8266 NodeMCU to XIAO ESP32S3 Plus.

![IN-8_Nixie-Clock](pictures/IN-8_Nixie-Clock.png)

## What it does

The module keeps UTC from **NTP** (the ESP32's built-in SNTP client, `pool.ntp.org` with Google and Cloudflare as fallbacks), converts it to local time with the zone's DST rules, and emits a `$GPRMC` NMEA sentence at 9600 baud on **D4 (GPIO5)** at the start of every minute (within ~10 ms) for the clock’s GPS input. Set the clock’s UTC offset to **0** - local time is already applied on the ESP.

Timezone modes:

- **`ip` (default)** - the zone name (e.g. `Europe/London`) is looked up once from [ip-api.com](http://ip-api.com) at boot (geolocation of your public IP). Retried every 10 minutes if it fails; until it succeeds no time is sent (the clock keeps running on its own), the LED stays lit and the error shows in the portal.
- **IANA name** - e.g. `Europe/London`, looked up in a built-in table ([`TzTable.h`](TzTable.h)).
- **POSIX TZ string** - e.g. `GMT0BST,M3.5.0/1,M10.5.0`, for anything not in the table.

DST changes are applied locally at the exact moment they happen, and the clock keeps correct local time even if the internet goes away after the first sync. To refresh the zone table from your system's tzdata: `python3 tools/gen_tz_table.py > TzTable.h`.

On first boot (or when WiFi setup is forced) it opens SoftAP **`NixieClock-AP`** (open, no WiFi password). After joining your LAN it serves a password-protected portal at **`http://nixieclock.local`**.

## Fork features

- Always-on LAN portal (status, settings, tests) - HTTP Basic, user `admin`
- NTP + IP-geo, IANA or POSIX timezone (DST rules applied on the device)
- Firmware update from the portal (upload a `.bin`, no USB needed)
- HC-SR501 PIR blanking: after a timeout with no presence, keep sending a spoofed blank time so the clock’s blank window turns the tubes off
- Live status refresh (time, PIR pin, RSSI, blanked, since-motion, uptime) plus firmware version
- Double-reset or portal **Open WiFi setup** to re-enter the captive AP
- Static UI mockups in [`preview/`](preview/) (open `preview/index.html` or serve that folder locally)

## Blanking with PIR

1. On the **clock**, set a short blank/blackout window that includes the FakeGPS blank time (e.g. clock `00:00`-`00:30`, FakeGPS blank `00:00`).
2. In the portal, enable PIR and set the timeout (default **60 minutes**).
3. When motion stops past that timeout, FakeGPS keeps emitting the blank time every minute so the display stays off until someone is detected again.

PIR is **off** by default so a missing sensor does not blank the clock.

## Hardware (XIAO ESP32S3 Plus)

| Role | Connection |
|------|------------|
| Board | [Seeed XIAO ESP32S3 Plus](https://thepihut.com/products/seeed-xiao-esp32s3-plus) (attach the U.FL antenna) |
| Clock GPS input | 3.5 mm stereo plug: **5V**, **GND**, signal from **D4 (GPIO5)** @ 9600 baud |
| PIR (optional) | HC-SR501 **OUT → D5 (GPIO6)**, VCC → **5V**, GND → GND |

Pin defines live in [`BoardPins.h`](BoardPins.h). USB Serial (CDC) is used for debug logs; NMEA uses UART1 routed to D4. D6 (GPIO43, the pin labelled TX) is avoided because the ESP32-S3 boot ROM prints its log there on every reset.

Clock settings: GPS format, 9600 baud, UTC offset 0.

![FakeGPS case](pictures/FakeGPS_Case.jpg)

## First setup

1. Install [Arduino-ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/installing.html) (the version pinned in [`sketch.yaml`](sketch.yaml)), board **`XIAO_ESP32S3_PLUS`** (board id `XIAO_ESP32S3_Plus`).
2. In the board menu set **USB CDC On Boot: Enabled** (debug logs go over USB) and set **Partition Scheme: Default with spiffs (3MB APP/1.5MB SPIFFS)**. This matters: the board's default is a FAT scheme with no `spiffs` partition, so LittleFS (config in `/config.json`) would fail to mount. The spiffs scheme also has the two app slots that firmware updates need.
3. Power the board. With no saved WiFi (or after double-reset / **Open WiFi setup**), join SoftAP **`NixieClock-AP`** and open `http://192.168.4.1`.
4. Select your WiFi and set:
   - **Portal password** - LAN UI login, 8-32 characters (the field is never prefilled, since the setup AP is open)
   - **Hostname** - mDNS name, default `nixieclock` → `http://nixieclock.local`
   - **Timezone** - `ip`, an IANA zone such as `Europe/London`, or a POSIX TZ string
5. Save. The module joins your network.

Then open `http://<hostname>.local` (or the IP from Serial). Login: **`admin`** / your portal password.

If the password is still the default `nixie`, the portal only shows a **Set a portal password** form until you change it; nothing else (settings, tests, firmware upload) works until then.

## Portal defaults

| Setting | Default |
|---------|---------|
| Hostname | `nixieclock` |
| Portal password | `nixie` (must be changed before first use) |
| Timezone | `ip` |
| Sync interval | 60 minutes |
| PIR enabled | off |
| PIR timeout | 60 minutes |
| Blank time | `00:00` |

LAN portal sections: **Status**, **Time** (timezone, sync interval, Sync now), **PIR / blanking**, **Tests** (time status, send real/blank NMEA), **Device** (password, hostname, reboot, WiFi setup), **Firmware** (version, upload update).

All state-changing requests carry a per-boot token, so another web page can't use your browser's saved login to change settings or flash firmware.

## Firmware updates (OTA)

1. Build the firmware: **Sketch → Export Compiled Binary** in the Arduino IDE, or `arduino-cli compile --profile xiao_esp32s3_plus --export-binaries`, or download it from the GitHub Actions run.
2. In the portal's **Firmware** section, choose **`fake_GPS.ino.bin`** (the application image, *not* `fake_GPS.ino.merged.bin`) and press **Upload and update**.
3. The image is written to the spare app slot and checked; the device reboots into it only if the upload completed and verified. Settings are kept.

If a new build doesn't boot properly, reflash over USB. Bump `FW_VERSION` in [`Version.h`](Version.h) for each release so you can see what's running.

## Software / libraries

Arduino IDE + [esp32 by Espressif](https://github.com/espressif/arduino-esp32) (select **XIAO_ESP32S3_PLUS**). Sketch: `fake_GPS.ino` with `TimeClient.*`, `Config.*`, `WebPortal.*`, `BoardPins.h`, `TzTable.h`, `Version.h`.

Exact core and library versions are pinned in [`sketch.yaml`](sketch.yaml). With [arduino-cli](https://arduino.github.io/arduino-cli/) they are installed automatically by `arduino-cli compile --profile xiao_esp32s3_plus` (the sketch folder must be named `fake_GPS` to match the `.ino`). [GitHub Actions](.github/workflows/build.yml) builds every push with that profile and attaches the `.bin` files to the run.

**Bundled with the core:** WiFi, WebServer, HTTPClient, ESPmDNS, DNSServer, LittleFS

**Install separately:**

- [WiFiManager](https://github.com/tzapu/WiFiManager) (tzapu, ESP32-capable build)
- [ArduinoJson](https://arduinojson.org/) **v7.x**
- [ESP_DoubleResetDetector](https://github.com/khoih-prog/ESP_DoubleResetDetector) (khoih-prog; the datacute DoubleResetDetector is ESP8266-only)

## Notes

- Setup SoftAP is **open** (no WPA). Protect the LAN portal with the shared password.
- Fit the supplied antenna before relying on WiFi range.
- Double-reset within ~10 seconds forces the WiFi config portal again.
- Changing the hostname updates mDNS immediately; the name your router shows (DHCP) updates after a reboot.
- ip-api free use is for non-commercial projects; it is only called once per boot.
- The built-in LED is lit while there is no valid time or NTP has not synced for two intervals, and blinks on each NMEA sentence.
- Logic is 3.3 V; HC-SR501 OUT is typically fine into D5. Do not feed 5 V into GPIO.

## Upstream

Original project: [xSnowHeadx/FakeGPS](https://github.com/xSnowHeadx/FakeGPS) (SnowHead, ESP8266). This fork adds portal/PIR features and targets XIAO ESP32S3 Plus.
