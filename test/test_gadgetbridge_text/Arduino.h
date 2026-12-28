#pragma once

#include <string>

class String {
 public:
  String() = default;
  String(const char *text) : value(text) {}
  String(char character) : value(1, character) {}

  size_t length() const { return value.length(); }
  const char *c_str() const { return value.c_str(); }
  char operator[](size_t index) const { return value[index]; }
  int indexOf(const String &text) const {
    size_t index = value.find(text.value);
    return index == std::string::npos ? -1 : static_cast<int>(index);
  }
  String &operator+=(const String &text) {
    value += text.value;
    return *this;
  }
  String &operator+=(char character) {
    value += character;
    return *this;
  }
  friend String operator+(const String &left, const String &right) {
    return String((left.value + right.value).c_str());
  }

 private:
  std::string value;
};
