# Technoline WS-2300-15 → ESPHome

ESPHome component for the **Technoline WS-2300-15** — a combined
**wind speed and wind direction sensor** (anemometer + wind vane) from the
WS-2300 weather station series. The sensor transmits its data on a single
data line as 800 Bd NRZ (1250 µs/bit) — not UART, but fixed bit timing, so
it can be decoded with a GPIO interrupt on ESP32/ESP8266.

ESPHome has **no built-in support** (open feature request
[esphome#2314](https://github.com/esphome/feature-requests/issues/2314));
Tasmota has experimental support. Hence this is an external component.

## Honest protocol note

The protocol is **community-reverse-engineered** without official
documentation, and the sources disagree about the frame format:

| source | interpretation |
|---|---|
| ABACOM forum thread 3968 (ExpertProfi, oscilloscope) + Vincenzo Maida's analysis | 25-bit frame: start(0) + header `1010` + direction 4 bit LSB-first + speed 9 bit LSB-first (0.1 m/s) + checksum 4 bit. Checksum algorithm **unknown** |
| Tasmota (`USE_WS2300_WIND_SENSOR`) | Same 41-bit TX20 frame as La Crosse, but only checksum + speed<511 are validated |

The component supports **both** (`protocol: ws2300` is the default,
`protocol: tx20` the alternative) and logs raw bits so the format can be
confirmed against real hardware. The component is **compile-verified** on
ESP32 and ESP8266 (ESPHome 2026.5.2), but **not tested against a real
sensor** — if the values look wrong, see the troubleshooting section below.

## Wiring

Four wires (pin order/colors per the Tasmota documentation; your cable may
use different colors — identify them with a multimeter):

| Pin | Color | Function | To ESP |
|---|---|---|---|
| 1 | brown/black | Data (TxD) | GPIO (e.g. GPIO14) + **10k pull-up to 3.3V** (internal pull-up also works) |
| 2 | red | +3.3V | 3.3V |
| 3 | green | DTR | **GND** (transmit trigger) |
| 4 | yellow | GND | GND |

**Important:**

- Power the sensor from the ESP's **3.3V only**. (5V is mentioned as an
  alternative, but don't pass it through: a 5V signal can damage
  ESP32/ESP8266 GPIOs.)
- The data line idles HIGH at ~3.3V (pull-up). With a multimeter: the line
  that is neither GND nor 3.3V and sits high while idle is the data line.
- Green DTR → GND per Tasmota. If you get no data, also try disconnecting
  it (the sensor may transmit autonomously).
- The impeller must spin freely, and the wind vane must rotate freely.

## Installation

1. Copy the ws2300 folder (or at least `components/`) into your ESPHome
   config directory.
2. In your own YAML (or start from `ws2300-example.yaml`):

```yaml
esphome:
  # ...
external_components:
  - source:
      type: local
      path: components        # folder with the ws2300 component, relative to the YAML file
    components: [ws2300]

sensor:
  - platform: ws2300
    id: ws2300_sensor
    pin:
      number: GPIO14          # the data line
      mode: INPUT_PULLUP      # or use an external 10k to 3.3V
    # protocol: ws2300        # default; try "tx20" if the native one doesn't work
    # invert_signal: false    # true if the signal is inverted externally
    wind_speed:
      name: "Wind speed"      # km/h
    wind_direction_degrees:
      name: "Wind direction"  # degrees, 0=N, 90=E, 180=S, 270=W
```

Optional text sensor with the cardinal direction (N, NNE, ...):

```yaml
text_sensor:
  - platform: template
    name: "Wind direction (text)"
    update_interval: 5s
    lambda: |-
      return id(ws2300_sensor).get_wind_cardinal_direction();
```

## Compile & flash

```bash
esphome compile ws2300-example.yaml   # ESP32 (see comments in the file for the ESP8266 variant)
esphome upload  ws2300-example.yaml   # via serial
esphome logs    ws2300-example.yaml   # live logs
```

## Troubleshooting

1. **No data at all:** check the wiring (especially common GND + pull-up),
   that green DTR is connected to GND — and also try without DTR.
2. **`Header mismatch (expected 1010)` every ~2 seconds:** the sensor is not
   sending the native ws2300 frame → switch to `protocol: tx20`.
3. **`TX20-mode: invalid frame`:** switch back to `protocol: ws2300`
   (default).
4. **Values look wrong** (speed reversed, direction incorrect): enable
   `logger: level: VERBOSE` and run `esphome logs` — the log shows the raw
   bits per frame. With the bits, the frame format can be corrected
   precisely.
5. **The signal is inverted** (transistor stage between sensor and ESP):
   `invert_signal: true`.

Expected behavior: a new measurement every ~1–2 s. Blow on the impeller →
the speed rises; rotate the wind vane → the direction changes in 22.5°
steps. The direction indicates **where the wind comes from** (like a
weathervane).

## Files

```
ws2300-esphome/
├── README.md                       # this file
├── ws2300-example.yaml             # ready-to-use example (ESP32)
├── ws2300-example-esp8266.yaml     # ESP8266 variant (Wemos D1 mini)
└── components/
    └── ws2300/
        ├── __init__.py
        ├── sensor.py               # ESPHome config schema
        ├── ws2300.h
        └── ws2300.cpp              # ISR + decoding (ws2300 and tx20 modes)
```

## License

**GPL-3.0-or-later** — see [LICENSE](LICENSE).

Reason: the decoding logic in `decode_tx20_()` is derived from ESPHome's
[tx20 component](https://esphome.io/components/sensor/tx20/), which is
licensed GPL-3.0 — therefore the GPL applies to this component as well.

Copyright (c) 2026 Mark <84032305+it-koncept@users.noreply.github.com>

Source code: <https://github.com/it-koncept/ws2300-esphome>

## Sources

- [ABACOM forum: Windsensor WS2300-15](https://forum.abacom-online.de/phpBB3/viewtopic.php?t=3968) — ExpertProfi's oscilloscope reverse engineering + Arduino code
- [Vincenzo Maida's 30-sample frame analysis](http://www.sdpro.eu/jm/images/allegati/WS2300-15.pdf) (ITI Majorana, 2018)
- [Tasmota TX2x documentation](https://tasmota.github.io/docs/TX2x/) + `xsns_35_tx20.ino` (`USE_WS2300_WIND_SENSOR`)
- [ESPHome tx20 component](https://esphome.io/components/sensor/tx20/) (structural reference)
- [ESPHome feature request #2314](https://github.com/esphome/feature-requests/issues/2314) (open)