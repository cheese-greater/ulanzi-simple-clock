# TC001 Offline Clock

A minimal clock firmware for the **Ulanzi TC001** (ESP32, 8×32 LEDs). It gets its time from **one NTP server on your own network** and talks to nothing else: no cloud, no DNS, no web page, no OTA updates. It doesn't need updating. To change a setting, edit `include/config.h` (or `include/secrets.h` for network and location) and flash it again.

## What it shows

| | |
|---|---|
| Clock | `HH:MM` in digits the full height of the display, with small seconds beside it in off-white. Digits roll in when they change and the colon breathes; when the display is dim (below `CALM_BRIGHTNESS`) digits just switch, the colon stays on, and the battery page's shine and pulse stop. Below `DARKEN_BRIGHTNESS` the colours also deepen as the light falls (weaker colour channels fade out first) and drop to about half brightness at the dimmest setting, while the seconds fade from off-white into the clock colour. The clock colour follows the sun in Dracula theme colours: red at night, pink at dawn, orange at sunrise, yellow in the morning, cyan at midday, yellow in the evening, orange at sunset, pink at dusk. Sunrise and sunset are worked out on the clock from `LATITUDE` / `LONGITUDE`; set `USE_TIME_OF_DAY_COLOR 0` for a fixed colour |
| Left / Right (tap) | Previous / next page: clock, battery meter, Wi-Fi status |
| Left / Right (hold) | Dimmer / brighter (manual); keeps stepping while held |
| Middle button (tap) | On another page: back to the clock |
| Middle button (hold 1.5 s) | Back to automatic brightness (light sensor) |
| Battery page | A battery filling the whole display, with a fill that runs red to amber to green along its length, so a fuller battery reaches further into green; a shine sweeps across it every few seconds and it pulses below 20%. The percentage sits in the middle, cut out of the fill (and lit over the empty part). While charging (reading above `BATTERY_RAW_CHARGING`) it shows a lightning bolt there instead, and the fill keeps growing from empty to full |
| Wi-Fi page | Connected: green code rain, heavier the stronger the signal, with the clock's IP address scrolling across it. Not connected: TV static behind a red `OFFLINE`. When the display is dim the rain stands still and the static stops, but the address keeps scrolling |
| Amber dot, top right | Time is from the onboard clock chip; no server sync since power-up yet |
| Red dot, top right | Last successful sync is older than `STALE_AFTER_HOURS` |
| `--:--` | No time at all yet (no server reply, clock chip not set) |

The corner dot shows on every page. The brightness setting is remembered across power cycles; the page is not, so the clock always starts on the clock.

The battery meter reads high while the clock is plugged in and charging, so once the reading passes `BATTERY_RAW_CHARGING` the battery page shows a charging screen instead of a percentage. Early in a charge from nearly flat the reading can stay below that, so the percentage shows (too high) until it catches up. If it is off on battery power too, calibrate `BATTERY_RAW_EMPTY` and `BATTERY_RAW_FULL` in `include/config.h`: `pio device monitor` prints the raw reading once a minute.

## Network behaviour

* Sends an NTP request to `NTP_SERVER_IP` (an IP address, never a hostname) at boot and every `SYNC_INTERVAL_MIN` minutes. Retries after 5 s, doubling up to 5 min, if the server doesn't answer.
* Accepts a reply only if it comes from that IP and port 123, is a valid server reply, and echoes back the random token from the request.
* Other traffic: DHCP (unless you set a static IP) and ARP. Nothing else.
* For a hard guarantee, set a static IP with gateway `0.0.0.0` (see `secrets.h`). The clock then has no route off your subnet at all. You can also block its IP at your router.

The DS1307 clock chip on the TC001 is set after every successful sync, so after a power cut the clock shows the right time straight away, even before the server answers.

## Your time server

Any NTP server on your network works. Common options are a router with an NTP server feature, a Raspberry Pi running `chrony`, or a NAS.

For chrony, add to `/etc/chrony/chrony.conf`:

```
allow 192.168.1.0/24      # your LAN
local stratum 10          # keep serving time even if the server loses internet
```

Without `local stratum`, a server with no upstream time source reports itself as unsynchronized, and this firmware will (correctly) refuse its replies.

## Build and flash

You need [PlatformIO](https://platformio.org/install), either the VS Code extension or the CLI (`pip install platformio`).

1. **Copy `include/secrets.example.h` to `include/secrets.h`** and fill in your Wi-Fi name and password, `NTP_SERVER_IP` and location. Git ignores `secrets.h`, so these stay off GitHub.
   **Then check `include/config.h`**: time zone, 12/24-hour, colours, brightness.
2. **Back up the stock firmware first.** You can't download it from Ulanzi later. With the clock plugged in by USB-C:
   ```
   pip install esptool
   esptool.py --baud 921600 read_flash 0x0 0x400000 tc001_stock_backup.bin
   ```
   (On Windows add `--port COM3` or whichever port it appears on.) Keep this file safe.
3. **Build and flash:**
   ```
   pio run -t upload
   ```
   No buttons need holding; the USB-C port is a full serial connection.
4. **Watch the log (optional):** `pio device monitor` shows Wi-Fi, clock-chip and NTP messages.

If flashing fails with "Failed to connect", try a different USB-C cable: many are charge-only.

### Going back to stock or AWTRIX

* Stock: `esptool.py --baud 921600 write_flash 0x0 tc001_stock_backup.bin`
* AWTRIX NG: use its web installer as usual.

## Tests

The drawing code and the NTP packet handling have no Arduino dependencies and are covered by host-side tests (they print each clock face as text):

```
pio test -e native
```

## Files

| File | What's in it |
|---|---|
| `include/config.h` | Display, time zone and other settings |
| `include/secrets.h` | Your Wi-Fi, network and location (git ignores it; start from `secrets.example.h`) |
| `src/main.cpp` | Wi-Fi, NTP client, clock chip, buttons, brightness, battery, LED output |
| `src/clockface.*` | Fonts and layout of all three pages (pure C++) |
| `src/ntp_packet.*` | NTP request/reply handling (pure C++) |
| `test/` | Host tests |

## Hardware reference (TC001)

LED matrix GPIO32 (WS2812B, 256 LEDs, serpentine rows, GRB). Buttons GPIO26 / 27 / 14 (left / middle / right, active low). Buzzer GPIO15 (held low here, so it stays silent). Light sensor GPIO35. Battery voltage GPIO34 (analog). I²C SDA 21 / SCL 22: DS1307 clock chip at 0x68, SHT3x temperature sensor at 0x44 (unused). Pin numbers taken from the AWTRIX NG ESP32 profile and [rroels/ulanzi_tc001_hardware](https://github.com/rroels/ulanzi_tc001_hardware).
