#ifndef BOARD_PINS_H
#define BOARD_PINS_H

// Seeed XIAO ESP32S3 Plus (board: XIAO_ESP32S3_PLUS)
// https://wiki.seeedstudio.com/xiao_esp32s3_getting_started/

#ifndef LED_BUILTIN
#define LED_BUILTIN 21
#endif

// The XIAO ESP32S3 user LED (GPIO21) is active-low.
#ifndef LED_ON
#define LED_ON LOW
#endif
#ifndef LED_OFF
#define LED_OFF HIGH
#endif

// HC-SR501 PIR data out (3.3 V logic). Power module from 5V + GND.
#ifndef PIR_PIN
#define PIR_PIN D5  // GPIO6
#endif

// GPS NMEA out to clock (9600 8N1). Uses hardware UART1 TX only.
// Not D6/GPIO43: that is UART0 TX, where the boot ROM prints its log on every reset.
#ifndef NMEA_TX_PIN
#define NMEA_TX_PIN D4  // GPIO5
#endif

#ifndef NMEA_RX_PIN
#define NMEA_RX_PIN -1  // unused
#endif

#endif
