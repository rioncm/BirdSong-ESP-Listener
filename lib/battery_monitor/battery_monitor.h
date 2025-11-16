
#pragma once

#include <Arduino.h>

#ifndef BSE_BATTERY_ADC_PIN
#define BSE_BATTERY_ADC_PIN A0
#endif

struct BatterySample {
  bool available = false;
  float voltage = 0.0f;
  uint8_t percent = 0;
  bool low = false;
};

class BatteryMonitor {
 public:
  BatteryMonitor(int analogPin = BSE_BATTERY_ADC_PIN,
                 float resistorHighOhms = 470000.0f,
                 float resistorLowOhms = 100000.0f,
                 float emptyVoltage = 3.0f,
                 float fullVoltage = 4.2f);

  void begin();
  BatterySample sample();
  BatterySample lastSample() const { return lastSample_; }

 private:
  BatterySample computeSample(float senseMillivolts) const;

  int analogPin_ = -1;
  float dividerScale_ = 1.0f;
  float minVoltage_ = 3.0f;
  float maxVoltage_ = 4.2f;
  BatterySample lastSample_{};
  bool initialized_ = false;
};
