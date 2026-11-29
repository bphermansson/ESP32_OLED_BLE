#ifndef TEST_NOTIFICATION_CHRONOS_H
#define TEST_NOTIFICATION_CHRONOS_H

#include <Arduino.h>

struct Notification {
  int icon;
  String app;
  String time;
  String title;
  String message;
};

#endif
