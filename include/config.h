#pragma once
// ===========================================================================
//  EDIT THIS FILE before building. Everything the clock needs is set here at
//  compile time: there is no web page, no setup portal and no OTA updates.
// ===========================================================================

// ---- Network -------------------------------------------------------------
// Wi-Fi, the time server's address, an optional static IP and your location
// live in secrets.h, which git ignores: copy secrets.example.h to secrets.h
// and fill it in.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "Missing include/secrets.h: copy include/secrets.example.h to include/secrets.h and fill it in."
#endif

#define WIFI_HOSTNAME  "block-clock"

// How often to re-sync, in minutes. The ESP32 drifts roughly a second a day,
// so anything from 15 to 360 is fine.
#define SYNC_INTERVAL_MIN  60

// Show a red dot in the top-right corner if the last good sync is older than
// this many hours (your time server is down or unreachable).
#define STALE_AFTER_HOURS  24

// ---- Time zone ------------------------------------------------------------
// POSIX TZ string (handles daylight saving automatically). Examples:
//   US Eastern   "EST5EDT,M3.2.0,M11.1.0"
//   US Central   "CST6CDT,M3.2.0,M11.1.0"
//   US Mountain  "MST7MDT,M3.2.0,M11.1.0"
//   US Pacific   "PST8PDT,M3.2.0,M11.1.0"
//   Arizona      "MST7"
//   UK           "GMT0BST,M3.5.0/1,M10.5.0"
//   Central EU   "CET-1CEST,M3.5.0,M10.5.0/3"
//   UTC          "UTC0"
#define TZ_POSIX  "EST5EDT,M3.2.0,M11.1.0"

// ---- Display --------------------------------------------------------------
#define USE_12_HOUR  1   // 1 = 12-hour (no leading zero), 0 = 24-hour

// Clock colour. With USE_TIME_OF_DAY_COLOR 1 it follows the sun in Dracula theme
// colours: red at night, pink at dawn, orange at sunrise, yellow in the
// morning, cyan at midday, yellow in the evening, orange at sunset, pink at dusk.
// Sunrise and
// sunset are worked out on the clock from LATITUDE / LONGITUDE in secrets.h.
// With 0 it stays at CLOCK_COLOR (R, G, B, each 0-255).
#define USE_TIME_OF_DAY_COLOR  1
#define CLOCK_COLOR_R  255
#define CLOCK_COLOR_G  160
#define CLOCK_COLOR_B   40

// Colour of the small seconds digits: Dracula's off-white foreground, #F8F8F2.
// In a dark room (below DARKEN_BRIGHTNESS) they fade into the clock colour.
#define SECONDS_COLOR_R  248
#define SECONDS_COLOR_G  248
#define SECONDS_COLOR_B  242

// Auto-brightness limits (0-255). The light sensor picks a value between them.
#define BRIGHTNESS_MIN    2
#define BRIGHTNESS_MAX   90

// Below this brightness (0-255) the colours also darken as the display dims:
// the weaker colour channels fade out faster than the strongest, so each colour
// turns deeper instead of washing out, and everything drops to about half
// brightness by BRIGHTNESS_MIN. Set to 0 to dim by brightness alone.
#define DARKEN_BRIGHTNESS  20

// At or below roughly this brightness (0-255) the display goes calm: digits
// change without rolling, the colon stays on, and the battery shine and pulse
// stop. Set to 0 to keep the animations at every brightness.
#define CALM_BRIGHTNESS  20

// ---- Battery meter ----------------------------------------------------------
// Raw 12-bit readings (0-4095) of the battery pin at empty and full: AWTRIX's
// TC001 defaults (475 and 665 on a 0-1023 scale) times four. Units vary a
// little: if the meter is off, run `pio device monitor`, note the
// "Battery: raw" value when fully charged and when nearly flat, and put those
// numbers here.
#define BATTERY_RAW_EMPTY  1900
#define BATTERY_RAW_FULL   2660

// A charger pushes the reading above where a resting full battery sits, so
// above this the battery page shows a charging screen instead of a falsely high
// percentage (this TC001 reads about 2706 on charge). It only catches the later
// part of a charge: a nearly flat battery on charge can read below it at first.
#define BATTERY_RAW_CHARGING  2690
