#pragma once
// Pure drawing logic for the 32x8 matrix. No Arduino code here, so it can be
// tested on a PC (see test/).
#include <stdint.h>

namespace cf {

constexpr int W = 32;
constexpr int H = 8;

struct RGB {
  uint8_t r, g, b;
  bool operator==(const RGB& o) const { return r == o.r && g == o.g && b == o.b; }
};

struct Frame {
  RGB px[H][W];
  void clear();
  void set(int x, int y, RGB c);  // silently ignores out-of-range pixels
};

// Which screen is showing. Left / Right step through these in order.
enum class Page : uint8_t { Clock = 0, Battery = 1, Wifi = 2 };
constexpr int kPageCount = 3;

// What the little dot in the top-right corner shows.
enum class Status : uint8_t {
  Ok,        // recent sync from the time server: no dot
  RtcOnly,   // time came from the onboard clock chip, no server sync yet: amber dot
  Stale,     // last server sync is too old: red dot
};

struct State {
  bool valid;    // false = no time yet, draw "--:--"
  int hour;      // 0-23
  int minute;    // 0-59
  int second;    // 0-59
  int millisecond;  // 0-999 within the current second, for smooth motion
  bool use12h;
  Status status;
  RGB color;          // main colour: digits, outlines
  RGB secondsColor;   // the small seconds digits
  Page page;            // default (zero) is the clock
  int batteryPercent;   // 0-100, battery page
  bool batteryCharging; // battery page shows a charging screen instead of the percentage
  bool wifiConnected;   // Wi-Fi page
  int wifiRssi;         // dBm (negative), Wi-Fi page, only used when connected
  uint8_t wifiIp[4];    // Wi-Fi page, only used when connected
  uint32_t animationMs; // free-running milliseconds since boot, for effects not tied to the time
  bool calm;            // display is dim: no rolling digits, breathing colon, shine or pulse
  int darkness;         // 0-1000, how far to deepen the colours as the display dims (see darken())
};

void render(const State& s, Frame& f);

// Clock colour for a moment of the day, following the sun, in Dracula theme
// colours: red night, pink dawn, orange sunrise, yellow morning, cyan midday,
// yellow evening, orange sunset, pink dusk. All three arguments are minutes after
// local midnight.
RGB timeOfDayColor(int minuteOfDay, int sunriseMinute, int sunsetMinute);

// A deeper version of c for a dim display: the strongest channel stays and the
// weaker ones fall away, more so the weaker they are, so the colour keeps its hue
// with fewer LED channels lit. darkness runs 0 (unchanged) to 1000 (deepest).
RGB darken(RGB c, int darkness);

// Battery charge from a raw ADC reading, linear between the two calibration
// points and clamped to 0-100.
int batteryPercentFromRaw(int raw, int rawEmpty, int rawFull);

// Signal bars (1-4) for a connected Wi-Fi link's RSSI in dBm.
int signalBarsFromRssi(int rssi);

// Physical LED index on the TC001's serpentine chain:
// row 0 runs left to right, row 1 right to left, and so on.
inline int ledIndex(int x, int y) { return y * W + ((y & 1) ? (W - 1 - x) : x); }

}  // namespace cf
