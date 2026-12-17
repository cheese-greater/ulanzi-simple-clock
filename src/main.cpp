// Offline clock firmware for the Ulanzi TC001.
//
// What it does: joins your Wi-Fi, asks ONE local NTP server (by IP) for the
// time every SYNC_INTERVAL_MIN minutes, and shows it on the 8x32 matrix.
// What it never does: DNS lookups, web server, OTA updates, cloud, mDNS,
// Bluetooth. The only packets it originates are DHCP (if enabled), ARP and
// NTP requests to NTP_SERVER_IP.
//
// Buttons:  Left / Right (tap)   previous / next page: clock, battery, Wi-Fi
//           Left / Right (hold)  dimmer / brighter (manual brightness)
//           Middle (tap)         on another page: back to the clock
//           Middle (hold 1.5 s)  back to automatic brightness
//
// Corner dot (top right, every page): amber = running on the onboard clock chip, no
// server sync since power-up; red = last sync older than STALE_AFTER_HOURS.

#include <Arduino.h>
#include <NeoPixelBus.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <Wire.h>
#if __has_include(<esp_random.h>)
#include <esp_random.h>
#else
#include <esp_system.h>
#endif
#include <math.h>
#include <sys/time.h>
#include <time.h>

#include "clockface.h"
#include "config.h"
#include "ntp_packet.h"
#include "solar.h"

// ---- TC001 hardware (from the AWTRIX NG ESP32 profile and rroels' notes) ----
constexpr int PIN_MATRIX = 32;
constexpr int PIN_BTN_LEFT = 26;
constexpr int PIN_BTN_SELECT = 27;
constexpr int PIN_BTN_RIGHT = 14;
constexpr int PIN_BUZZER = 15;
constexpr int PIN_LDR = 35;
constexpr int PIN_BATTERY = 34;
constexpr int PIN_SDA = 21;
constexpr int PIN_SCL = 22;
constexpr uint8_t DS1307_ADDR = 0x68;

constexpr uint16_t NTP_PORT = 123;
constexpr uint16_t NTP_LOCAL_PORT = 12300;
constexpr uint32_t NTP_TIMEOUT_MS = 3000;
constexpr uint32_t RETRY_MIN_MS = 5000;
constexpr uint32_t RETRY_MAX_MS = 5UL * 60 * 1000;
constexpr time_t EARLIEST_VALID = 1735689600;  // 2025-01-01: anything older is "not set"

// I2S DMA sends the whole frame without CPU help. The RMT driver Adafruit NeoPixel uses
// refills a 64-bit buffer from an interrupt; when Wi-Fi or flash access delays that
// interrupt the line idles mid-frame, the LEDs latch garbage and the matrix flashes.
NeoPixelBus<NeoGrbFeature, NeoEsp32I2s1Ws2812xMethod> strip(cf::W * cf::H, PIN_MATRIX);
Preferences prefs;
WiFiUDP udp;
IPAddress ntpServer;

// ---- state ------------------------------------------------------------------
cf::Page page = cf::Page::Clock;  // not saved: the clock always starts on the clock
float batteryRaw = -1;            // smoothed ADC reading, negative until first sample
bool batteryCharging = false;     // reading is above what a resting battery reaches
int manualLevel = -1;  // -1 = automatic, otherwise 0..9
float autoBrightness = BRIGHTNESS_MIN;

bool rtcPresent = false;
bool timeFromRtc = false;
bool haveSynced = false;
uint32_t lastSyncMs = 0;

bool ntpWaiting = false;
uint32_t ntpSentMs = 0;
uint32_t nextSyncMs = 0;
uint32_t retryDelayMs = RETRY_MIN_MS;
uint64_t ntpToken = 0;

// ---- DS1307 real-time clock (stores UTC) ------------------------------------
uint8_t bcd2bin(uint8_t v) { return (v >> 4) * 10 + (v & 0x0F); }
uint8_t bin2bcd(uint8_t v) { return ((v / 10) << 4) | (v % 10); }

bool rtcRead(time_t& out) {
  Wire.beginTransmission(DS1307_ADDR);
  Wire.write(0);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((uint16_t)DS1307_ADDR, (size_t)7, true) != 7) return false;
  uint8_t r[7];
  for (auto& b : r) b = Wire.read();
  if (r[0] & 0x80) return false;  // clock-halt bit: chip was never started

  struct tm t = {};
  t.tm_sec = bcd2bin(r[0] & 0x7F);
  t.tm_min = bcd2bin(r[1] & 0x7F);
  if (r[2] & 0x40) {  // 12-hour mode, in case something else set it that way
    int h = bcd2bin(r[2] & 0x1F) % 12;
    if (r[2] & 0x20) h += 12;
    t.tm_hour = h;
  } else {
    t.tm_hour = bcd2bin(r[2] & 0x3F);
  }
  t.tm_mday = bcd2bin(r[4] & 0x3F);
  t.tm_mon = bcd2bin(r[5] & 0x1F) - 1;
  t.tm_year = bcd2bin(r[6]) + 100;  // years since 1900, chip holds 00-99 = 2000-2099
  if (t.tm_mon < 0 || t.tm_mon > 11 || t.tm_mday < 1 || t.tm_hour > 23 || t.tm_min > 59 ||
      t.tm_sec > 59)
    return false;

  // Convert as UTC: temporarily switch TZ, since newlib has no timegm().
  setenv("TZ", "UTC0", 1);
  tzset();
  out = mktime(&t);
  setenv("TZ", TZ_POSIX, 1);
  tzset();
  return out >= EARLIEST_VALID;
}

void rtcWrite(time_t now) {
  if (!rtcPresent) return;
  struct tm t;
  gmtime_r(&now, &t);
  Wire.beginTransmission(DS1307_ADDR);
  Wire.write(0);
  Wire.write(bin2bcd(t.tm_sec) & 0x7F);  // clears clock-halt, starts the chip
  Wire.write(bin2bcd(t.tm_min));
  Wire.write(bin2bcd(t.tm_hour));  // 24-hour mode
  Wire.write(bin2bcd(t.tm_wday + 1));
  Wire.write(bin2bcd(t.tm_mday));
  Wire.write(bin2bcd(t.tm_mon + 1));
  Wire.write(bin2bcd(t.tm_year % 100));
  Wire.endTransmission();
}

bool rtcProbe() {
  Wire.beginTransmission(DS1307_ADDR);
  return Wire.endTransmission() == 0;
}

// ---- time helpers -----------------------------------------------------------
bool timeValid() { return time(nullptr) >= EARLIEST_VALID; }

void setSystemTime(int64_t sec, uint32_t micros) {
  struct timeval tv;
  tv.tv_sec = (time_t)sec;
  tv.tv_usec = micros;
  settimeofday(&tv, nullptr);
}

// ---- NTP (non-blocking, so the display keeps ticking) ------------------------
void ntpSend() {
  ntpToken = ((uint64_t)esp_random() << 32) | esp_random();
  uint8_t pkt[ntp::kPacketSize];
  ntp::buildRequest(pkt, ntpToken);
  udp.stop();
  if (!udp.begin(NTP_LOCAL_PORT)) {
    Serial.println("NTP: could not open UDP port");
    return;
  }
  udp.beginPacket(ntpServer, NTP_PORT);
  udp.write(pkt, sizeof(pkt));
  udp.endPacket();
  ntpSentMs = millis();
  ntpWaiting = true;
}

void ntpScheduleRetry() {
  nextSyncMs = millis() + retryDelayMs;
  Serial.printf("NTP: retry in %lu s\n", (unsigned long)(retryDelayMs / 1000));
  retryDelayMs = min(retryDelayMs * 2, RETRY_MAX_MS);
}

void ntpPoll() {
  if (!ntpWaiting) {
    if (ntpServer == IPAddress(0, 0, 0, 0)) return;  // bad config, nothing to ask
    if (WiFi.status() == WL_CONNECTED && (int32_t)(millis() - nextSyncMs) >= 0) ntpSend();
    return;
  }

  int len = udp.parsePacket();
  if (len > 0) {
    uint8_t buf[64];
    int n = udp.read(buf, sizeof(buf));
    // Ignore anything that isn't from our server's NTP port.
    if (udp.remoteIP() != ntpServer || udp.remotePort() != NTP_PORT) return;

    const uint32_t rtt = millis() - ntpSentMs;
    ntpWaiting = false;
    udp.stop();

    int64_t sec;
    uint32_t us;
    ntp::Result r = ntp::parseReply(buf, n > 0 ? n : 0, ntpToken, sec, us);
    if (r != ntp::Result::Ok) {
      Serial.printf("NTP: rejected reply (%s)\n", ntp::resultName(r));
      ntpScheduleRetry();
      return;
    }
    // The server stamped the reply about half a round-trip ago.
    uint64_t total = (uint64_t)us + (uint64_t)rtt * 500;
    sec += total / 1000000;
    us = total % 1000000;
    setSystemTime(sec, us);
    rtcWrite((time_t)sec);

    haveSynced = true;
    timeFromRtc = false;
    lastSyncMs = millis();
    retryDelayMs = RETRY_MIN_MS;
    nextSyncMs = millis() + (uint32_t)SYNC_INTERVAL_MIN * 60UL * 1000UL;
    Serial.printf("NTP: synced, round trip %lu ms\n", (unsigned long)rtt);
    return;
  }

  if (millis() - ntpSentMs > NTP_TIMEOUT_MS) {
    ntpWaiting = false;
    udp.stop();
    Serial.println("NTP: no reply");
    ntpScheduleRetry();
  }
}

// ---- Wi-Fi ------------------------------------------------------------------
void wifiStart() {
  WiFi.persistent(false);  // don't write credentials to flash; they live in the firmware
  WiFi.setHostname(WIFI_HOSTNAME);
  WiFi.mode(WIFI_STA);
#if USE_STATIC_IP
  IPAddress ip, gw, mask;
  ip.fromString(STATIC_IP);
  gw.fromString(STATIC_GATEWAY);
  mask.fromString(STATIC_SUBNET);
  WiFi.config(ip, gw, mask, IPAddress(0, 0, 0, 0), IPAddress(0, 0, 0, 0));
#endif
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

// ---- brightness ---------------------------------------------------------------
uint8_t manualToBrightness(int level) {
  // 10 steps from BRIGHTNESS_MIN up to 255, spaced so low end has finer steps.
  float n = level / 9.0f;
  return (uint8_t)lroundf(BRIGHTNESS_MIN + (255 - BRIGHTNESS_MIN) * n * n);
}

void updateAutoBrightness() {
  static uint32_t last = 0;
  if (millis() - last < 200) return;
  last = millis();
  // On the TC001 more light gives a higher reading (same as AWTRIX's default).
  float level = analogRead(PIN_LDR) / 4095.0f;
  float target = BRIGHTNESS_MIN + powf(level, 2.2f) * (BRIGHTNESS_MAX - BRIGHTNESS_MIN);
  autoBrightness += (target - autoBrightness) * 0.1f;  // smooth out flicker
}

uint8_t currentBrightness() {
  if (manualLevel >= 0) return manualToBrightness(manualLevel);
  return (uint8_t)lroundf(autoBrightness);
}

// Dim display: calm the animations. A few steps of margin either side of the
// threshold stop it flicking between calm and lively as the room light wavers.
bool calmDisplay() {
  constexpr int margin = 4;
  static bool calm = false;
  const int brightness = currentBrightness();
  if (calm && brightness > CALM_BRIGHTNESS + margin) calm = false;
  else if (!calm && brightness < CALM_BRIGHTNESS - margin) calm = true;
  return calm;
}

// How far into the dim range the display is: 0 at DARKEN_BRIGHTNESS and above,
// 1000 at BRIGHTNESS_MIN and below.
int darkness() {
  if (DARKEN_BRIGHTNESS <= BRIGHTNESS_MIN) return 0;
  const int brightness = currentBrightness();
  if (brightness >= DARKEN_BRIGHTNESS) return 0;
  if (brightness <= BRIGHTNESS_MIN) return 1000;
  return (DARKEN_BRIGHTNESS - brightness) * 1000 / (DARKEN_BRIGHTNESS - BRIGHTNESS_MIN);
}

// ---- battery ------------------------------------------------------------------
int batteryPercent() {
  if (batteryRaw < 0) return 0;
  return cf::batteryPercentFromRaw((int)lroundf(batteryRaw), BATTERY_RAW_EMPTY, BATTERY_RAW_FULL);
}

void updateBattery() {
  static uint32_t lastSampleMs = 0;
  static uint32_t lastLogMs = 0;
  if (batteryRaw >= 0 && millis() - lastSampleMs < 500) return;
  lastSampleMs = millis();
  const float sample = analogRead(PIN_BATTERY);
  batteryRaw = batteryRaw < 0 ? sample : batteryRaw + (sample - batteryRaw) * 0.1f;

  // A charger holds the battery above its resting full voltage, so a reading
  // past BATTERY_RAW_CHARGING means it is plugged in. The margin stops it
  // flicking between the two screens as the reading wavers.
  constexpr int chargingMargin = 10;
  if (batteryCharging && batteryRaw < BATTERY_RAW_CHARGING - chargingMargin) batteryCharging = false;
  else if (!batteryCharging && batteryRaw > BATTERY_RAW_CHARGING) batteryCharging = true;

  if (lastLogMs == 0 || millis() - lastLogMs >= 60000) {  // for calibrating config.h
    lastLogMs = millis();
    Serial.printf("Battery: raw %d, %d%%%s\n", (int)lroundf(batteryRaw), batteryPercent(),
                  batteryCharging ? ", charging" : "");
  }
}

// ---- buttons -----------------------------------------------------------------
constexpr uint32_t TAP_MIN_MS = 30;             // shorter than this is contact bounce
constexpr uint32_t BRIGHTNESS_HOLD_MS = 600;    // hold Left / Right this long to dim / brighten
constexpr uint32_t BRIGHTNESS_REPEAT_MS = 350;  // then one more step this often
constexpr uint32_t SELECT_HOLD_MS = 1500;

struct Button {
  explicit Button(int p) : pin(p) {}
  int pin;
  bool down = false;
  bool longFired = false;
  uint32_t since = 0;
  uint32_t lastRepeatMs = 0;
};
Button btnLeft{PIN_BTN_LEFT}, btnSelect{PIN_BTN_SELECT}, btnRight{PIN_BTN_RIGHT};

void savePrefs() {
  prefs.putChar("bright", (int8_t)manualLevel);
}

void handleButtons() {
  static uint32_t last = 0;
  if (millis() - last < 10) return;
  last = millis();

  auto pressed = [](Button& b) {
    bool now = digitalRead(b.pin) == LOW;
    bool edge = now && !b.down;
    if (edge) {
      b.since = millis();
      b.longFired = false;
    }
    b.down = now;
    return edge;
  };

  // Every button: a tap acts on release, a hold acts while still held.
  auto tapped = [&](Button& b) {
    const bool wasDown = b.down;
    pressed(b);
    return wasDown && !b.down && !b.longFired && millis() - b.since > TAP_MIN_MS;
  };

  // Left / Right: tap changes page, hold steps the brightness and keeps stepping.
  auto pageOrBrightness = [&](Button& b, int direction) {
    if (tapped(b)) {
      page = (cf::Page)(((int)page + direction + cf::kPageCount) % cf::kPageCount);
      return;
    }
    if (!b.down) return;
    const bool firstStep = !b.longFired && millis() - b.since >= BRIGHTNESS_HOLD_MS;
    const bool repeatStep = b.longFired && millis() - b.lastRepeatMs >= BRIGHTNESS_REPEAT_MS;
    if (!firstStep && !repeatStep) return;
    b.longFired = true;
    b.lastRepeatMs = millis();
    if (manualLevel < 0) manualLevel = direction < 0 ? 3 : 5;
    else manualLevel = constrain(manualLevel + direction, 0, 9);
    savePrefs();
  };
  pageOrBrightness(btnLeft, -1);
  pageOrBrightness(btnRight, +1);

  if (tapped(btnSelect)) page = cf::Page::Clock;
  if (btnSelect.down && !btnSelect.longFired && millis() - btnSelect.since >= SELECT_HOLD_MS) {
    btnSelect.longFired = true;
    manualLevel = -1;
    savePrefs();
  }
}

// ---- time-of-day colour ----------------------------------------------------------
// Minutes from UTC to local time right now (negative west of Greenwich).
int utcOffsetMinutes(time_t now) {
  struct tm local, utc;
  localtime_r(&now, &local);
  gmtime_r(&now, &utc);
  int offset = (local.tm_hour - utc.tm_hour) * 60 + (local.tm_min - utc.tm_min);
  if (local.tm_year != utc.tm_year) offset += local.tm_year > utc.tm_year ? 1440 : -1440;
  else if (local.tm_yday != utc.tm_yday) offset += local.tm_yday > utc.tm_yday ? 1440 : -1440;
  return offset;
}

cf::RGB clockColor(time_t now, const struct tm& local) {
  const cf::RGB fixed = {CLOCK_COLOR_R, CLOCK_COLOR_G, CLOCK_COLOR_B};
  if (!USE_TIME_OF_DAY_COLOR) return fixed;

  // Sunrise and sunset change slowly: work them out once per day, and again when
  // daylight saving starts or ends, since that moves them on the clock.
  static int cachedDay = -1, cachedDst = -1;
  static int sunriseMinute = 0, sunsetMinute = 0;
  static bool haveSunTimes = false;
  if (local.tm_yday != cachedDay || local.tm_isdst != cachedDst) {
    cachedDay = local.tm_yday;
    cachedDst = local.tm_isdst;
    double sunriseUtc, sunsetUtc;
    haveSunTimes = solar::sunTimesUtc(local.tm_yday + 1, LATITUDE, LONGITUDE, sunriseUtc, sunsetUtc);
    if (haveSunTimes) {
      const int offset = utcOffsetMinutes(now);
      sunriseMinute = ((int)lround(sunriseUtc) + offset + 2880) % 1440;
      sunsetMinute = ((int)lround(sunsetUtc) + offset + 2880) % 1440;
      Serial.printf("Sun: rises %02d:%02d, sets %02d:%02d\n", sunriseMinute / 60, sunriseMinute % 60,
                    sunsetMinute / 60, sunsetMinute % 60);
    }
  }
  if (!haveSunTimes) return fixed;
  return cf::timeOfDayColor(local.tm_hour * 60 + local.tm_min, sunriseMinute, sunsetMinute);
}

// ---- display -------------------------------------------------------------------
cf::Frame frame;

void drawClock() {
  cf::State s{};
  s.valid = timeValid();
  s.use12h = USE_12_HOUR;
  s.calm = calmDisplay();
  s.darkness = darkness();
  s.page = page;
  s.batteryPercent = batteryPercent();
  s.batteryCharging = batteryCharging;
  s.wifiConnected = WiFi.status() == WL_CONNECTED;
  s.wifiRssi = s.wifiConnected ? WiFi.RSSI() : 0;
  if (s.wifiConnected) {
    const IPAddress address = WiFi.localIP();
    for (int i = 0; i < 4; ++i) s.wifiIp[i] = address[i];
  }
  s.color = {CLOCK_COLOR_R, CLOCK_COLOR_G, CLOCK_COLOR_B};
  s.secondsColor = {SECONDS_COLOR_R, SECONDS_COLOR_G, SECONDS_COLOR_B};
  s.animationMs = millis();
  if (s.valid) {
    struct timeval now;
    gettimeofday(&now, nullptr);
    struct tm lt;
    localtime_r(&now.tv_sec, &lt);
    s.hour = lt.tm_hour;
    s.minute = lt.tm_min;
    s.second = lt.tm_sec;
    s.millisecond = now.tv_usec / 1000;
    s.color = clockColor(now.tv_sec, lt);
  }

  const uint32_t staleMs = (uint32_t)STALE_AFTER_HOURS * 3600UL * 1000UL;
  if (haveSynced)
    s.status = (millis() - lastSyncMs > staleMs) ? cf::Status::Stale : cf::Status::Ok;
  else if (timeFromRtc)
    s.status = (millis() > staleMs) ? cf::Status::Stale : cf::Status::RtcOnly;
  else
    s.status = cf::Status::Ok;  // no time at all: the dashes say enough

  cf::render(s, frame);

  // Brightness, taken down to half again as the colours darken. Rounded rather
  // than truncated so the faint channels darken() leaves still show.
  const uint32_t numerator = (uint32_t)(currentBrightness() + 1) * (2000 - s.darkness);
  constexpr uint32_t denominator = 256UL * 2000;
  auto dim = [numerator](uint8_t channel) {
    return (uint8_t)((channel * numerator + denominator / 2) / denominator);
  };
  for (int y = 0; y < cf::H; ++y)
    for (int x = 0; x < cf::W; ++x) {
      const cf::RGB& c = frame.px[y][x];
      strip.SetPixelColor(cf::ledIndex(x, y), RgbColor(dim(c.r), dim(c.g), dim(c.b)));
    }
  strip.Show();
}

// ---- main ----------------------------------------------------------------------
void setup() {
  // Hold the buzzer pin low first thing; left floating it can whine.
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);

  Serial.begin(115200);
  Serial.println("\nTC001 offline clock");

  pinMode(PIN_BTN_LEFT, INPUT_PULLUP);
  pinMode(PIN_BTN_SELECT, INPUT_PULLUP);
  pinMode(PIN_BTN_RIGHT, INPUT_PULLUP);
  analogReadResolution(12);

  setenv("TZ", TZ_POSIX, 1);
  tzset();

  prefs.begin("clock", false);
  prefs.remove("mode");  // left over from when there were two clock layouts
  manualLevel = prefs.getChar("bright", -1);
  if (manualLevel < -1 || manualLevel > 9) manualLevel = -1;

  strip.Begin();
  strip.ClearTo(RgbColor(0));
  strip.Show();

  Wire.begin(PIN_SDA, PIN_SCL);
  rtcPresent = rtcProbe();
  time_t rtcTime;
  if (rtcPresent && rtcRead(rtcTime)) {
    setSystemTime(rtcTime, 0);
    timeFromRtc = true;
    Serial.println("RTC: time loaded from clock chip");
  } else {
    Serial.println(rtcPresent ? "RTC: chip found but not set" : "RTC: no chip found");
  }

  if (!ntpServer.fromString(NTP_SERVER_IP)) Serial.println("Config: NTP_SERVER_IP is not a valid IP");
  wifiStart();
  nextSyncMs = millis();
}

void loop() {
  handleButtons();
  updateAutoBrightness();
  updateBattery();
  ntpPoll();

  static uint32_t lastDraw = 0;
  if (millis() - lastDraw >= 25) {  // 40 fps keeps the rolling digits smooth
    lastDraw = millis();
    drawClock();
  }
  delay(1);
}
