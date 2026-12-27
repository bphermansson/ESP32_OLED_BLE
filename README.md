# desktopNotifier
Receive and display Android notifications!
This device emulates a Chronos smart watch and let you see selected notifications directly without the need to pick up the phone or smartwatch.
When no new notification arrives, the screen show current time and date. The GUI also has a green/red line. Red when not connected to the phone, otherwise green.
Long notification titles scroll; messages wrap below the title and are clipped if they exceed the screen.

Based on https://github.com/fbiego/ESP32_OLED_BLE.
Coded by me and Copilot.

## Hardware
The hardware used is a ESP32-C3 with an OLED display. Support for SSD1306- and ST7789-based displays. Optional, add a Led and/or DAC/Amp (MAX98357A) + speaker to get light and sound when a new notification is detected. These can be muted during nighttime.

There's also a variant for the nRF52840 MCU, see below.

## Settings
All setting are done in platformio.ini.
- Set pins for display, leds and amplifier, if used.
- Set `LED_ON` and `LED_OFF` to match the indicator LED wiring; the defaults
  are `HIGH` and `LOW` respectively.
- Select exactly one display by enabling `SSD1306_ENABLED` or `ST7789_ENABLED`
in the build flags, and set the matching screen dimensions and pins.
- Set `SCREEN_ROTATION` to 0, 1, 2, or 3 for 0, 90, 180, or 270 degrees
clockwise. Keep the screen dimensions set to the display's native dimensions.
- During do-not-disturb or sleep, the SSD1306 uses its dim mode. The ST7789
  darkens displayed colors to about 22%; its backlight remains at full brightness.


## Android app

Chronos

<a href='https://chronos.ke/app?id=esp32'><img alt='Download Chronos' height="100px" src='https://chronos.ke/img/chronos.png'/></a>

### Setup
- Go to the watch tab and click on the Watches button
- Pair new watch and select the ESP32
- To test, click Notifications and use Notifications Test to send test messages.
- In Notifications/Apps, set which apps to get notifications from.
- If you wish, set do not disturb times.

## UI tests

After PlatformIO has installed the dependencies, run the native LVGL UI test:

```sh
cmake -S test/test_ui -B /tmp/esp32-oled-ui-test \
  -DLVGL_DIR="$PWD/.pio/libdeps/nologo_esp32c3_super_mini/lvgl"
cmake --build /tmp/esp32-oled-ui-test
/tmp/esp32-oled-ui-test/ui_test
```

The UTF-8 conversion test can be run with:

```sh
g++ -std=c++11 -Itest/test_display_text_utf8 -Iinclude \
  test/test_display_text_utf8/test_main.cpp src/displayText.cpp -o /tmp/display-text-test
/tmp/display-text-test
```

The nightly restart schedule can be tested with:

```sh
g++ -std=c++11 -Iinclude test/test_nightly_restart/test_main.cpp -o /tmp/nightly-restart-test
/tmp/nightly-restart-test
```

The notification callback can be tested with:

```sh
g++ -std=c++11 -Itest/test_notification_callback -Iinclude \
  test/test_notification_callback/test_main.cpp src/notificationCallback.cpp -o /tmp/notification-callback-test
/tmp/notification-callback-test
```


## nRF52840 variant (branch `nrf52840-xiao`)

The `nrf52840_xiao/` folder contains a port for a Seeed XIAO nRF52840 with
an SSD1306 128x32 OLED (I2C 0x3C, SDA=D4, SCL=D5, VCC=3V3). Instead of the
Chronos app it emulates a Bangle.js watch for the **Bangle.js Gadgetbridge**
Android app: notifications arrive as `GB({JSON})` over Nordic UART (BLE),
and the board advertises as `Bangle.js xiao`.

Ported from the ESP32 version: clock + date when idle (time synced from the
phone), connection line at the top (solid = connected, blinking dashed =
not connected; the OLED is monochrome so there is no green/red), 30 s
notification display with scrolling long titles and clipped wrapped text,
indicator LED blinking for 5 s, Swedish characters and emoji aliases
(`<3`, `:)`, `(Y)` ...), and do-not-disturb.

DND on the nRF variant is a schedule in the sketch (`DND_START_HOUR` /
`DND_END_HOUR`, default 22:00-07:00, needs synced time) plus an optional
manual `{"t":"dnd"}` Gadgetbridge message. During DND notifications are not
shown, LED/buzzer stay silent and the SSD1306 is dimmed, same as the ESP32
SSD1306 behaviour. An optional buzzer on `BUZZER_PIN` replaces the
MAX98357A pling (off by default). The 04:00 nightly restart is not enabled:
the nRF has no RTC memory surviving reset the same way, so it would loop
04:00-04:01.

Build with Arduino IDE: board package **Seeed nRF52 Boards** (not the
mbed-enabled variant, it lacks Bluefruit), libraries Adafruit SSD1306 +
Adafruit GFX. Open `nrf52840_xiao/nrf52840_xiao.ino` and upload; if upload
fails with a DFU error, double-click the reset button and retry.
Alternatively, build with PlatformIO using
`pio run -e seeed-xiao-afruitnrf52-nrf52840` (add `-t upload` to upload).
In Gadgetbridge: grant notification access, add device, select
`Bangle.js xiao` and pair.
