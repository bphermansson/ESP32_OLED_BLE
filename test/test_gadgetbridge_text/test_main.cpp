#include <cassert>
#include <cstdint>
#include <string>

#include "../../nrf52840_xiao/gadgetbridge_text.h"

static std::string body(const char *message) {
  return jsonField(message, "body").c_str();
}

int main() {
  const std::string swedish = "\xc3\xa5\xc3\xa4\xc3\xb6 \xc3\x85\xc3\x84\xc3\x96";
  assert(body("{\"body\":\"\\xe5\\xe4\\xf6 \\xC5\\xC4\\xD6\"}") == swedish);
  assert(body("{\"body\":\"\\u00e5\\u00e4\\u00f6 \\u00c5\\u00c4\\u00d6\"}") == swedish);
  assert(body("{\"body\":\"\xc3\xa5\xc3\xa4\xc3\xb6 \xc3\x85\xc3\x84\xc3\x96\"}") == swedish);
  assert(body("{\"body\":\"\\\\xe4\"}") == "\\xe4");
  assert(body("{\"body\":\"\\xG4 \\xA\"}") == "xG4 xA");
  assert(body("{\"body\":\"\\x41\\x20B\"}") == "A B");
}
