#ifndef TEST_NOTIFICATION_ARDUINO_H
#define TEST_NOTIFICATION_ARDUINO_H

#include <string>

class String {
 public:
  String() = default;
  String(const char *text) : value(text) {}
  const char *c_str() const { return value.c_str(); }
  String substring(size_t start, size_t end) const {
    return String(value.substr(start, end - start).c_str());
  }

 private:
  std::string value;
};

struct TestSerial {
  template <typename T> void print(const T &) {}
  template <typename T> void println(const T &) {}
};

extern TestSerial Serial;
unsigned long millis();

#endif
