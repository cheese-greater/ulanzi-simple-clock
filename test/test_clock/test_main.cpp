// Host-side tests: run with `pio test -e native`.
// Draws each clock face as text so you can see the layout, and checks the
// NTP parser against hand-built packets.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "clockface.h"
#include "ntp_packet.h"
#include "solar.h"

static void print(const cf::Frame& f, const char* title) {
  printf("\n%s\n+", title);
  for (int x = 0; x < cf::W; ++x) printf("-");
  printf("+\n");
  for (int y = 0; y < cf::H; ++y) {
    printf("|");
    for (int x = 0; x < cf::W; ++x) {
      const cf::RGB& c = f.px[y][x];
      if (c.r == 0 && c.g == 0 && c.b == 0) printf(" ");
      else if (c.r == 255 && c.g == 0 && c.b == 0) printf("R");
      else if (c.r == 255 && c.g == 120 && c.b == 0) printf("A");
      else if (c.r == 0 && c.g == 200 && c.b == 0) printf("G");
      else if (c.r == 150 && c.g == 150 && c.b == 150) printf("s");
      else if (c.r < 128) printf(".");
      else printf("#");
    }
    printf("|\n");
  }
  printf("+");
  for (int x = 0; x < cf::W; ++x) printf("-");
  printf("+\n");
}

static cf::State base() {
  cf::State s{};
  s.valid = true;
  s.hour = 13;
  s.minute = 47;
  s.second = 30;
  s.millisecond = 500;
  s.use12h = false;
  s.status = cf::Status::Ok;
  s.color = {255, 160, 40};
  s.secondsColor = {150, 150, 150};
  s.animationMs = 2000;  // between battery shines, so the fill shows its plain colours
  return s;
}

static int litCount(const cf::Frame& f) {
  int n = 0;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if (f.px[y][x].r || f.px[y][x].g || f.px[y][x].b) ++n;
  return n;
}

static bool dark(const cf::RGB& c) { return c.r == 0 && c.g == 0 && c.b == 0; }

void test_faces() {
  const cf::RGB plain{150, 150, 150};
  cf::Frame f;
  cf::State s = base();
  cf::render(s, f);
  print(f, "13:47:30");
  // The clock digits use all eight rows, including the bottom one.
  bool bottomRowUsed = false;
  for (int x = 0; x < 22; ++x)
    if (!dark(f.px[7][x])) bottomRowUsed = true;
  TEST_ASSERT_TRUE(bottomRowUsed);

  // Seconds sit in their own colour at the right, on the digits' baseline,
  // two columns clear of the minutes and two of the right edge.
  s.hour = 9;
  s.minute = 5;
  s.second = 58;
  cf::render(s, f);
  print(f, "09:05:58");
  int secondsPixels = 0;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if (f.px[y][x] == plain) {
        ++secondsPixels;
        TEST_ASSERT_TRUE(x >= 23 && x <= 29 && y >= 3 && y <= 7);
      }
  TEST_ASSERT_TRUE(secondsPixels > 10);
  for (int y = 0; y < cf::H; ++y) {
    for (int x = 21; x <= 22; ++x) TEST_ASSERT_TRUE(dark(f.px[y][x]));
    for (int x = 30; x <= 31; ++x) TEST_ASSERT_TRUE(dark(f.px[y][x]));
  }

  s = base();
  s.use12h = true;
  cf::render(s, f);
  print(f, "12h, 1:47 (leading digit blank)");
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < 4; ++x) TEST_ASSERT_TRUE(dark(f.px[y][x]));

  s = base();
  s.valid = false;
  cf::render(s, f);
  print(f, "No time yet");

  s = base();
  s.status = cf::Status::RtcOnly;
  s.hour = 0;
  s.minute = 0;
  s.second = 0;
  s.millisecond = 999;
  cf::render(s, f);
  print(f, "00:00:00, running on RTC (amber dot)");
  TEST_ASSERT_TRUE(f.px[0][31] == (cf::RGB{255, 120, 0}));

  s.status = cf::Status::Stale;
  s.hour = 23;
  s.minute = 59;
  s.second = 59;
  cf::render(s, f);
  print(f, "23:59:59, stale (red dot)");
  TEST_ASSERT_TRUE(f.px[0][31] == (cf::RGB{255, 0, 0}));

  s.use12h = true;
  s.hour = 12;
  cf::render(s, f);
  print(f, "12h, 12:59:59");
}

static int countColor(const cf::Frame& f, cf::RGB color) {
  int n = 0;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if (f.px[y][x] == color) ++n;
  return n;
}

// How far the battery fill reaches: its rightmost column in the top fill row,
// which no percentage digit touches. Cut-out glyph pixels drawn on the empty
// part (outline colour or bolt yellow) are not fill.
static int fillColumns(const cf::Frame& f, const cf::State& s) {
  const cf::RGB boltYellow{255, 220, 0};
  int columns = 0;
  for (int x = 1; x <= 29; ++x) {
    const cf::RGB& c = f.px[1][x];
    if (!dark(c) && !(c == s.color) && !(c == boltYellow)) columns = x;
  }
  return columns;
}

void test_battery_page() {
  const cf::RGB green{0, 200, 0}, red{255, 0, 0}, yellow{255, 220, 0};
  cf::Frame f;
  cf::State s = base();
  s.page = cf::Page::Battery;

  s.batteryPercent = 100;
  cf::render(s, f);
  print(f, "Battery 100%");
  TEST_ASSERT_EQUAL(29, fillColumns(f, s));
  TEST_ASSERT_TRUE(f.px[1][1] == red);     // empty end is red...
  TEST_ASSERT_TRUE(f.px[1][29] == green);  // ...full end is green
  TEST_ASSERT_TRUE(f.px[1][15].r > 200 && f.px[1][15].g > 100);  // amber in the middle
  TEST_ASSERT_TRUE(f.px[6][1] == f.px[1][1]);                    // fill is six rows tall
  TEST_ASSERT_TRUE(f.px[3][31] == s.color);                      // terminal nub
  // "100%" centred (x 8-22) and cut out of the fill.
  TEST_ASSERT_TRUE(dark(f.px[2][9]));   // top of the "1"
  TEST_ASSERT_FALSE(dark(f.px[2][8]));  // fill beside it
  TEST_ASSERT_TRUE(dark(f.px[2][22]));  // the "%"

  s.batteryPercent = 87;
  cf::render(s, f);
  print(f, "Battery 87%");
  TEST_ASSERT_EQUAL(25, fillColumns(f, s));

  s.batteryPercent = 35;
  cf::render(s, f);
  print(f, "Battery 35%");
  TEST_ASSERT_EQUAL(10, fillColumns(f, s));
  TEST_ASSERT_EQUAL(0, f.px[1][10].b);
  TEST_ASSERT_TRUE(f.px[1][10].g < 120);  // the tip is still on the red side
  TEST_ASSERT_TRUE(f.px[2][20] == s.color);  // "%" over the empty part is lit

  s.batteryPercent = 4;
  s.animationMs = 600;  // peak of the low-battery pulse
  cf::render(s, f);
  print(f, "Battery 4% (one column, pulsing)");
  TEST_ASSERT_EQUAL(1, fillColumns(f, s));
  TEST_ASSERT_TRUE(f.px[1][1] == red);
  s.animationMs = 0;  // bottom of the pulse: dimmer but still lit
  cf::render(s, f);
  TEST_ASSERT_TRUE(f.px[1][1].r > 0 && f.px[1][1].r < 255);
  s.animationMs = 2000;

  s.batteryPercent = 0;
  cf::render(s, f);
  print(f, "Battery 0%");
  TEST_ASSERT_EQUAL(0, fillColumns(f, s));
  TEST_ASSERT_TRUE(f.px[2][12] == s.color);  // "0%" centred at x 12-18

  // The shine brightens a column as it passes.
  s.batteryPercent = 100;
  s.animationMs = 4600;  // shine centred on fill column 11 (x 12)
  cf::render(s, f);
  TEST_ASSERT_TRUE(f.px[1][12].b > 100);

  // The stale dot still shows on this page.
  s.status = cf::Status::Stale;
  cf::render(s, f);
  TEST_ASSERT_TRUE(f.px[0][31] == red);

  // Charging: a bolt instead of the percentage, and a fill that keeps growing.
  s.status = cf::Status::Ok;
  s.batteryCharging = true;
  s.batteryPercent = 100;
  s.animationMs = 0;
  cf::render(s, f);
  print(f, "Battery charging (fill just starting)");
  TEST_ASSERT_EQUAL(1, fillColumns(f, s));
  TEST_ASSERT_TRUE(f.px[4][13] == yellow);  // middle of the bolt, over the empty part
  TEST_ASSERT_TRUE(dark(f.px[2][9]));       // no percentage digits
  s.animationMs = 1000;
  cf::render(s, f);
  print(f, "Battery charging (half way)");
  TEST_ASSERT_EQUAL(15, fillColumns(f, s));
  s.animationMs = 2300;  // holding full before starting again
  cf::render(s, f);
  print(f, "Battery charging (full)");
  TEST_ASSERT_EQUAL(29, fillColumns(f, s));
  TEST_ASSERT_TRUE(f.px[1][29] == green);
  TEST_ASSERT_TRUE(dark(f.px[4][13]));  // bolt cut out of the full fill
  s.calm = true;  // calm: sits full
  s.animationMs = 0;
  cf::render(s, f);
  TEST_ASSERT_EQUAL(29, fillColumns(f, s));
  s.calm = false;
  s.batteryCharging = false;

  TEST_ASSERT_EQUAL(0, cf::batteryPercentFromRaw(400, 475, 665));
  TEST_ASSERT_EQUAL(0, cf::batteryPercentFromRaw(475, 475, 665));
  TEST_ASSERT_EQUAL(50, cf::batteryPercentFromRaw(570, 475, 665));
  TEST_ASSERT_EQUAL(100, cf::batteryPercentFromRaw(665, 475, 665));
  TEST_ASSERT_EQUAL(100, cf::batteryPercentFromRaw(900, 475, 665));
  TEST_ASSERT_EQUAL(0, cf::batteryPercentFromRaw(600, 665, 665));  // bad calibration
}

static bool rainGreen(const cf::RGB& c) { return c.g > c.r && c.g > c.b; }

static int rainCount(const cf::Frame& f) {
  int n = 0;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if (rainGreen(f.px[y][x])) ++n;
  return n;
}

void test_wifi_page() {
  const cf::RGB red{255, 0, 0};
  cf::Frame f, later;
  cf::State s = base();
  s.page = cf::Page::Wifi;
  s.wifiIp[0] = 192;
  s.wifiIp[1] = 168;
  s.wifiIp[2] = 1;
  s.wifiIp[3] = 123;

  // Connected: rain plus the IP. "192.168.1.123" is 46 columns wide and
  // scrolls in from the right at one column per 180 ms.
  s.wifiConnected = true;
  s.wifiRssi = -52;
  s.animationMs = 180 * 32;  // the address starts at x 0
  cf::render(s, f);
  print(f, "Wi-Fi connected, 192.168.1.123 starting at x 0, heavy rain");
  // "1" is 010 / 110 / 010 / 010 / 111 at x 0-2, rows 2-6.
  TEST_ASSERT_TRUE(f.px[2][1] == s.color);
  TEST_ASSERT_TRUE(f.px[3][0] == s.color);
  TEST_ASSERT_TRUE(f.px[2][0].g <= 51);  // around the text the rain is dimmed to a fifth
  TEST_ASSERT_TRUE(f.px[1][1].g <= 51);
  s.animationMs += 180 * 4;  // four columns later the "1" has gone and the "9" is at x 0
  cf::render(s, later);
  print(later, "Wi-Fi connected, 720 ms later");
  for (int x = 0; x < 3; ++x) TEST_ASSERT_TRUE(later.px[2][x] == s.color);  // top of the "9"

  // Rain gets heavier with a stronger signal; sum over many frames to smooth it out.
  int heavy = 0, light = 0;
  for (uint32_t ms = 0; ms < 20000; ms += 250) {
    s.animationMs = ms;
    s.wifiRssi = -52;
    cf::render(s, f);
    heavy += rainCount(f);
    s.wifiRssi = -90;
    cf::render(s, f);
    light += rainCount(f);
  }
  TEST_ASSERT_TRUE(heavy > light * 2);
  TEST_ASSERT_TRUE(light > 0);
  s.wifiRssi = -52;

  // Calm: the rain stands still, but the address still scrolls so it can be read.
  s.calm = true;
  s.animationMs = 1000;
  cf::render(s, f);
  s.animationMs = 1700;
  cf::render(s, later);
  // Row 0 is clear of the text and its halo, so any change there would be rain moving.
  int rainMoved = 0, rainOnTopRow = 0, textMoved = 0;
  for (int x = 0; x < cf::W - 1; ++x) {
    if (!(f.px[0][x] == later.px[0][x])) ++rainMoved;
    if (rainGreen(f.px[0][x])) ++rainOnTopRow;
  }
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if ((f.px[y][x] == s.color) != (later.px[y][x] == s.color)) ++textMoved;
  TEST_ASSERT_EQUAL(0, rainMoved);
  TEST_ASSERT_TRUE(rainOnTopRow > 0);
  TEST_ASSERT_TRUE(textMoved > 0);
  s.calm = false;

  // Not connected: static behind a centred red "OFFLINE" (x 2-28).
  s.wifiConnected = false;
  s.animationMs = 5000;
  cf::render(s, f);
  print(f, "Wi-Fi not connected");
  TEST_ASSERT_TRUE(f.px[2][3] == red);  // top of the "O"
  TEST_ASSERT_TRUE(f.px[2][2].r <= 28);  // static beside it dimmed to a fifth
  TEST_ASSERT_TRUE(f.px[6][28] == red); // bottom-right of the "E"
  TEST_ASSERT_EQUAL(0, rainCount(f));
  int grey = 0;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if (!dark(f.px[y][x]) && f.px[y][x].r == f.px[y][x].g && f.px[y][x].g == f.px[y][x].b) ++grey;
  TEST_ASSERT_TRUE(grey > 10);
  s.animationMs = 5090;  // next static frame
  cf::render(s, later);
  int changed = 0;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x)
      if (!(f.px[y][x] == later.px[y][x])) ++changed;
  TEST_ASSERT_TRUE(changed > 10);
  s.calm = true;  // calm: no static
  cf::render(s, f);
  TEST_ASSERT_EQUAL(0, litCount(f) - countColor(f, red));

  TEST_ASSERT_EQUAL(4, cf::signalBarsFromRssi(-40));
  TEST_ASSERT_EQUAL(4, cf::signalBarsFromRssi(-55));
  TEST_ASSERT_EQUAL(3, cf::signalBarsFromRssi(-67));
  TEST_ASSERT_EQUAL(2, cf::signalBarsFromRssi(-78));
  TEST_ASSERT_EQUAL(1, cf::signalBarsFromRssi(-95));
}

// No page may draw on the corner dot, whatever values it is given.
void test_pages_leave_corner_free() {
  cf::Frame f;
  cf::State s = base();
  s.page = cf::Page::Battery;
  for (int percent = -5; percent <= 105; ++percent) {
    s.batteryPercent = percent;
    cf::render(s, f);
    TEST_ASSERT_EQUAL(0, f.px[0][31].r + f.px[0][31].g + f.px[0][31].b);
  }
  s.page = cf::Page::Wifi;
  for (int connected = 0; connected < 2; ++connected)
    for (int rssi = -120; rssi <= 10; ++rssi) {
      s.wifiConnected = connected;
      s.wifiRssi = rssi;
      cf::render(s, f);
      TEST_ASSERT_EQUAL(0, f.px[0][31].r + f.px[0][31].g + f.px[0][31].b);
    }
}

// Changing digits roll in, staying inside their rows, and land exactly in place.
void test_rolling_digits() {
  cf::Frame settled, rolling;
  cf::State s = base();
  s.hour = 13;
  s.minute = 0;
  s.second = 0;
  s.millisecond = 999;
  cf::render(s, settled);
  s.millisecond = 120;
  cf::render(s, rolling);
  print(rolling, "12:59:59 -> 13:00:00 rolling");
  // The hour tens digit (1) does not change, so it is identical mid-roll.
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < 4; ++x) TEST_ASSERT_TRUE(rolling.px[y][x] == settled.px[y][x]);
  // The minute digits are moving, so they differ from the settled frame.
  bool moving = false;
  for (int y = 0; y < cf::H; ++y)
    for (int x = 17; x < 21; ++x)
      if (!(rolling.px[y][x] == settled.px[y][x])) moving = true;
  TEST_ASSERT_TRUE(moving);

  s.minute = 59;
  s.second = 59;
  s.millisecond = 999;
  cf::render(s, settled);
  s.millisecond = 100;
  cf::render(s, rolling);
  print(rolling, "13:59:58 -> 13:59:59 rolling");
  // Only the seconds' ones digit moves; it stays inside the seconds rows.
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < 27; ++x)
      if (x != 10) TEST_ASSERT_TRUE(rolling.px[y][x] == settled.px[y][x]);  // 10 is the breathing colon
  for (int y = 0; y < 3; ++y)
    for (int x = 23; x < cf::W; ++x) TEST_ASSERT_TRUE(dark(rolling.px[y][x]));
}

// When the display is dim nothing moves: digits switch at once, the colon
// stays on, and the battery has no shine or pulse.
void test_calm() {
  cf::Frame settled, early;
  cf::State s = base();
  s.calm = true;
  s.hour = 13;
  s.minute = 0;
  s.second = 0;
  s.millisecond = 999;
  cf::render(s, settled);
  for (int millisecond = 0; millisecond < 1000; millisecond += 25) {
    s.millisecond = millisecond;
    cf::render(s, early);
    for (int y = 0; y < cf::H; ++y)
      for (int x = 0; x < cf::W; ++x) TEST_ASSERT_TRUE(early.px[y][x] == settled.px[y][x]);
  }
  s.second = 1;  // odd second: the lively colon would be dimmed here
  cf::render(s, early);
  TEST_ASSERT_TRUE(early.px[2][10] == settled.px[2][10]);

  s = base();
  s.calm = true;
  s.page = cf::Page::Battery;
  s.batteryPercent = 100;
  s.animationMs = 2000;  // no shine at this moment anyway
  cf::render(s, settled);
  for (uint32_t ms = 0; ms < 8000; ms += 50) {
    s.animationMs = ms;
    cf::render(s, early);
    TEST_ASSERT_TRUE(early.px[3][5] == settled.px[3][5]);
  }
  s.batteryPercent = 5;
  s.animationMs = 0;  // bottom of the lively pulse
  cf::render(s, early);
  TEST_ASSERT_TRUE(early.px[3][1] == (cf::RGB{255, 0, 0}));
}

static cf::RGB timeOfDay(int hour, int minute) {
  // Mid-June in Cleveland: sunrise 5:52, sunset 21:01.
  return cf::timeOfDayColor(hour * 60 + minute, 5 * 60 + 52, 21 * 60 + 1);
}

void test_time_of_day_color() {
  // Dracula theme: red night, pink twilight, orange at the horizon, cyan midday.
  const cf::RGB red{255, 85, 85}, pink{255, 121, 198}, orange{255, 184, 108}, cyan{140, 235, 255};
  TEST_ASSERT_TRUE(timeOfDay(2, 0) == red);
  TEST_ASSERT_TRUE(timeOfDay(23, 30) == red);
  // At the darkest setting the night colour is left with only its red channel.
  const cf::RGB deepNight = cf::darken(red, 1000);
  TEST_ASSERT_EQUAL(255, deepNight.r);
  TEST_ASSERT_TRUE(deepNight.g < 5 && deepNight.b < 5);
  TEST_ASSERT_TRUE(timeOfDay(5, 7) == pink);   // 45 minutes before sunrise
  TEST_ASSERT_TRUE(timeOfDay(5, 52) == orange);
  TEST_ASSERT_TRUE(timeOfDay(13, 26) == cyan);  // halfway between sunrise and sunset
  TEST_ASSERT_TRUE(timeOfDay(21, 1) == orange);
  TEST_ASSERT_TRUE(timeOfDay(21, 46) == pink);  // 45 minutes after sunset
  // Changes are gradual: one minute never jumps a channel by more than a few steps.
  for (int minute = 1; minute < 1440; ++minute) {
    const cf::RGB a = cf::timeOfDayColor(minute - 1, 352, 1261), b = cf::timeOfDayColor(minute, 352, 1261);
    TEST_ASSERT_TRUE(abs(a.r - b.r) <= 4 && abs(a.g - b.g) <= 4 && abs(a.b - b.b) <= 4);
  }
}

void test_sun_times() {
  // Cleveland (41.48 N, 81.68 W), checked against published tables to a few minutes.
  double rise, set;
  TEST_ASSERT_TRUE(solar::sunTimesUtc(166, 41.48, -81.68, rise, set));  // June 15
  TEST_ASSERT_INT_WITHIN(4, 9 * 60 + 52, (int)rise);                     // 5:52 EDT
  TEST_ASSERT_INT_WITHIN(4, 25 * 60 + 2, (int)set);                      // 21:02 EDT, after UTC midnight
  TEST_ASSERT_TRUE(solar::sunTimesUtc(15, 41.48, -81.68, rise, set));   // January 15
  TEST_ASSERT_INT_WITHIN(4, 12 * 60 + 50, (int)rise);                    // 7:50 EST
  TEST_ASSERT_INT_WITHIN(4, 22 * 60 + 21, (int)set);                     // 17:21 EST
  // Midwinter above the Arctic Circle: no sunrise at all.
  TEST_ASSERT_FALSE(solar::sunTimesUtc(355, 75.0, 0.0, rise, set));
}

// No digit ever touches the corner dot, at any moment of a roll.
void test_no_overlap_with_corner() {
  cf::Frame f;
  for (int h = 0; h < 24; ++h)
    for (int mi = 0; mi < 60; mi += 7)
      for (int millisecond = 0; millisecond < 1000; millisecond += 50) {
        cf::State s = base();
        s.hour = h;
        s.minute = mi;
        s.second = 0;
        s.millisecond = millisecond;
        cf::render(s, f);
        TEST_ASSERT_TRUE(dark(f.px[0][31]));
      }
}

void test_led_index() {
  TEST_ASSERT_EQUAL(0, cf::ledIndex(0, 0));
  TEST_ASSERT_EQUAL(31, cf::ledIndex(31, 0));
  TEST_ASSERT_EQUAL(63, cf::ledIndex(0, 1));   // row 1 runs right to left
  TEST_ASSERT_EQUAL(32, cf::ledIndex(31, 1));
  TEST_ASSERT_EQUAL(255, cf::ledIndex(0, 7));
  TEST_ASSERT_EQUAL(224, cf::ledIndex(31, 7));
}

static void put32(uint8_t* p, uint32_t v) {
  p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v;
}

static void makeReply(uint8_t* r, uint64_t token, uint32_t secs, uint32_t frac) {
  memset(r, 0, ntp::kPacketSize);
  r[0] = (0 << 6) | (4 << 3) | 4;  // server
  r[1] = 2;                        // stratum 2
  put32(r + 24, (uint32_t)(token >> 32));
  put32(r + 28, (uint32_t)token);
  put32(r + 40, secs);
  put32(r + 44, frac);
}

void test_ntp() {
  const uint64_t token = 0x0123456789ABCDEFULL;
  uint8_t req[ntp::kPacketSize];
  ntp::buildRequest(req, token);
  TEST_ASSERT_EQUAL_HEX8(0x23, req[0]);
  TEST_ASSERT_EQUAL_HEX8(0x01, req[40]);
  TEST_ASSERT_EQUAL_HEX8(0xEF, req[47]);

  uint8_t r[ntp::kPacketSize];
  int64_t sec;
  uint32_t us;

  // 2026-12-07 00:00:00 UTC = Unix 1796601600 -> NTP 4005590400
  makeReply(r, token, 4005590400u, 0x80000000u);
  TEST_ASSERT_EQUAL(ntp::Result::Ok, ntp::parseReply(r, sizeof(r), token, sec, us));
  TEST_ASSERT_EQUAL_INT64(1796601600LL, sec);
  TEST_ASSERT_EQUAL_UINT32(500000, us);

  // After the 2036 rollover: NTP seconds wrap. 2040-01-01 = Unix 2208988800.
  // NTP era 1 seconds = 2208988800 + 2208988800 - 2^32 = 123010304
  makeReply(r, token, 123010304u, 0);
  TEST_ASSERT_EQUAL(ntp::Result::Ok, ntp::parseReply(r, sizeof(r), token, sec, us));
  TEST_ASSERT_EQUAL_INT64(2208988800LL, sec);

  makeReply(r, token ^ 1, 4005590400u, 0);
  TEST_ASSERT_EQUAL(ntp::Result::TokenMismatch, ntp::parseReply(r, sizeof(r), token, sec, us));

  makeReply(r, token, 4005590400u, 0);
  r[1] = 0;
  TEST_ASSERT_EQUAL(ntp::Result::BadStratum, ntp::parseReply(r, sizeof(r), token, sec, us));

  makeReply(r, token, 4005590400u, 0);
  r[0] |= 0xC0;
  TEST_ASSERT_EQUAL(ntp::Result::Unsynchronized, ntp::parseReply(r, sizeof(r), token, sec, us));

  makeReply(r, token, 4005590400u, 0);
  r[0] = (r[0] & ~7) | 3;
  TEST_ASSERT_EQUAL(ntp::Result::NotServerMode, ntp::parseReply(r, sizeof(r), token, sec, us));

  TEST_ASSERT_EQUAL(ntp::Result::TooShort, ntp::parseReply(r, 40, token, sec, us));
}

// Dimming deepens colours: the strongest channel stays, weaker ones fade
// faster, and the corner dot keeps its own colour so amber never reads as red.
void test_darken() {
  const cf::RGB purple{194, 151, 255}, white{248, 248, 248}, black{0, 0, 0};
  TEST_ASSERT_TRUE(cf::darken(purple, 0) == purple);
  TEST_ASSERT_TRUE(cf::darken(white, 1000) == white);
  TEST_ASSERT_TRUE(cf::darken(black, 1000) == black);

  const cf::RGB half = cf::darken(purple, 500), deep = cf::darken(purple, 1000);
  TEST_ASSERT_EQUAL(255, deep.b);
  TEST_ASSERT_TRUE(deep.r < half.r && half.r < purple.r);
  TEST_ASSERT_TRUE(deep.g < half.g && half.g < purple.g);
  TEST_ASSERT_TRUE(deep.g * 1000 / purple.g < deep.r * 1000 / purple.r);  // weaker channel fades faster
  TEST_ASSERT_TRUE(cf::darken(purple, 5000) == deep);                      // clamped

  cf::Frame f;
  cf::State s = base();
  // Full dark: the seconds take the clock colour, so a red night clock is all red.
  s.color = {255, 85, 85};
  s.darkness = 1000;
  cf::render(s, f);
  print(f, "Full dark, red night colour");
  const cf::RGB deepRed = cf::darken(s.color, 1000);
  TEST_ASSERT_TRUE(f.px[3][23] == deepRed);  // top-left of the seconds' tens digit
  s.darkness = 0;
  cf::render(s, f);
  TEST_ASSERT_TRUE(f.px[3][23] == s.secondsColor);  // bright room: off-white as before

  s = base();
  s.status = cf::Status::RtcOnly;
  s.darkness = 1000;
  cf::render(s, f);
  TEST_ASSERT_TRUE(f.px[0][31] == (cf::RGB{255, 120, 0}));
}

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_faces);
  RUN_TEST(test_no_overlap_with_corner);
  RUN_TEST(test_battery_page);
  RUN_TEST(test_rolling_digits);
  RUN_TEST(test_calm);
  RUN_TEST(test_time_of_day_color);
  RUN_TEST(test_sun_times);
  RUN_TEST(test_wifi_page);
  RUN_TEST(test_pages_leave_corner_free);
  RUN_TEST(test_led_index);
  RUN_TEST(test_darken);
  RUN_TEST(test_ntp);
  return UNITY_END();
}
