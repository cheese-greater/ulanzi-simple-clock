#include "clockface.h"

#include <math.h>

namespace cf {

namespace {

// 4x8 clock digits, one byte per row, low 4 bits used, bit 3 = leftmost column.
// Four columns wide so HH:MM leaves room for the seconds; the full eight rows tall.
const uint8_t kTall[10][8] = {
    {0b0110, 0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b1001, 0b0110},  // 0
    {0b0010, 0b0110, 0b0010, 0b0010, 0b0010, 0b0010, 0b0010, 0b0111},  // 1
    {0b0110, 0b1001, 0b0001, 0b0001, 0b0010, 0b0100, 0b1000, 0b1111},  // 2
    {0b0110, 0b1001, 0b0001, 0b0110, 0b0001, 0b0001, 0b1001, 0b0110},  // 3
    {0b0010, 0b0110, 0b1010, 0b1010, 0b1111, 0b0010, 0b0010, 0b0010},  // 4
    {0b1111, 0b1000, 0b1000, 0b1110, 0b0001, 0b0001, 0b1001, 0b0110},  // 5
    {0b0110, 0b1000, 0b1000, 0b1110, 0b1001, 0b1001, 0b1001, 0b0110},  // 6
    {0b1111, 0b0001, 0b0001, 0b0010, 0b0010, 0b0100, 0b0100, 0b0100},  // 7
    {0b0110, 0b1001, 0b1001, 0b0110, 0b1001, 0b1001, 0b1001, 0b0110},  // 8
    {0b0110, 0b1001, 0b1001, 0b1001, 0b0111, 0b0001, 0b0001, 0b0110},  // 9
};
const uint8_t kTallDash[8] = {0, 0, 0, 0b1111, 0, 0, 0, 0};

// 3x5 digits, bit 2 = leftmost column.
const uint8_t kSmall[10][5] = {
    {0b111, 0b101, 0b101, 0b101, 0b111},  // 0
    {0b010, 0b110, 0b010, 0b010, 0b111},  // 1
    {0b111, 0b001, 0b111, 0b100, 0b111},  // 2
    {0b111, 0b001, 0b111, 0b001, 0b111},  // 3
    {0b101, 0b101, 0b111, 0b001, 0b001},  // 4
    {0b111, 0b100, 0b111, 0b001, 0b111},  // 5
    {0b111, 0b100, 0b111, 0b101, 0b111},  // 6
    {0b111, 0b001, 0b001, 0b001, 0b001},  // 7
    {0b111, 0b101, 0b111, 0b101, 0b111},  // 8
    {0b111, 0b101, 0b111, 0b001, 0b111},  // 9
};
const uint8_t kSmallDash[5] = {0, 0, 0b111, 0, 0};

const uint8_t kSmallPercent[5] = {0b101, 0b001, 0b010, 0b100, 0b101};

// 5x8 lightning bolt for the charging screen, bit 4 = leftmost column.
const uint8_t kBolt[8] = {0b00011, 0b00110, 0b01100, 0b11111, 0b00110, 0b01100, 0b11000, 0b10000};

// 5x5 icons for the Wi-Fi page, bit 4 = leftmost column.
const uint8_t kCheckMark[5] = {0b00000, 0b00001, 0b00010, 0b10100, 0b01000};
const uint8_t kCross[5] = {0b10001, 0b01010, 0b00100, 0b01010, 0b10001};

const RGB kAmber = {255, 120, 0};
const RGB kRed = {255, 0, 0};
const RGB kGreen = {0, 200, 0};
const RGB kBoltYellow = {255, 220, 0};

RGB scale(RGB c, int num, int den) {
  return {static_cast<uint8_t>(c.r * num / den), static_cast<uint8_t>(c.g * num / den),
          static_cast<uint8_t>(c.b * num / den)};
}

// From a (num/den = 0) to b (num/den = 1).
RGB blend(RGB a, RGB b, int num, int den) {
  return {static_cast<uint8_t>(a.r + (b.r - a.r) * num / den),
          static_cast<uint8_t>(a.g + (b.g - a.g) * num / den),
          static_cast<uint8_t>(a.b + (b.b - a.b) * num / den)};
}

// A deeper shade of c for the bottom of the digits: the strongest channel stays
// as it is and the others drop, so the shade is richer but not dimmer.
RGB deepShade(RGB c) {
  const uint8_t strongest = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
  auto deepen = [strongest](uint8_t channel) {
    return channel == strongest ? channel : static_cast<uint8_t>(channel * 55 / 100);
  };
  return {deepen(c.r), deepen(c.g), deepen(c.b)};
}

// 0 -> 1 -> 0 over periodMs, as a fraction of 1000.
int triangle(uint32_t ms, uint32_t periodMs) {
  const uint32_t phase = ms % periodMs;
  const uint32_t half = periodMs / 2;
  return static_cast<int>(phase < half ? phase * 1000 / half : (periodMs - phase) * 1000 / half);
}

void glyph(Frame& f, const uint8_t* rows, int w, int h, int x0, int y0, RGB c) {
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      if (rows[y] & (1 << (w - 1 - x))) f.set(x0 + x, y0 + y, c);
}

// Like glyph(), but each screen row has its own colour and only rows
// clipTop..clipBottom are drawn, so a digit can slide in from out of view.
void glyphShaded(Frame& f, const uint8_t* rows, int w, int h, int x0, int y0, const RGB* colorByRow,
                 int clipTop, int clipBottom) {
  for (int y = 0; y < h; ++y) {
    const int screenY = y0 + y;
    if (screenY < clipTop || screenY > clipBottom) continue;
    for (int x = 0; x < w; ++x)
      if (rows[y] & (1 << (w - 1 - x))) f.set(x0 + x, screenY, colorByRow[screenY]);
  }
}

// Top-to-bottom fade from the chosen colour to its deeper shade over rows top..bottom.
void shadeRows(RGB color, int top, int bottom, RGB* colorByRow) {
  const RGB deep = deepShade(color);
  for (int y = 0; y < H; ++y) {
    const int step = y < top ? 0 : (y > bottom ? bottom - top : y - top);
    colorByRow[y] = blend(color, deep, step, bottom - top);
  }
}

// Hour to display, and whether its leading digit should be left blank.
int displayHour(int hour, bool use12h, bool& blankLeading) {
  int h = hour;
  blankLeading = false;
  if (use12h) {
    h %= 12;
    if (h == 0) h = 12;
    blankLeading = h < 10;
  }
  return h;
}

constexpr int kBlank = -1;

// The digits of h:m:s in display order, kBlank for a hidden leading zero.
void timeDigits(int hour, int minute, int second, bool use12h, int* digits) {
  bool blank = false;
  const int h = displayHour(hour, use12h, blank);
  digits[0] = blank ? kBlank : h / 10;
  digits[1] = h % 10;
  digits[2] = minute / 10;
  digits[3] = minute % 10;
  digits[4] = second / 10;
  digits[5] = second % 10;
}

// Draws one digit position; while rolling, the old digit slides down and out
// as the new one drops in from above. progress runs 0-1000.
void rollingDigit(Frame& f, const uint8_t* font, int w, int h, int oldDigit, int newDigit, int progress,
                  int x0, int y0, const RGB* colorByRow) {
  if (oldDigit == newDigit || progress >= 1000) {
    if (newDigit != kBlank) glyphShaded(f, font + newDigit * h, w, h, x0, y0, colorByRow, y0, y0 + h - 1);
    return;
  }
  // Ease out: fast start, gentle landing.
  const int remaining = 1000 - progress;
  const int eased = 1000 - remaining * remaining / 1000;
  const int shift = eased * (h + 1) / 1000;
  if (oldDigit != kBlank)
    glyphShaded(f, font + oldDigit * h, w, h, x0, y0 + shift, colorByRow, y0, y0 + h - 1);
  if (newDigit != kBlank)
    glyphShaded(f, font + newDigit * h, w, h, x0, y0 + shift - (h + 1), colorByRow, y0, y0 + h - 1);
}

constexpr int kMinuteRollMs = 350;
constexpr int kSecondRollMs = 220;

// Colon breathes once every two seconds, brightest on the even second. When
// calm it simply stays on.
void colon(const State& s, Frame& f, int x, const RGB* colorByRow) {
  int glow = 1000;
  if (!s.calm) {
    const uint32_t twoSecondPhase = (s.second % 2) * 1000 + s.millisecond + 1000;
    glow = 250 + triangle(twoSecondPhase, 2000) * 750 / 1000;
  }
  f.set(x, 2, scale(colorByRow[2], glow, 1000));
  f.set(x, 5, scale(colorByRow[5], glow, 1000));
}

// HH:MM in 4x8 using the full height, with the seconds in small 3x5 digits
// beside the minutes, on the same baseline, in their own plainer colour.
// Layout: d d : d d    s s    = 4+1+4 +1+1+1+ 4+1+4 +2+ 3+1+3 +2 = 32 columns, from x=0,
// so the seconds sit centred between the minutes and the right edge.
void renderClock(const State& s, Frame& f) {
  const int xs[4] = {0, 5, 12, 17};
  const int secondsXs[2] = {23, 27};
  const int secondsY = 3;
  RGB colorByRow[H], secondsByRow[H];
  shadeRows(s.color, 0, H - 1, colorByRow);
  for (RGB& c : secondsByRow) c = s.secondsColor;

  if (!s.valid) {
    for (int i = 0; i < 4; ++i) glyph(f, kTallDash, 4, 8, xs[i], 0, s.color);
    for (int i = 0; i < 2; ++i) glyph(f, kSmallDash, 3, 5, secondsXs[i], secondsY, s.secondsColor);
    return;
  }

  int digits[6], previousMinute[6], previousSecond[6];
  timeDigits(s.hour, s.minute, s.second, s.use12h, digits);
  const int minuteOfDay = (s.hour * 60 + s.minute + 1439) % 1440;  // one minute earlier
  timeDigits(minuteOfDay / 60, minuteOfDay % 60, 0, s.use12h, previousMinute);
  timeDigits(0, 0, (s.second + 59) % 60, false, previousSecond);

  // Calm: digits simply change, with no roll.
  const int minuteProgress = (s.calm || s.second != 0) ? 1000 : s.millisecond * 1000 / kMinuteRollMs;
  const int secondProgress = s.calm ? 1000 : s.millisecond * 1000 / kSecondRollMs;
  for (int i = 0; i < 4; ++i)
    rollingDigit(f, &kTall[0][0], 4, 8, previousMinute[i], digits[i], minuteProgress, xs[i], 0, colorByRow);
  for (int i = 0; i < 2; ++i)
    rollingDigit(f, &kSmall[0][0], 3, 5, previousSecond[4 + i], digits[4 + i], secondProgress, secondsXs[i],
                 secondsY, secondsByRow);
  colon(s, f, 10, colorByRow);
}

constexpr uint32_t kShineSweepMs = 1500;  // a shine crosses the battery fill...
constexpr uint32_t kShinePeriodMs = 4000; // ...once every this often
constexpr uint32_t kChargeFillMs = 2000;  // charging: the fill grows from empty to full...
constexpr uint32_t kChargeHoldMs = 600;   // ...stays full this long, then starts again

// Fill colour for a column: red at the empty end, amber in the middle, green at the full end.
RGB batteryFillColor(int column, int fillWidth) {
  const int position = column * 1000 / (fillWidth - 1);
  return position < 500 ? blend(kRed, kAmber, position, 500) : blend(kAmber, kGreen, position - 500, 500);
}

// Charging: the fill keeps growing from empty to full (or sits full when calm),
// with a lightning bolt in place of the percentage, which reads falsely high on
// charge.
void renderCharging(const State& s, Frame& f, int bodyLeft, int bodyTop, int bodyBottom, int fillWidth) {
  int fillColumns = fillWidth;
  if (!s.calm) {
    const uint32_t phase = s.animationMs % (kChargeFillMs + kChargeHoldMs);
    if (phase < kChargeFillMs) fillColumns = 1 + static_cast<int>(phase * fillWidth / kChargeFillMs);
  }
  for (int column = 0; column < fillColumns; ++column) {
    const RGB color = batteryFillColor(column, fillWidth);
    for (int y = bodyTop + 1; y < bodyBottom; ++y) f.set(bodyLeft + 1 + column, y, color);
  }
  glyph(f, kBolt, 5, 8, 21, 0, kBoltYellow);
}

// A full-height battery on the left with a red-to-green fill, percentage on the right.
void renderBattery(const State& s, Frame& f) {
  const int bodyLeft = 0, bodyRight = 14, bodyTop = 0, bodyBottom = 7;
  for (int x = bodyLeft; x <= bodyRight; ++x) {
    f.set(x, bodyTop, s.color);
    f.set(x, bodyBottom, s.color);
  }
  for (int y = bodyTop; y <= bodyBottom; ++y) {
    f.set(bodyLeft, y, s.color);
    f.set(bodyRight, y, s.color);
  }
  for (int y = 2; y <= 5; ++y) f.set(bodyRight + 1, y, s.color);  // the terminal nub
  const int fillWidth = bodyRight - bodyLeft - 1;  // 13 columns inside the outline

  if (s.batteryCharging) {
    renderCharging(s, f, bodyLeft, bodyTop, bodyBottom, fillWidth);
    return;
  }

  int percent = s.batteryPercent;
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;

  // Fill: any charge at all lights at least one column. Each column takes its
  // colour from where it sits, so a fuller battery reaches further into green.
  int fillColumns = (percent * fillWidth + 50) / 100;
  if (percent > 0 && fillColumns == 0) fillColumns = 1;

  // A low battery pulses gently. Neither this nor the shine runs when calm.
  const int pulse = (percent < 20 && !s.calm) ? 400 + triangle(s.animationMs, 1200) * 600 / 1000 : 1000;
  // Shine: a soft white band sweeping left to right, then a pause.
  const uint32_t shinePhase = s.animationMs % kShinePeriodMs;
  const int shineColumn = (shinePhase < kShineSweepMs && !s.calm)
                              ? static_cast<int>(shinePhase * (fillWidth + 4) / kShineSweepMs) - 2
                              : -100;
  const RGB white = {255, 255, 255};

  for (int column = 0; column < fillColumns; ++column) {
    RGB color = batteryFillColor(column, fillWidth);
    const int distance = column > shineColumn ? column - shineColumn : shineColumn - column;
    if (distance == 0) color = blend(color, white, 1, 2);
    else if (distance == 1) color = blend(color, white, 1, 5);
    color = scale(color, pulse, 1000);
    for (int y = bodyTop + 1; y < bodyBottom; ++y) f.set(bodyLeft + 1 + column, y, color);
  }

  // "87%" in 3x5, right-aligned to the edge, clear of the corner dot's row.
  const int textY = 2;
  RGB colorByRow[H];
  shadeRows(s.color, textY, textY + 4, colorByRow);
  const int digitCount = percent >= 100 ? 3 : (percent >= 10 ? 2 : 1);
  int x = W - (digitCount * 4 + 3);
  const int divisors[3] = {100, 10, 1};
  for (int i = 3 - digitCount; i < 3; ++i) {
    glyphShaded(f, kSmall[(percent / divisors[i]) % 10], 3, 5, x, textY, colorByRow, textY, textY + 4);
    x += 4;
  }
  glyphShaded(f, kSmallPercent, 3, 5, x, textY, colorByRow, textY, textY + 4);
}

// Signal bars, a green tick or red cross, and the signal strength in dBm.
void renderWifi(const State& s, Frame& f) {
  const int litBars = s.wifiConnected ? signalBarsFromRssi(s.wifiRssi) : 0;
  const RGB dim = scale(s.color, 1, 6);
  for (int bar = 0; bar < 4; ++bar) {
    const int height = bar + 2;
    for (int y = 6 - height; y <= 5; ++y) f.set(2 + bar * 2, y, bar < litBars ? s.color : dim);
  }

  if (!s.wifiConnected) {
    glyph(f, kCross, 5, 5, 12, 1, kRed);
    return;
  }
  glyph(f, kCheckMark, 5, 5, 12, 1, kGreen);

  // "-67" in 3x5, right-aligned so the last column is x=29.
  int strength = s.wifiRssi < 0 ? -s.wifiRssi : 0;
  if (strength > 99) strength = 99;
  const int digitCount = strength >= 10 ? 2 : 1;
  int x = 30 - (digitCount + 1) * 4 + 1;
  glyph(f, kSmallDash, 3, 5, x, 1, s.color);
  x += 4;
  if (digitCount == 2) {
    glyph(f, kSmall[strength / 10], 3, 5, x, 1, s.color);
    x += 4;
  }
  glyph(f, kSmall[strength % 10], 3, 5, x, 1, s.color);
}

}  // namespace

RGB timeOfDayColor(int minuteOfDay, int sunriseMinute, int sunsetMinute) {
  // Dracula theme accents, each scaled so its strongest channel is 255: the
  // light sensor sets brightness, so these only need to carry the hue.
  const RGB night = {194, 151, 255};     // purple #BD93F9
  const RGB twilight = {255, 121, 198};  // pink   #FF79C6
  const RGB horizon = {255, 184, 108};   // orange #FFB86C, at sunrise and sunset
  const RGB golden = {246, 255, 143};    // yellow #F1FA8C
  const RGB midday = {140, 235, 255};    // cyan   #8BE9FD

  struct Key {
    int minute;
    RGB color;
  };
  const int noon = (sunriseMinute + sunsetMinute) / 2;
  const Key keys[] = {
      {sunriseMinute - 90, night},  {sunriseMinute - 45, twilight}, {sunriseMinute, horizon},
      {sunriseMinute + 60, golden}, {noon, midday},                 {sunsetMinute - 60, golden},
      {sunsetMinute, horizon},      {sunsetMinute + 45, twilight},  {sunsetMinute + 90, night},
  };
  constexpr int keyCount = sizeof(keys) / sizeof(keys[0]);
  if (minuteOfDay <= keys[0].minute || minuteOfDay >= keys[keyCount - 1].minute) return night;
  for (int i = 1; i < keyCount; ++i) {
    if (minuteOfDay >= keys[i].minute) continue;
    const int span = keys[i].minute - keys[i - 1].minute;
    if (span <= 0) return keys[i].color;  // very short day: keys bunch up
    return blend(keys[i - 1].color, keys[i].color, minuteOfDay - keys[i - 1].minute, span);
  }
  return night;
}

RGB darken(RGB c, int darkness) {
  if (darkness <= 0) return c;
  if (darkness > 1000) darkness = 1000;
  const uint8_t strongest = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
  if (strongest == 0) return c;
  const float exponent = 3.0f * darkness / 1000;
  auto fade = [strongest, exponent](uint8_t channel) {
    return static_cast<uint8_t>(lroundf(channel * powf(static_cast<float>(channel) / strongest, exponent)));
  };
  return {fade(c.r), fade(c.g), fade(c.b)};
}

int batteryPercentFromRaw(int raw, int rawEmpty, int rawFull) {
  if (rawFull <= rawEmpty) return 0;  // bad calibration
  const int percent = (raw - rawEmpty) * 100 / (rawFull - rawEmpty);
  return percent < 0 ? 0 : (percent > 100 ? 100 : percent);
}

int signalBarsFromRssi(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -78) return 2;
  return 1;
}

void Frame::clear() {
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) px[y][x] = {0, 0, 0};
}

void Frame::set(int x, int y, RGB c) {
  if (x < 0 || x >= W || y < 0 || y >= H) return;
  px[y][x] = c;
}

void render(const State& s, Frame& f) {
  f.clear();
  if (s.page == Page::Battery)
    renderBattery(s, f);
  else if (s.page == Page::Wifi)
    renderWifi(s, f);
  else
    renderClock(s, f);

  if (s.darkness > 0)
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) f.px[y][x] = darken(f.px[y][x], s.darkness);

  // The corner dot sits at (31,0), which no page uses, so it shows on all of them.
  if (s.status == Status::RtcOnly) f.set(W - 1, 0, kAmber);
  if (s.status == Status::Stale) f.set(W - 1, 0, kRed);
}

}  // namespace cf
