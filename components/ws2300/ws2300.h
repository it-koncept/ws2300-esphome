// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 Mark <84032305+it-koncept@users.noreply.github.com>
//
// Part of https://github.com/it-koncept/ws2300-esphome

#pragma once

#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "esphome/components/sensor/sensor.h"

namespace esphome::ws2300 {

enum Ws2300Protocol : uint8_t {
  PROTOCOL_WS2300 = 0,  ///< 25-bit frame: start + header(1010) + direction + speed + checksum
  PROTOCOL_TX20 = 1,    ///< 41-bit La Crosse TX20-style frame (Tasmota's WS2300-15 mode)
};

/// Raw edge-capture state, kept free of vtables so the ISR stays tiny.
struct Ws2300Store {
  volatile uint16_t *buffer;
  volatile uint32_t start_time;
  volatile uint32_t last_edge;
  volatile uint8_t buffer_index;
  volatile uint32_t spent_time;
  volatile bool available;
  volatile bool pin_state;
  volatile uint8_t protocol;
  volatile bool inverted;
  ISRInternalGPIOPin pin;

  void reset();
  static void gpio_intr(Ws2300Store *arg);
};

/// ESPHome component for the Technoline WS-2300-15 wind sensor
/// (wind speed + wind direction, 800 Bd NRZ on a single data line).
class Ws2300Component : public Component {
 public:
  /// Textual representation of the last wind direction ('N', 'SSE', ..).
  std::string get_wind_cardinal_direction() const { return this->wind_cardinal_direction_; }

  void set_pin(InternalGPIOPin *pin) { this->pin_ = pin; }
  void set_wind_speed_sensor(sensor::Sensor *wind_speed_sensor) { this->wind_speed_sensor_ = wind_speed_sensor; }
  void set_wind_direction_degrees_sensor(sensor::Sensor *wind_direction_degrees_sensor) {
    this->wind_direction_degrees_sensor_ = wind_direction_degrees_sensor;
  }
  void set_tx20_mode(bool tx20) { this->store_.protocol = tx20 ? PROTOCOL_TX20 : PROTOCOL_WS2300; }
  void set_invert_signal(bool inverted) { this->store_.inverted = inverted; }

  void setup() override;
  void loop() override;
  void dump_config() override;

 protected:
  void decode_and_publish_();
  void decode_tx20_(const bool *bits, size_t bit_pos);

  std::string wind_cardinal_direction_;
  InternalGPIOPin *pin_;
  sensor::Sensor *wind_speed_sensor_{nullptr};
  sensor::Sensor *wind_direction_degrees_sensor_{nullptr};
  Ws2300Store store_;
};

}  // namespace esphome::ws2300