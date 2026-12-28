#pragma once

#include <Arduino.h>

// ---------- Textavkodning (samma ide som src/displayText.cpp) --------------
// Unicode-kodpunkt -> text (UTF-8 / emoji-alias).
inline String cpToText(uint32_t cp) {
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
// \x- och \u-escape inkl. surrogate-par (emoji).
inline String jsonField(const String &json, const char *key) {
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
      } else if (e == 'x' && i + 2 < (int)json.length()) {
        uint32_t cp = 0; bool ok = true;
        for (int k = 1; k <= 2; k++) {
          char h = json[i + k]; cp <<= 4;
          if (h >= '0' && h <= '9') cp |= h - '0';
          else if (h >= 'a' && h <= 'f') cp |= h - 'a' + 10;
          else if (h >= 'A' && h <= 'F') cp |= h - 'A' + 10;
          else ok = false;
        }
        if (ok) {
          out += cpToText(cp);
          i += 2;
        } else {
          out += e;
        }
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

