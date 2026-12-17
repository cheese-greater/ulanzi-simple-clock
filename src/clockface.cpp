#include "clockface.h"

#include <math.h>
#include <stdio.h>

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

// 5x6 lightning bolt for the charging screen, bit 4 = leftmost column; it fits
// inside the battery outline.
const uint8_t kBolt[6] = {0b00011, 0b00110, 0b01111, 0b11110, 0b01100, 0b11000};

// 3x5 letters for the Wi-Fi page's "OFFLINE", bit 2 = leftmost column.
const uint8_t kLetterE[5] = {0b111, 0b100, 0b110, 0b100, 0b111};
const uint8_t kLetterF[5] = {0b111, 0b100, 0b110, 0b100, 0b100};
const uint8_t kLetterI[5] = {0b111, 0b010, 0b010, 0b010, 0b111};
const uint8_t kLetterL[5] = {0b100, 0b100, 0b100, 0b100, 0b111};
const uint8_t kLetterN[5] = {0b101, 0b111, 0b111, 0b111, 0b101};
const uint8_t kLetterO[5] = {0b010, 0b101, 0b101, 0b101, 0b010};
// 1x5 full stop for IP addresses.
const uint8_t kFullStop[5] = {0, 0, 0, 0, 1};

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
  // As the room darkens the seconds fade into the clock colour, so in full dark
  // they light no more LED channels than the digits.
  const int darkness = s.darkness < 0 ? 0 : (s.darkness > 1000 ? 1000 : s.darkness);
  const RGB secondsColor = blend(s.secondsColor, s.color, darkness, 1000);
  for (RGB& c : secondsByRow) c = secondsColor;

  if (!s.valid) {
    for (int i = 0; i < 4; ++i) glyph(f, kTallDash, 4, 8, xs[i], 0, s.color);
    for (int i = 0; i < 2; ++i) glyph(f, kSmallDash, 3, 5, secondsXs[i], secondsY, secondsColor);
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

// The battery fills the whole display: outline x=0..30, rows 0..7, with the
// terminal nub on x=31 (rows 2-5, clear of the corner dot). The fill runs inside.
constexpr int kBodyRight = W - 2;
constexpr int kFillLeft = 1;
constexpr int kFillWidth = kBodyRight - 1;  // 29 columns inside the outline
constexpr int kFillTop = 1;
constexpr int kFillBottom = H - 2;

void batteryOutline(const State& s, Frame& f) {
  for (int x = 0; x <= kBodyRight; ++x) {
    f.set(x, 0, s.color);
    f.set(x, H - 1, s.color);
  }
  for (int y = 0; y < H; ++y) {
    f.set(0, y, s.color);
    f.set(kBodyRight, y, s.color);
  }
  for (int y = 2; y <= 5; ++y) f.set(kBodyRight + 1, y, s.color);
}

// Draws a glyph over the fill as a cut-out: its pixels are switched off where
// the fill is lit and drawn in colour c where the battery is empty, so it reads
// on both.
void cutOutGlyph(Frame& f, const uint8_t* rows, int w, int h, int x0, int y0, RGB c) {
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      if (!(rows[y] & (1 << (w - 1 - x)))) continue;
      const RGB under = f.px[y0 + y][x0 + x];
      f.set(x0 + x, y0 + y, (under.r || under.g || under.b) ? RGB{0, 0, 0} : c);
    }
}

// Charging: the fill keeps growing from empty to full (or sits full when calm),
// with a lightning bolt in place of the percentage, which reads falsely high on
// charge.
void renderCharging(const State& s, Frame& f) {
  int fillColumns = kFillWidth;
  if (!s.calm) {
    const uint32_t phase = s.animationMs % (kChargeFillMs + kChargeHoldMs);
    if (phase < kChargeFillMs) fillColumns = 1 + static_cast<int>(phase * kFillWidth / kChargeFillMs);
  }
  for (int column = 0; column < fillColumns; ++column) {
    const RGB color = batteryFillColor(column, kFillWidth);
    for (int y = kFillTop; y <= kFillBottom; ++y) f.set(kFillLeft + column, y, color);
  }
  cutOutGlyph(f, kBolt, 5, 6, kFillLeft + (kFillWidth - 5) / 2, kFillTop, kBoltYellow);
}

// A battery filling the whole display, with a red-to-green fill and the
// percentage centred on it.
void renderBattery(const State& s, Frame& f) {
  batteryOutline(s, f);
  if (s.batteryCharging) {
    renderCharging(s, f);
    return;
  }

  int percent = s.batteryPercent;
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;

  // Fill: any charge at all lights at least one column. Each column takes its
  // colour from where it sits, so a fuller battery reaches further into green.
  int fillColumns = (percent * kFillWidth + 50) / 100;
  if (percent > 0 && fillColumns == 0) fillColumns = 1;

  // A low battery pulses gently. Neither this nor the shine runs when calm.
  const int pulse = (percent < 20 && !s.calm) ? 400 + triangle(s.animationMs, 1200) * 600 / 1000 : 1000;
  // Shine: a soft white band sweeping left to right, then a pause.
  const uint32_t shinePhase = s.animationMs % kShinePeriodMs;
  const int shineColumn = (shinePhase < kShineSweepMs && !s.calm)
                              ? static_cast<int>(shinePhase * (kFillWidth + 4) / kShineSweepMs) - 2
                              : -100;
  const RGB white = {255, 255, 255};

  for (int column = 0; column < fillColumns; ++column) {
    RGB color = batteryFillColor(column, kFillWidth);
    const int distance = column > shineColumn ? column - shineColumn : shineColumn - column;
    if (distance == 0) color = blend(color, white, 1, 2);
    else if (distance == 1) color = blend(color, white, 1, 5);
    color = scale(color, pulse, 1000);
    for (int y = kFillTop; y <= kFillBottom; ++y) f.set(kFillLeft + column, y, color);
  }

  // "87%" in 3x5, centred on the fill.
  const int textY = 2;
  const int digitCount = percent >= 100 ? 3 : (percent >= 10 ? 2 : 1);
  const int textWidth = (digitCount + 1) * 4 - 1;
  int x = kFillLeft + (kFillWidth - textWidth) / 2;
  const int divisors[3] = {100, 10, 1};
  for (int i = 3 - digitCount; i < 3; ++i) {
    cutOutGlyph(f, kSmall[(percent / divisors[i]) % 10], 3, 5, x, textY, s.color);
    x += 4;
  }
  cutOutGlyph(f, kSmallPercent, 3, 5, x, textY, s.color);
}

// A well-mixed 32-bit hash, for effects that look random but are worked out
// from the time alone, so the renderer keeps no state.
uint32_t mix(uint32_t value) {
  value ^= value >> 16;
  value *= 0x7feb352dU;
  value ^= value >> 15;
  value *= 0x846ca68bU;
  value ^= value >> 16;
  return value;
}

// The 3x5 glyph for a text character, and its width; nullptr for anything
// unknown, which is drawn as a space.
const uint8_t* textGlyph(char character, int& width) {
  width = 3;
  if (character >= '0' && character <= '9') return kSmall[character - '0'];
  switch (character) {
    case '.': width = 1; return kFullStop;
    case 'E': return kLetterE;
    case 'F': return kLetterF;
    case 'I': return kLetterI;
    case 'L': return kLetterL;
    case 'N': return kLetterN;
    case 'O': return kLetterO;
    default: return nullptr;
  }
}

// Width in pixels of text drawn with drawText(), one blank column between characters.
int textWidth(const char* text) {
  int width = -1;
  for (const char* character = text; *character; ++character) {
    int glyphWidth;
    textGlyph(*character, glyphWidth);
    width += glyphWidth + 1;
  }
  return width < 0 ? 0 : width;
}

// Draws 3x5 text over a busy background, dimming what is behind it and one
// pixel around it to a fifth so the text stands out but the background still shows.
void drawText(Frame& f, const char* text, int x0, int y0, RGB color) {
  bool halo[H][W] = {};
  for (int pass = 0; pass < 2; ++pass) {
    int x = x0;
    for (const char* character = text; *character; ++character) {
      int glyphWidth;
      const uint8_t* rows = textGlyph(*character, glyphWidth);
      for (int y = 0; rows && y < 5; ++y)
        for (int column = 0; column < glyphWidth; ++column) {
          if (!(rows[y] & (1 << (glyphWidth - 1 - column)))) continue;
          if (pass == 1) {
            f.set(x + column, y0 + y, color);
            continue;
          }
          for (int offsetY = -1; offsetY <= 1; ++offsetY)
            for (int offsetX = -1; offsetX <= 1; ++offsetX) {
              const int haloX = x + column + offsetX, haloY = y0 + y + offsetY;
              if (haloX < 0 || haloX >= W || haloY < 0 || haloY >= H || halo[haloY][haloX]) continue;
              halo[haloY][haloX] = true;
              f.px[haloY][haloX] = scale(f.px[haloY][haloX], 1, 5);
            }
        }
      x += glyphWidth + 1;
    }
  }
}

constexpr uint32_t kCalmRainMs = 10000;   // calm: the rain stands still at this moment
constexpr int kRainTail = 4;              // rows of fading trail behind each drop
constexpr uint32_t kScrollMsPerPixel = 180;
constexpr int kScrollGap = 10;            // blank columns between repeats of the IP
constexpr uint32_t kStaticFrameMs = 90;   // the static changes this often

// Green code rain: each column has its own speed and timing, and each pass of a
// column rains or not at random. More signal bars, more rain.
void matrixRain(const State& s, Frame& f, int bars) {
  const RGB head = {200, 255, 200};
  const RGB trail = {0, 220, 60};
  const uint32_t ms = s.calm ? kCalmRainMs : s.animationMs;
  for (int x = 0; x < W; ++x) {
    const uint32_t seed = mix(static_cast<uint32_t>(x) * 7919U + 17U);
    const uint32_t msPerRow = 70 + seed % 60;
    const int cycleRows = H + kRainTail + 2 + static_cast<int>((seed >> 8) % 10);
    const uint32_t step = ms / msPerRow + (seed >> 16);
    if (mix(seed ^ (step / cycleRows)) % 5 >= static_cast<uint32_t>(bars)) continue;
    const int headY = static_cast<int>(step % cycleRows);
    for (int i = 0; i <= kRainTail; ++i)
      f.set(x, headY - i, i == 0 ? head : scale(trail, kRainTail + 1 - i, kRainTail + 1));
  }
}

// Grey TV static: about a third of the pixels lit at random shades, changing
// every kStaticFrameMs. Calm: blank.
void tvStatic(const State& s, Frame& f) {
  if (s.calm) return;
  const uint32_t frameNumber = s.animationMs / kStaticFrameMs;
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const uint32_t noise = mix(frameNumber * 1031U + static_cast<uint32_t>(y * W + x) * 2654435761U);
      if (noise % 100 >= 35) continue;
      const uint8_t level = static_cast<uint8_t>(30 + (noise >> 8) % 110);
      f.set(x, y, {level, level, level});
    }
}

// Connected: matrix rain, heavier with a stronger signal, with the IP address
// scrolling across it. Not connected: TV static behind a red "OFFLINE".
void renderWifi(const State& s, Frame& f) {
  const int textY = 2;
  if (!s.wifiConnected) {
    tvStatic(s, f);
    drawText(f, "OFFLINE", (W - textWidth("OFFLINE")) / 2, textY, kRed);
    return;
  }

  matrixRain(s, f, signalBarsFromRssi(s.wifiRssi));
  char address[16];
  snprintf(address, sizeof(address), "%u.%u.%u.%u", s.wifiIp[0], s.wifiIp[1], s.wifiIp[2], s.wifiIp[3]);
  // The address enters from the right and repeats after a short gap; drawing
  // it twice keeps the loop seamless.
  const int cycle = textWidth(address) + kScrollGap;
  const int offset = static_cast<int>((s.animationMs / kScrollMsPerPixel) % cycle);
  drawText(f, address, W - offset, textY, s.color);
  drawText(f, address, W - offset - cycle, textY, s.color);
}

}  // namespace

RGB timeOfDayColor(int minuteOfDay, int sunriseMinute, int sunsetMinute) {
  // Dracula theme accents, each scaled so its strongest channel is 255: the
  // light sensor sets brightness, so these only need to carry the hue.
  const RGB night = {255, 85, 85};       // red    #FF5555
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
  else if (s.page == Page::Wifi) {
    renderWifi(s, f);
    f.set(W - 1, 0, {0, 0, 0});  // the rain and static would cover the corner dot
  }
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
