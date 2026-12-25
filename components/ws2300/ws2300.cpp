// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 Mark <84032305+it-koncept@users.noreply.github.com>
//
// Part of https://github.com/it-koncept/ws2300-esphome

#include "ws2300.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

#include <array>

namespace esphome::ws2300 {

static const char *const TAG = "ws2300";
static const uint8_t MAX_BUFFER_SIZE = 48;
/// WS2300-15 transmits at 800 Bd NRZ -> 1250 us per bit (verified on scope,
/// see forum.abacom-online.de thread 3968). TX20/TX23 use ~1200 us.
static const uint16_t WS2300_BIT_TIME = 1250;
static const uint16_t TX20_BIT_TIME = 1200;
/// The sensor idles HIGH for >1 s between frames; a frame itself is <= 52 ms.
/// If the line has been quiet this long, the captured frame is complete.
static const uint32_t FRAME_IDLE_TIMEOUT = 100000;
/// A single segment longer than this can only be inter-frame idle -> close capture.
static const uint32_t MAX_FRAME_TIME = 60000;
static const char *const DIRECTIONS[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                         "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};

void Ws2300Component::setup() {
  this->pin_->setup();

  this->store_.buffer = new uint16_t[MAX_BUFFER_SIZE];
  this->store_.pin = this->pin_->to_isr();
  this->store_.reset();

  this->pin_->attach_interrupt(Ws2300Store::gpio_intr, &this->store_, gpio::INTERRUPT_ANY_EDGE);
}

void Ws2300Component::dump_config() {
  ESP_LOGCONFIG(TAG, "WS2300-15 wind sensor:");
  LOG_SENSOR("  ", "Wind speed:", this->wind_speed_sensor_);
  LOG_SENSOR("  ", "Wind direction degrees:", this->wind_direction_degrees_sensor_);
  LOG_PIN("  Pin: ", this->pin_);
  ESP_LOGCONFIG(TAG, "  Protocol: %s",
                this->store_.protocol == PROTOCOL_TX20 ? "tx20 (41-bit frame)" : "ws2300 (25-bit frame)");
  ESP_LOGCONFIG(TAG, "  Invert signal: %s", this->store_.inverted ? "true" : "false");
}

void Ws2300Component::loop() {
  if (this->store_.available) {
    this->decode_and_publish_();
    this->store_.reset();
    return;
  }
  // The WS2300-15 idles HIGH for more than a second after each frame, so no
  // further edge will arrive to close the capture. Decode once the line has
  // been quiet for a while instead of waiting for the next frame (~2 s late).
  if (this->store_.start_time != 0 && this->store_.buffer_index >= 5) {
    if (micros() - this->store_.last_edge > FRAME_IDLE_TIMEOUT) {
      this->store_.available = true;
    }
  }
}

void Ws2300Component::decode_and_publish_() {
  const bool is_tx20 = this->store_.protocol == PROTOCOL_TX20;
  const uint16_t bit_time = is_tx20 ? TX20_BIT_TIME : WS2300_BIT_TIME;

  // Reconstruct the bit stream from the recorded segment durations.
  std::array<bool, MAX_BUFFER_SIZE> bits{};
  size_t bit_pos = 0;
  // First segment after the sync edge is LOW in WS2300 mode (start bit),
  // HIGH in TX20 mode (same convention as ESPHome's tx20 component).
  bool current_bit = is_tx20;
  const int max_index =
      std::min(static_cast<int>(this->store_.buffer_index), static_cast<int>(MAX_BUFFER_SIZE - 1));

  for (int i = 1; i <= max_index; i++) {
    const uint32_t seg = this->store_.buffer[i];
    const uint8_t repeat = static_cast<uint8_t>((seg + bit_time / 2) / bit_time);  // round to nearest bit
    for (uint8_t j = 0; j < repeat && bit_pos < MAX_BUFFER_SIZE; j++) {
      bits[bit_pos++] = current_bit;
    }
    current_bit = !current_bit;
  }

#if ESPHOME_LOG_LEVEL >= ESPHOME_LOG_LEVEL_VERBOSE
  char bits_buf[MAX_BUFFER_SIZE + 1];
  for (size_t i = 0; i < MAX_BUFFER_SIZE; i++) {
    bits_buf[i] = bits[i] ? '1' : '0';
  }
  bits_buf[MAX_BUFFER_SIZE] = '\0';
  ESP_LOGV(TAG, "Bits (%u): %s", static_cast<unsigned>(bit_pos), bits_buf);
  char seg_buf[288];
  size_t seg_pos = 0;
  for (int i = 1; i <= max_index; i++) {
    seg_pos = buf_append_printf(seg_buf, sizeof(seg_buf), seg_pos, "%u ", static_cast<unsigned>(this->store_.buffer[i]));
  }
  ESP_LOGVV(TAG, "Segments (us): %s", seg_buf);
#endif

  if (is_tx20) {
    this->decode_tx20_(bits.data(), bit_pos);
    return;
  }

  // --- WS2300-15 native frame (25 bits, community reverse-engineered) ---
  // start(0) | header 1010 | direction 4 bit LSB-first (0=N .. 15=NNW)
  //          | speed 9 bit LSB-first (0.1 m/s per count) | padding 000 | checksum 4 bit
  // Sources: forum.abacom-online.de t=3968 (scope verified) and Vincenzo Maida's
  // 30-sample capture analysis. The checksum algorithm could not be confirmed
  // by any source, so it is logged but NOT used for validation.
  if (bit_pos < 25) {
    ESP_LOGD(TAG, "Frame too short (%u bits)", static_cast<unsigned>(bit_pos));
    return;
  }
  // Expected header after the start bit: 1,0,1,0
  if (!bits[1] || bits[2] || !bits[3] || bits[4]) {
    ESP_LOGW(TAG, "Header mismatch (expected 1010) - check wiring or try protocol: tx20");
    return;
  }

  uint8_t dir = 0;
  for (uint8_t i = 0; i < 4; i++) {
    if (bits[5 + i])
      dir |= (1 << i);  // LSB first on the wire
  }
  uint16_t speed = 0;
  for (uint8_t i = 0; i < 9; i++) {
    if (bits[9 + i])
      speed |= (1 << i);  // LSB first, 9 significant bits (0..511 = 0..51.1 m/s)
  }
  uint8_t checksum = 0;
  for (uint8_t i = 0; i < 4; i++) {
    if (bits[21 + i])
      checksum |= (1 << i);
  }

  this->wind_cardinal_direction_ = DIRECTIONS[dir];
  const float kmh = speed * 0.36f;   // 0.1 m/s -> km/h
  const float degrees = dir * 22.5f;

  // TX20-style checksum guess (dir + speed nibbles) - logged for debugging only.
  const uint8_t chk_guess =
      static_cast<uint8_t>((dir + (speed & 0xF) + ((speed >> 4) & 0xF) + ((speed >> 8) & 0xF)) & 0xF);
  ESP_LOGD(TAG, "Wind: %.1f km/h, %s (%.1f deg), raw=%u chk=%u (tx20-guess=%u%s)", kmh,
           this->wind_cardinal_direction_.c_str(), degrees, static_cast<unsigned>(speed),
           static_cast<unsigned>(checksum), static_cast<unsigned>(chk_guess),
           checksum == chk_guess ? " MATCH" : "");

  if (this->wind_speed_sensor_ != nullptr)
    this->wind_speed_sensor_->publish_state(kmh);
  if (this->wind_direction_degrees_sensor_ != nullptr)
    this->wind_direction_degrees_sensor_->publish_state(degrees);
}

void Ws2300Component::decode_tx20_(const bool *bits, size_t bit_pos) {
  // 41-bit TX20-style frame, identical field extraction to ESPHome's tx20
  // component. Missing trailing bits are padded HIGH (idle level).
  uint8_t sa = 0;
  uint8_t sb = 0;
  uint8_t sd = 0;
  uint8_t se = 0;
  uint16_t sc = 0;
  uint16_t sf = 0;
  uint8_t bit_count = 0;

  for (int i = 41; i > 0; i--) {
    const uint8_t bit = (bit_count < bit_pos) ? static_cast<uint8_t>(bits[bit_count]) : 1;
    bit_count++;
    if (i > 41 - 5) {
      // start, inverted
      sa = (sa << 1) | (bit ^ 1);
    } else if (i > 41 - 5 - 4) {
      // wind dir, inverted
      sb = sb >> 1 | ((bit ^ 1) << 3);
    } else if (i > 41 - 5 - 4 - 12) {
      // windspeed, inverted
      sc = sc >> 1 | ((bit ^ 1) << 11);
    } else if (i > 41 - 5 - 4 - 12 - 4) {
      // checksum, inverted
      sd = sd >> 1 | ((bit ^ 1) << 3);
    } else if (i > 41 - 5 - 4 - 12 - 4 - 4) {
      // wind dir
      se = se >> 1 | (bit << 3);
    } else {
      // windspeed
      sf = sf >> 1 | (bit << 11);
    }
  }

  const uint8_t chk = static_cast<uint8_t>((sb + (sc & 0xF) + ((sc >> 4) & 0xF) + ((sc >> 8) & 0xF)) & 0xF);

  // Tasmota's WS2300-15 rule: checksum + speed range only (no start-byte or
  // inverted-mirror checks - those fail on this sensor per Tasmota PR history).
  if (chk == sd && sc < 511) {
    const uint8_t dir = sb;
    this->wind_cardinal_direction_ = DIRECTIONS[dir];
    const float kmh = sc * 0.36f;
    ESP_LOGD(TAG, "Wind (tx20 mode): %.1f km/h, %s (%.1f deg), raw=%u [sa=%u se=%u sf=%u]", kmh,
             this->wind_cardinal_direction_.c_str(), dir * 22.5f, static_cast<unsigned>(sc),
             static_cast<unsigned>(sa), static_cast<unsigned>(se), static_cast<unsigned>(sf));
    if (this->wind_speed_sensor_ != nullptr)
      this->wind_speed_sensor_->publish_state(kmh);
    if (this->wind_direction_degrees_sensor_ != nullptr)
      this->wind_direction_degrees_sensor_->publish_state(dir * 22.5f);
  } else {
    ESP_LOGW(TAG, "TX20-mode: invalid frame (chk=%u vs %u, sc=%u, sa=%u) - check wiring or try protocol: ws2300",
             static_cast<unsigned>(chk), static_cast<unsigned>(sd), static_cast<unsigned>(sc),
             static_cast<unsigned>(sa));
  }
}

void IRAM_ATTR Ws2300Store::gpio_intr(Ws2300Store *arg) {
  bool state = arg->pin.digital_read();
  if (arg->inverted) {
    state = !state;
  }
  arg->pin_state = state;
  const uint32_t now = micros();
  arg->last_edge = now;

  if (!arg->start_time) {
    // WS2300-15 frames begin with a LOW start bit after the HIGH idle.
    // TX20-style capture begins on the first HIGH edge (as ESPHome's tx20).
    const bool want_high = (arg->protocol == PROTOCOL_TX20);
    if (state != want_high) {
      return;
    }
    arg->buffer[0] = 1;  // marker, not a duration
    arg->start_time = now;
    arg->buffer_index = 1;
    return;
  }

  const uint32_t delay = now - arg->start_time;
  const uint8_t index = arg->buffer_index;

  if (arg->protocol == PROTOCOL_TX20) {
    // Validate the TX20 start sequence (same windows as ESPHome's tx20 component).
    // First delay ~2400 us (2 bits), second ~1200 us (1 bit), third ~2400 us.
    if (index == 1 && (delay > 3000 || delay < 2400)) {
      arg->reset();
      return;
    }
    if (index == 2 && (delay > 1500 || delay < 1200)) {
      arg->reset();
      return;
    }
    if (index == 3 && (delay > 3000 || delay < 2400)) {
      arg->reset();
      return;
    }
  } else {
    // WS2300 mode: the first segment must be the ~1250 us start bit.
    // Rejects short glitches so a real frame stays bit-aligned.
    if (index == 1 && (delay < 600 || delay > 2500)) {
      arg->reset();
      return;
    }
  }

  if (arg->available || (arg->spent_time + delay > MAX_FRAME_TIME)) {
    // A segment longer than a whole frame can only be the inter-frame idle:
    // flag the captured frame as ready and drop this (huge) segment.
    arg->available = true;
    return;
  }
  if (index < MAX_BUFFER_SIZE) {
    arg->buffer[index] = delay;
  }
  arg->spent_time += delay;
  arg->start_time = now;
  arg->buffer_index = index + 1;
}

void IRAM_ATTR Ws2300Store::reset() {
  available = false;
  buffer_index = 0;
  spent_time = 0;
  // rearm it!
  start_time = 0;
}

}  // namespace esphome::ws2300