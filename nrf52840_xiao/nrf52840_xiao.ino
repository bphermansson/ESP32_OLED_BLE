// desktopNotifier - nRF52840-variant (Seeed XIAO nRF52840 + SSD1306 128x32)
//
// Portning av ESP32-versionen (Chronos) till XIAO nRF52840. I stallet for
// Chronos-appen emulerar kortet en Bangle.js-klocka mot Gadgetbridge pa
// Android: aviseringar kommer som GB({JSON}) over Nordic UART (BLE).
//
// Funktioner portade fran ESP32-versionen:
//  - Klocka + datum nar ingen avisering visas (tid synkas fran mobilen)
//  - Anslutningslinje overst: heldragen = ansluten, blinkande = ej ansluten
//    (motsvarar gron/rod linje pa ESP32-versionen; OLED:en ar monokrom)
//  - Avisering visas 30 s, lang titel scrollar, text bryts och klipps
//  - DND (do not disturb): schema nedan + manuell via Gadgetbridge-meddelande.
//    Under DND visas inga aviseringar, LED/buzzer ar tysta och displayen
//    dimmas (display.dim), precis som SSD1306-laget i ESP32-versionen.
//  - Indikator-LED blinkar i 5 s vid ny avisering; inbyggd LED lyser nar
//    ansluten och DND ar av
//  - Svenska tecken (UTF-8/Latin-1/\u-escape -> CP437) och emoji-alias
//    (<3, :), (Y) m.fl., samma tabell som src/displayText.cpp)
//  - Valfri buzzer-pling (motsvarar MAX98357A-ljudet; av som standard)
//
// Board package: "Seeed nRF52 Boards" (INTE mbed-varianten, den saknar
// Bluefruit). Bibliotek: Adafruit SSD1306 + Adafruit GFX.
// Koppling: OLED SDA->D4, SCL->D5, VCC->3V3, GND->GND. Buzzer (valfri)
// mellan BUZZER_PIN och GND.

#include <bluefruit.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <time.h>

// ---------- Installningar (motsvarar platformio.ini i ESP32-versionen) ----
#define DND_ENABLED      true   // schema nedan; false = aldrig DND via schema
#define DND_START_HOUR   22     // DND fran 22:00 ...
#define DND_END_HOUR     7      // ... till 07:00 (over midnatt)
#define NOTIFY_TIMEOUT_MS 30000 // avisering visas 30 s, som ESP32-versionen
#define BUZZER_PIN       -1     // t.ex. D0 for pling; -1 = ingen buzzer
#define SCREEN_ROTATION  0      // 0-3, som ESP32-versionen
// Nattlig omstart 04:00 finns i ESP32-versionen men ar av har: nRF saknar
// RTC-minne som overlever omstart pa samma satt, sa den skulle loopa
// 04:00-04:01. Satt till true pa egen risk.
// #define NIGHTLY_RESTART true

BLEDis  bledis;
BLEUart bleuart;
Adafruit_SSD1306 display(128, 32, &Wire, -1);

String line;
bool connected = false;
bool manualDnd = false;          // satt via {"t":"dnd"} / {"t":"quiet"}
bool displayDimmed = false;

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
// Unicode-kodpunkt -> displaytext (CP437-koder / emoji-alias).
String cpToDisplay(uint32_t cp) {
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
  char c;
  switch (cp) {
    case 0x00E5: c = (char)0x86; break;  // a med ring
    case 0x00E4: c = (char)0x84; break;  // a med prickar
    case 0x00F6: c = (char)0x94; break;  // o med prickar
    case 0x00C5: c = (char)0x8F; break;
    case 0x00C4: c = (char)0x8E; break;
    case 0x00D6: c = (char)0x99; break;
    case 0x00E9: c = (char)0x82; break;
    case 0x00E8: c = (char)0x8A; break;
    case 0x00FC: c = (char)0x81; break;
    case 0x00DC: c = (char)0x9A; break;
    case 0x00DF: c = (char)0xE1; break;
    case 0x2013: case 0x2014: c = '-'; break;
    case 0x2018: case 0x2019: c = '\''; break;
    case 0x201C: case 0x201D: c = '"'; break;
    case 0x2026: c = '.'; break;
    case 0x00A0: c = ' '; break;
    default: c = (cp >= 32 && cp < 127) ? (char)cp : '?'; break;
  }
  return String(c);
}

// Plockar ett JSON-strangfalt, displayfardigt. Hanterar UTF-8, Latin-1 och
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
        if (ok) out += cpToDisplay(cp);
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
      out += cpToDisplay(((c & 0x1F) << 6) | ((uint8_t)json[i + 1] & 0x3F));
      i += 2; continue;
    }
    if (c >= 0xE0 && i + 2 < (int)json.length() &&
        ((uint8_t)json[i + 1] & 0xC0) == 0x80 &&
        ((uint8_t)json[i + 2] & 0xC0) == 0x80) {
      out += cpToDisplay(((c & 0x0F) << 12) |
                         (((uint8_t)json[i + 1] & 0x3F) << 6) |
                         ((uint8_t)json[i + 2] & 0x3F));
      i += 3; continue;
    }
    if (c >= 0xF0 && i + 3 < (int)json.length() &&
        ((uint8_t)json[i + 1] & 0xC0) == 0x80 &&
        ((uint8_t)json[i + 2] & 0xC0) == 0x80 &&
        ((uint8_t)json[i + 3] & 0xC0) == 0x80) {
      out += cpToDisplay(((uint32_t)(c & 0x07) << 18) |
                         (((uint32_t)json[i + 1] & 0x3F) << 12) |
                         (((uint32_t)json[i + 2] & 0x3F) << 6) |
                         ((uint8_t)json[i + 3] & 0x3F));
      i += 4; continue;
    }
    if (c >= 0x80) { out += cpToDisplay(c); i++; continue; }  // Latin-1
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

// ---------- Display ---------------------------------------------------------
void drawConnectionLine() {
  // Heldragen linje = ansluten; blinkande streckad = ej ansluten.
  if (connected) {
    display.drawFastHLine(0, 0, 128, SSD1306_WHITE);
  } else if ((millis() / 500) % 2) {
    for (int x = 0; x < 128; x += 8) display.drawFastHLine(x, 0, 4, SSD1306_WHITE);
  }
}

void showClock() {
  display.clearDisplay();
  drawConnectionLine();
  display.setTextColor(SSD1306_WHITE);
  tm lt;
  if (localTime(lt)) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", lt.tm_hour, lt.tm_min);
    display.setTextSize(2);
    display.setCursor(34, 4);
    display.print(buf);
    static const char *days[] = {"son", "man", "tis", "ons", "tor", "fre", "lor"};
    static const char *mons[] = {"jan","feb","mar","apr","maj","jun",
                                 "jul","aug","sep","okt","nov","dec"};
    snprintf(buf, sizeof(buf), "%s %d %s", days[lt.tm_wday], lt.tm_mday, mons[lt.tm_mon]);
    display.setTextSize(1);
    display.setCursor(34, 23);
    display.print(buf);
    if (isDndActive()) { display.setCursor(112, 23); display.print("DND"); }
  } else {
    display.setTextSize(1);
    display.setCursor(0, 8);
    display.println("Bangle.js xiao");
    display.println(connected ? "Ansluten" : "V\x84ntar p\x86 mobil...");
  }
  display.display();
}

void showNotification() {
  display.clearDisplay();
  drawConnectionLine();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  // Rad 1: app (kapad). Rad 2: titel, scrollar om den ar langre an 21 tecken.
  display.setCursor(0, 2);
  display.print(msgSrc.substring(0, 21));
  String title = msgTitle;
  if (title.length() > 21) {
    int span = title.length() - 21 + 3;
    int off = (millis() / 300) % span;
    if (off > (int)title.length() - 21) off = title.length() - 21;
    title = title.substring(off, off + 21);
  }
  display.setCursor(0, 11);
  display.print(title);
  display.setCursor(0, 20);
  display.print(msgBody.substring(0, 42));  // tva rader, klipps som ESP32
  display.display();
}

void playPling() {
#if BUZZER_PIN >= 0
  tone(BUZZER_PIN, 1046, 300);  // C6, som ESP32-versionens pling
#endif
}

// ---------- Gadgetbridge-meddelanden ---------------------------------------
void onNotification(const String &src, const String &title, const String &body) {
  Serial.print("Notification: "); Serial.println(title);
  if (isDndActive()) return;  // DND: visa ingenting, som ESP32-versionen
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
#if BUZZER_PIN >= 0
  pinMode(BUZZER_PIN, OUTPUT);
#endif

  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  display.cp437(true);
  display.setRotation(SCREEN_ROTATION);
  showClock();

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
  if (dnd != displayDimmed) { display.dim(dnd); displayDimmed = dnd; }
  if (dnd) { notificationActive = false; indicatorBlinking = false; }

  // Inbyggd LED: lyser nar ansluten och DND av; blinkar 5 s vid avisering.
  bool ledOn = false;
  if (!dnd && indicatorBlinking) {
    if (cur - indicatorTimer >= 5000) indicatorBlinking = false;
    else ledOn = (cur / 300) % 2;
  } else if (!dnd && connected) {
    ledOn = true;
  }
  digitalWrite(LED_GREEN, ledOn ? LOW : HIGH);

  if (!dnd && notificationActive && cur - notificationTimer < NOTIFY_TIMEOUT_MS) {
    showNotification();  // ritas om for titel-scroll
  } else {
    notificationActive = false;
    showClock();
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
