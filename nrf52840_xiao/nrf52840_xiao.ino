// desktopNotifier - nRF52840-variant (Seeed XIAO nRF52840)
//
// Portning av ESP32-versionen (Chronos) till XIAO nRF52840. I stallet for
// Chronos-appen emulerar kortet en Bangle.js-klocka mot Gadgetbridge pa
// Android: aviseringar kommer som GB({JSON}) over Nordic UART (BLE).
//
// Display: samma ST7789 TFT 240x320 som ESP32-versionen (rotation 1 =
// liggande 320x240, mork bakgrund, gron/rod anslutningslinje), driven med
// Adafruit ST7789 + GFX over hardvaru-SPI. Aviseringar skrivs aven till
// Serial.
//
// Koppling XIAO nRF52840 -> ST7789-modul:
//   3V3 -> VCC        GND -> GND
//   D0  -> SCLK/SCK   D3  -> MOSI/SDA   (hardvaru-SPI)
//   D4  -> CS         D1  -> DC         D2 -> RST/RES
// D5 reserveras som oanvand SPI MISO; lamna den oansluten.
//
// Funktioner portade fran ESP32-versionen:
//  - Klocka + datum nar ingen avisering visas (tid synkas fran mobilen)
//  - Avisering aktiv i 30 s, lang titel scrollar, text bryts under titeln
//  - DND (do not disturb): schema nedan + manuell via Gadgetbridge-meddelande.
//    Under DND visas inga aviseringar, LED/buzzer ar tysta och
//    displayens farger dimmas (bakgrundsbelysningen ar oforandrad).
//  - Indikator-LED blinkar i 5 s vid ny avisering; inbyggd LED lyser nar
//    ansluten och DND ar av
//  - Svenska tecken och emoji-alias (<3, :), (Y) m.fl., samma tabell som
//    src/displayText.cpp). Adafruit GFX klassiska font saknar a/a/o med
//    ring/prickar, sa de ritas som basbokstav + manuellt ritade prickar/ring
//    (se drawText) - ingen translitterering, texten forblir korrekt.
//  - Valfri buzzer-pling (motsvarar MAX98357A-ljudet; av som standard)
//
// Board package: "Seeed nRF52 Boards" (INTE mbed-varianten, den saknar
// Bluefruit). Bibliotek: Adafruit GFX, Adafruit ST7735 and ST7789 och
// Adafruit NeoPixel. Buzzer (valfri) mellan BUZZER_PIN och GND.

#include <bluefruit.h>
#include <time.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <Adafruit_NeoPixel.h>

// ---------- Installningar (motsvarar platformio.ini i ESP32-versionen) ----
#define DND_ENABLED      true   // schema nedan; false = aldrig DND via schema
#define DND_START_HOUR   22     // DND fran 22:00 ...
#define DND_END_HOUR     7      // ... till 07:00 (over midnatt)
#define NOTIFY_TIMEOUT_MS 30000 // avisering aktiv 30 s, som ESP32-versionen
#define BUZZER_PIN       -1     // t.ex. D6 for pling; -1 = ingen buzzer
#ifndef INDICATORLED
#define INDICATORLED     D10    // WS2811 datapinne
#endif
// ST7789 (samma display som ESP32-versionen: 240x320, rotation 1)
#define TFT_CS           D4
#define TFT_DC           D1
#define TFT_RST          D2
#define TFT_SCK          D0
#define TFT_MOSI         D3
#define TFT_MISO         D5     // Reserverad, inte ansluten till displayen
#define TFT_ROTATION     1      // 1 = liggande 320x240, som ESP32-versionen
// Nattlig omstart 04:00 finns i ESP32-versionen men ar av har: nRF saknar
// RTC-minne som overlever omstart pa samma satt, sa den skulle loopa
// 04:00-04:01. Satt till true pa egen risk.
// #define NIGHTLY_RESTART true

BLEDis  bledis;
BLEUart bleuart;
Adafruit_ST7789 tft(&SPI, TFT_CS, TFT_DC, TFT_RST);
Adafruit_NeoPixel indicator(1, INDICATORLED, NEO_GRB + NEO_KHZ800);

void setIndicator(bool on) {
  static bool wasOn = false;
  if (on == wasOn) return;
  indicator.setPixelColor(0, on ? indicator.Color(255, 255, 255) : 0);
  indicator.show();
  wasOn = on;
}

// Farger som ESP32-versionens LVGL-UI (ui.c), RGB565
#define COL_BG     0x070E1B  // morkbla bakgrund -> konverteras nedan
static bool displayDimmed = false;
static uint16_t rgb565(uint32_t rgb) {
  if (displayDimmed) {
    uint32_t r = ((rgb >> 16) & 0xFF) * 22 / 100;
    uint32_t g = ((rgb >> 8) & 0xFF) * 22 / 100;
    uint32_t b = (rgb & 0xFF) * 22 / 100;
    rgb = (r << 16) | (g << 8) | b;
  }
  return (uint16_t)(((rgb >> 19) & 0x1F) << 11 | ((rgb >> 10) & 0x3F) << 5 |
                    ((rgb >> 3) & 0x1F));
}

String line;
bool connected = false;
bool manualDnd = false;          // satt via {"t":"dnd"} / {"t":"quiet"}

// Klocka: epoch fran mobilen + millis() da den sattes.
bool timeSynced = false;
uint32_t epochAtSync = 0;
uint32_t millisAtSync = 0;
int tzOffsetHours = 0;           // fran E.setTimeZone(...) om den skickas

// Aktuell avisering
bool notificationActive = false;
uint32_t notificationTimer = 0;
String msgSrc, msgTitle, msgBody;
bool indicatorBlinking = false;
uint32_t indicatorTimer = 0;
int lastRestartDate = -1;

// ---------- Textavkodning (samma ide som src/displayText.cpp) --------------
// Unicode-kodpunkt -> text (UTF-8 / emoji-alias).
String cpToText(uint32_t cp) {
  switch (cp) {  // emoji-alias, samma tabell som ESP32-versionen
    case 0x2665: case 0x2764: case 0x1F90D: case 0x1F90E: case 0x1F9E1:
    case 0x1F49B: case 0x1F49A: case 0x1F499: case 0x1F49C: case 0x1F5A4:
    case 0x1FA77: case 0x1FA78: case 0x1F60D: case 0x1F970: return "<3";
    case 0x1F44D: return "(Y)";
    case 0x1F44E: return "(N)";
    case 0x1F600: case 0x1F603: case 0x1F604: case 0x1F601: case 0x1F606:
    case 0x1F60A: case 0x1F642: case 0x263A: return ":)";
    case 0x1F605: case 0x1F609: return ";)";
    case 0x1F602: case 0x1F923: return "xD";
    case 0x1F622: case 0x1F62D: return ":'(";
    case 0x1F641: case 0x1F61E: case 0x1F615: return ":(";
    case 0x1F621: case 0x1F92C: return ">:(";
    case 0x1F60E: return "B-)";
    case 0x1F44F: return "[clap]";
    case 0x1F64F: return "[pray]";
    case 0x1F389: return "[party]";
    case 0x1F525: return "[fire]";
    case 0x2705:  return "[ok]";
    case 0x274C: case 0x274E: return "[x]";
    default: break;
  }
  if ((cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0x1F3FB && cp <= 0x1F3FF) ||
      cp == 0x200D || cp == 0x20E3) return "";  // variation/skin/ZWJ
  switch (cp) {
    case 0x00E5: return "\xC3\xA5";  // a med ring
    case 0x00E4: return "\xC3\xA4";  // a med prickar
    case 0x00F6: return "\xC3\xB6";  // o med prickar
    case 0x00C5: return "\xC3\x85";
    case 0x00C4: return "\xC3\x84";
    case 0x00D6: return "\xC3\x96";
    case 0x00E9: return "\xC3\xA9";
    case 0x00E8: return "\xC3\xA8";
    case 0x00FC: return "\xC3\xBC";
    case 0x00DC: return "\xC3\x9C";
    case 0x00DF: return "\xC3\x9F";
    case 0x2013: case 0x2014: return "-";
    case 0x2018: case 0x2019: return "'";
    case 0x201C: case 0x201D: return "\"";
    case 0x2026: return ".";
    case 0x00A0: return " ";
    default: break;
  }
  char c = (cp >= 32 && cp < 127) ? (char)cp : '?';
  return String(c);
}

// Plockar ett JSON-strangfalt som text. Hanterar UTF-8, Latin-1 och
// \u-escape inkl. surrogate-par (emoji).
String jsonField(const String &json, const char *key) {
  String pat = String("\"") + key + "\":\"";
  int i = json.indexOf(pat);
  if (i < 0) return "";
  i += pat.length();
  String out;
  while (i < (int)json.length()) {
    uint8_t c = (uint8_t)json[i];
    if (c == '"') break;
    if (c == '\\' && i + 1 < (int)json.length()) {
      char e = json[++i];
      if (e == 'u' && i + 4 < (int)json.length()) {
        uint32_t cp = 0; bool ok = true;
        for (int k = 1; k <= 4; k++) {
          char h = json[i + k]; cp <<= 4;
          if (h >= '0' && h <= '9') cp |= h - '0';
          else if (h >= 'a' && h <= 'f') cp |= h - 'a' + 10;
          else if (h >= 'A' && h <= 'F') cp |= h - 'A' + 10;
          else ok = false;
        }
        i += 4;
        // Surrogate-par: \uD83D\uDE00 -> en kodpunkt
        if (ok && cp >= 0xD800 && cp <= 0xDBFF &&
            i + 6 < (int)json.length() && json[i + 1] == '\\' && json[i + 2] == 'u') {
          uint32_t lo = 0; bool ok2 = true;
          for (int k = 3; k <= 6; k++) {
            char h = json[i + k]; lo <<= 4;
            if (h >= '0' && h <= '9') lo |= h - '0';
            else if (h >= 'a' && h <= 'f') lo |= h - 'a' + 10;
            else if (h >= 'A' && h <= 'F') lo |= h - 'A' + 10;
            else ok2 = false;
          }
          if (ok2 && lo >= 0xDC00 && lo <= 0xDFFF) {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
            i += 6;
          }
        }
        if (ok) out += cpToText(cp);
      } else if (e == 'n' || e == 'r' || e == 't') {
        out += ' ';
      } else {
        out += e;
      }
      i++;
      continue;
    }
    if (c >= 0xC2 && c <= 0xDF && i + 1 < (int)json.length() &&
        ((uint8_t)json[i + 1] & 0xC0) == 0x80) {
      out += cpToText(((c & 0x1F) << 6) | ((uint8_t)json[i + 1] & 0x3F));
      i += 2; continue;
    }
    if (c >= 0xE0 && i + 2 < (int)json.length() &&
        ((uint8_t)json[i + 1] & 0xC0) == 0x80 &&
        ((uint8_t)json[i + 2] & 0xC0) == 0x80) {
      out += cpToText(((c & 0x0F) << 12) |
                         (((uint8_t)json[i + 1] & 0x3F) << 6) |
                         ((uint8_t)json[i + 2] & 0x3F));
      i += 3; continue;
    }
    if (c >= 0xF0 && i + 3 < (int)json.length() &&
        ((uint8_t)json[i + 1] & 0xC0) == 0x80 &&
        ((uint8_t)json[i + 2] & 0xC0) == 0x80 &&
        ((uint8_t)json[i + 3] & 0xC0) == 0x80) {
      out += cpToText(((uint32_t)(c & 0x07) << 18) |
                         (((uint32_t)json[i + 1] & 0x3F) << 12) |
                         (((uint32_t)json[i + 2] & 0x3F) << 6) |
                         ((uint8_t)json[i + 3] & 0x3F));
      i += 4; continue;
    }
    if (c >= 0x80) { out += cpToText(c); i++; continue; }  // Latin-1
    out += (char)c;
    i++;
  }
  return out;
}

long jsonNumber(const String &json, const char *key, long fallback) {
  String pat = String("\"") + key + "\":";
  int i = json.indexOf(pat);
  if (i < 0) return fallback;
  return json.substring(i + pat.length()).toInt();
}

// ---------- Tid / DND -------------------------------------------------------
uint32_t nowEpoch() {
  return epochAtSync + (millis() - millisAtSync) / 1000;
}

bool localTime(tm &out) {
  if (!timeSynced) return false;
  time_t t = (time_t)nowEpoch() + tzOffsetHours * 3600;
  gmtime_r(&t, &out);
  return true;
}

bool isDndActive() {
  if (manualDnd) return true;
  if (!DND_ENABLED) return false;
  tm lt;
  if (!localTime(lt)) return false;  // utan synkad tid: inget schema-DND
  int h = lt.tm_hour;
  if (DND_START_HOUR <= DND_END_HOUR) return h >= DND_START_HOUR && h < DND_END_HOUR;
  return h >= DND_START_HOUR || h < DND_END_HOUR;  // over midnatt
}

void setEpoch(uint32_t epoch) {
  epochAtSync = epoch;
  millisAtSync = millis();
  timeSynced = true;
}

// ---------- Display (ST7789, samma som ESP32-versionen) -------------------
// Vyerna speglar ESP32-versionen: mork bakgrund, gron/rod anslutningslinje
// overst, klocka+datum i vila, avisering med scrollande titel. Allt skrivs
// aven till Serial (bara nar innehall andras).
static String lastShown;
static uint32_t lastDrawMs = 0;
static int scrollOffset = 0;

// Ritar UTF-8-text med GFX klassiska font. a/a/o med ring/prickar (och
// e/u med accent) saknas i fonten: basbokstaven ritas och prickar/ring
// laggs till manuellt ovanfor, sa svenska ord visas korrekt.
// Returnerar bredden i pixlar. x/y = ovre vanstra hornet.
static int drawText(Adafruit_GFX &target, int x, int y, const String &text,
                    uint8_t size, uint16_t color) {
  const int cw = 6 * size;   // klassisk font: 6 px/tecken inkl. mellanrum
  const int ch = 8 * size;
  target.setTextSize(size);
  target.setTextColor(color);
  target.setTextWrap(false);
  int cx = x;
  for (int i = 0; i < (int)text.length();) {
    uint8_t c = (uint8_t)text[i];
    char base = 0;
    int mark = 0;  // 1 = prickar, 2 = ring, 3 = accent
    if (c == 0xC3 && i + 1 < (int)text.length()) {
      uint8_t d = (uint8_t)text[i + 1];
      switch (d) {
        case 0xA5: base = 'a'; mark = 2; break;  // a med ring
        case 0xA4: base = 'a'; mark = 1; break;  // a med prickar
        case 0xB6: base = 'o'; mark = 1; break;  // o med prickar
        case 0x85: base = 'A'; mark = 2; break;
        case 0x84: base = 'A'; mark = 1; break;
        case 0x96: base = 'O'; mark = 1; break;
        case 0xA9: case 0xA8: base = 'e'; mark = 3; break;
        case 0xBC: base = 'u'; mark = 1; break;
        case 0x9C: base = 'U'; mark = 1; break;
        case 0x9F: base = 's'; break;            // sharp s -> s
        default: break;
      }
      if (base) i += 2;
    }
    if (!base) {
      if (c >= 32 && c < 127) { base = (char)c; i++; }
      else { base = '?'; i++; }
    }
    target.setCursor(cx, y);
    target.print(base);
    if (mark == 1) {  // tva prickar ovanfor bokstaven
      int py = y - size;
      target.fillRect(cx + size, py, size, size, color);
      target.fillRect(cx + 3 * size, py, size, size, color);
    } else if (mark == 2) {  // ring ovanfor
      target.drawCircle(cx + 2 * size, y - size, size, color);
    } else if (mark == 3) {  // accent
      target.drawLine(cx + 3 * size, y - size, cx + size, y, color);
    }
    cx += cw;
    (void)ch;
  }
  return cx - x;
}

static int textWidth(const String &text, uint8_t size) {
  int n = 0;
  for (int i = 0; i < (int)text.length(); i++)
    if (((uint8_t)text[i] & 0xC0) != 0x80) n++;  // rakna kodpunkter
  return n * 6 * size;
}

// Bryter text till rader som ryms i maxWidth pixlar (ordvis; UTF-8-sakert
// eftersom brytning bara sker vid mellanslag). Ritar fran y, max maxLines.
static void drawWrapped(int x, int y, const String &text, uint8_t size,
                        uint16_t color, int maxWidth, int maxLines) {
  const int lineH = 8 * size + 4;
  String rest = text;
  for (int line = 0; line < maxLines && rest.length(); line++) {
    String row = rest;
    while (row.length() && textWidth(row, size) > maxWidth) {
      int sp = row.lastIndexOf(' ');
      if (sp <= 0) {  // ett enda langt ord: klipp teckenvis
        while (row.length() && textWidth(row, size) > maxWidth)
          row.remove(row.length() - 1);
        break;
      }
      row = row.substring(0, sp);
    }
    drawText(tft, x, y + line * lineH, row, size, color);
    rest = (row.length() < rest.length())
               ? rest.substring(row.length() + (rest[row.length()] == ' ' ? 1 : 0))
               : "";
    rest.trim();
  }
}

static void drawConnLine(bool isConnected) {
  tft.fillRect(0, 0, tft.width(), 4,
               isConnected ? rgb565(0x00FF00) : rgb565(0xFF0000));
}

void onShowNotification(const String &src, const String &title,
                        const String &body) {
  const int titleSize = 4;
  const int bodySize = 4;
  const int titleY = 55;
  const int titleTop = titleY - 2 * titleSize;
  const int titleHeight = 10 * titleSize;
  const int bodyY = titleTop + titleHeight + 2 * bodySize;
  const int bodyLineHeight = 8 * bodySize + 4;
  const int bodyLines = 1 + (tft.height() - bodyY - 8 * bodySize) / bodyLineHeight;
  static GFXcanvas16 titleCanvas(tft.width(), titleHeight);
  if (!titleCanvas.getBuffer()) {
    Serial.println("Failed to allocate notification title buffer");
    while (true) delay(1000);
  }
  String shown = src + "|" + title + "|" + body;
  bool changed = (shown != lastShown);
  if (changed) {
    lastShown = shown;
    scrollOffset = 0;
    lastDrawMs = 0;
    Serial.print("[");
    Serial.print(src);
    Serial.print("] ");
    Serial.println(title);
    if (body.length()) Serial.println(body);
  }
  // Lang titel scrollar: rita om var 300:e ms med nytt offset.
  int titleW = textWidth(title, titleSize);
  bool scrolls = titleW > tft.width() - 16;
  uint32_t now = millis();
  if (!changed && (!scrolls || now - lastDrawMs < 300)) return;
  lastDrawMs = now;
  if (scrolls && !changed) {
    scrollOffset += 6 * titleSize;
    if (scrollOffset > titleW + 40) scrollOffset = -tft.width() + 40;
  }
  if (changed) {
    tft.fillScreen(rgb565(COL_BG));
    drawConnLine(true);
    int sourceSize = 3;
    while (sourceSize > 1 && textWidth(src, sourceSize) > tft.width() - 16)
      --sourceSize;
    drawText(tft, 8, 16, src, sourceSize, rgb565(0x8E9FB8));
    drawWrapped(8, bodyY, body, bodySize, rgb565(0xFFFFFF),
                tft.width() - 16, bodyLines);
  }
  titleCanvas.fillScreen(rgb565(COL_BG));
  drawText(titleCanvas, 8 - scrollOffset, titleY - titleTop, title, titleSize,
           rgb565(0xF1F5F9));
  tft.drawRGBBitmap(0, titleTop, titleCanvas.getBuffer(), titleCanvas.width(),
                    titleCanvas.height());
}

void onShowClock(const String &time, const String &date, bool isConnected,
                 bool dnd) {
  String shown = time + "|" + date + "|" + (isConnected ? "1" : "0") +
                 "|" + (dnd ? "DND" : "");
  if (shown == lastShown) return;
  lastShown = shown;
  Serial.print(time);
  Serial.print(" ");
  Serial.print(date);
  if (!isConnected) Serial.print(" (ej ansluten)");
  if (dnd) Serial.print(" DND");
  Serial.println();
  tft.fillScreen(rgb565(COL_BG));
  drawConnLine(isConnected);
  int tw = textWidth(time, 10);
  drawText(tft, (tft.width() - tw) / 2, 45, time, 10, rgb565(0xF1F5F9));
  int dw = textWidth(date, 5);
  drawText(tft, (tft.width() - dw) / 2, 155, date, 5, rgb565(0x8E9FB8));
  if (dnd) {
    int bw = textWidth("DND", 2);
    drawText(tft, (tft.width() - bw) / 2, 216, "DND", 2, rgb565(0xFF0000));
  }
}

void onShowWaiting(bool isConnected) {
  String shown = isConnected ? "waiting-connected" : "waiting";
  if (shown == lastShown) return;
  lastShown = shown;
  Serial.println(isConnected ? "Ansluten" : "Vantar pa mobil...");
  tft.fillScreen(rgb565(COL_BG));
  drawConnLine(isConnected);
  String msg = isConnected ? "Ansluten" : "V\xC3\xA4ntar p\xC3\xA5 mobil...";
  int mw = textWidth(msg, 3);
  drawText(tft, (tft.width() - mw) / 2, 104, msg, 3, rgb565(0xF1F5F9));
}

void playPling() {
#if BUZZER_PIN >= 0
  tone(BUZZER_PIN, 1046, 300);  // C6, som ESP32-versionens pling
#endif
}

// ---------- Gadgetbridge-meddelanden ---------------------------------------
void onNotification(const String &src, const String &title, const String &body) {
  if (isDndActive()) {
    Serial.print("[DND] ");
    Serial.println(title);
    return;  // DND: visa ingenting, som ESP32-versionen
  }
  msgSrc = src;
  msgTitle = title;
  msgBody = body.substring(0, 126);
  notificationActive = true;
  notificationTimer = millis();
  indicatorBlinking = true;
  indicatorTimer = millis();
  playPling();
}

void handleGB(const String &json) {
  String type = jsonField(json, "t");
  if (type == "notify") {
    onNotification(jsonField(json, "src"), jsonField(json, "title"),
                   jsonField(json, "body"));
  } else if (type == "call") {
    String name = jsonField(json, "name");
    onNotification("Samtal", name.length() ? name : jsonField(json, "number"), "");
  } else if (type == "setTime") {
    long t = jsonNumber(json, "time", 0);
    if (t > 0) setEpoch((uint32_t)t);
  } else if (type == "dnd" || type == "quiet") {
    manualDnd = jsonNumber(json, "dnd", jsonNumber(json, "quiet", 0)) != 0;
  }
  // musicinfo/alarm/weather m.m. ignoreras
}

void handleLine(String l) {
  l.trim();
  // Tidssynk fran Gadgetbridge kan komma som JS: setTime(epoch);E.setTimeZone(x)
  int st = l.indexOf("setTime(");
  if (st >= 0) {
    long t = l.substring(st + 8).toInt();
    if (t > 0) setEpoch((uint32_t)t);
    int tz = l.indexOf("setTimeZone(");
    if (tz >= 0) tzOffsetHours = l.substring(tz + 12).toInt();
    return;
  }
  int a = l.indexOf('{');
  int b = l.lastIndexOf('}');
  if (a >= 0 && b > a) handleGB(l.substring(a, b + 1));
}

void connectCb(uint16_t handle) { connected = true; }
void disconnectCb(uint16_t handle, uint8_t reason) { connected = false; }

void setup() {
  Serial.begin(115200);
  pinMode(LED_GREEN, OUTPUT);
  digitalWrite(LED_GREEN, HIGH);  // av (common anode)
  indicator.begin();
  indicator.clear();
  indicator.show();
#if BUZZER_PIN >= 0
  pinMode(BUZZER_PIN, OUTPUT);
#endif

  SPI.setPins(TFT_MISO, TFT_SCK, TFT_MOSI);
  tft.init(240, 320);  // samma panel som ESP32-versionen
  tft.setRotation(TFT_ROTATION);
  tft.fillScreen(rgb565(COL_BG));

  onShowWaiting(false);

  Bluefruit.begin();
  Bluefruit.setTxPower(4);
  Bluefruit.setName("Bangle.js xiao");  // Gadgetbridge kanner igen Bangle.js.*
  Bluefruit.Periph.setConnectCallback(connectCb);
  Bluefruit.Periph.setDisconnectCallback(disconnectCb);

  bledis.setManufacturer("Seeed");
  bledis.setModel("XIAO nRF52840");
  bledis.begin();
  bleuart.begin();

  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addTxPower();
  Bluefruit.Advertising.addService(bleuart);
  Bluefruit.ScanResponse.addName();
  Bluefruit.Advertising.restartOnDisconnect(true);
  Bluefruit.Advertising.setInterval(32, 244);
  Bluefruit.Advertising.setFastTimeout(30);
  Bluefruit.Advertising.start(0);
}

void loop() {
  while (bleuart.available()) {
    char c = bleuart.read();
    if (c == '\n') { handleLine(line); line = ""; }
    else if (c != '\r') {
      line += c;
      if (line.length() > 2048) line = "";
    }
  }

  const uint32_t cur = millis();
  const bool dnd = isDndActive();
  if (dnd) { notificationActive = false; indicatorBlinking = false; }
  if (dnd != displayDimmed) {
    displayDimmed = dnd;
    lastShown = "";
  }

  // Inbyggd LED: lyser nar ansluten och DND av; blinkar 5 s vid avisering.
  bool ledOn = false;
  if (!dnd && indicatorBlinking) {
    if (cur - indicatorTimer >= 5000) indicatorBlinking = false;
    else ledOn = (cur / 300) % 2;
  } else if (!dnd && connected) {
    ledOn = true;
  }
  digitalWrite(LED_GREEN, ledOn ? LOW : HIGH);
  setIndicator(!dnd && indicatorBlinking && (cur / 300) % 2);

  if (!dnd && notificationActive && cur - notificationTimer < NOTIFY_TIMEOUT_MS) {
    onShowNotification(msgSrc, msgTitle, msgBody);
  } else {
    notificationActive = false;
    tm lt;
    if (localTime(lt)) {
      char timeBuf[8];
      char dateBuf[24];
      static const char *days[] = {"s\xc3\xb6n", "m\xc3\xa5n", "tis", "ons",
                                   "tor", "fre", "l\xc3\xb6r"};
      static const char *mons[] = {"jan","feb","mar","apr","maj","jun",
                                   "jul","aug","sep","okt","nov","dec"};
      snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", lt.tm_hour, lt.tm_min);
      snprintf(dateBuf, sizeof(dateBuf), "%s %d %s",
               days[lt.tm_wday], lt.tm_mday, mons[lt.tm_mon]);
      onShowClock(timeBuf, dateBuf, connected, dnd);
    } else {
      onShowWaiting(connected);
    }
  }

#ifdef NIGHTLY_RESTART
  tm lt;
  if (localTime(lt) && lt.tm_hour == 4 && lt.tm_min == 0) {
    int date = (lt.tm_year + 1900) * 1000 + lt.tm_yday;
    if (date != lastRestartDate) { lastRestartDate = date; NVIC_SystemReset(); }
  }
#endif

  delay(50);
}
