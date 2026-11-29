#include <cassert>
#include <cstring>
#include "notificationCallback.h"

TestSerial Serial;
unsigned long timer = 0;
unsigned long indicatorTimer = 0;
bool scrOff = true;
bool notificationActive = false;
bool indicatorBlinking = false;

unsigned long millis() { return 100; }
bool isDndActive() { return false; }

int main() {
  Notification notification{};
  notification.title = "ABCDEFGHIJK\xc3\xa5 long notification title";
  notification.message = "Notification message";
  notificationCallback(notification);

  assert(std::strcmp(msgTitle.c_str(), notification.title.c_str()) == 0);
  assert(std::strcmp(msg.c_str(), notification.message.c_str()) == 0);
  assert(notificationActive);
  assert(notificationRevision() == 1);
}
