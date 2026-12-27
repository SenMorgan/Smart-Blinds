# Smart Blinds
[![ESP8266](https://img.shields.io/badge/ESP-8266-000000.svg?longCache=true&style=flat&colorA=AA101F)](https://www.espressif.com/en/products/socs/esp8266) [![Build with PlatformIO](https://img.shields.io/badge/Build%20with-PlatformIO-orange)](https://platformio.org/) [![License: MIT](https://img.shields.io/badge/License-MIT-brightgreen.svg)](https://opensource.org/licenses/MIT)

Moves a roller blind with a stepper motor: two wall buttons, and a cover in Home Assistant over MQTT. Based on Wemos D1 mini (ESP8266) and a stepper driver with STEP, DIR and ENABLE. Started in 2019; version 2 is built on [HA-Device-Kit](https://github.com/SenMorgan/HA-Device-Kit).

![The blind moving](docs/images/smart-blinds.gif)

## Features
- **Cover in Home Assistant** with open, close, stop and position.
- **Two wall buttons**, or a switch with two positions, that work without WiFi and without the broker.
- **No movement starts by itself**: not after a power cut, a restart, a reconnect or a failed update.
- **The position survives a power cut** at rest.
- **Safe mode**: after three crashes in a row only WiFi and updates run.

There is **no end stop and no position sensor**. The position is a count of motor steps from a point that you confirm by eye.

## Quick start
1. Install [PlatformIO](https://platformio.org/).
2. Copy `platformio_override.ini.example` to `platformio_override.ini` and fill it in. The file is git-ignored because it holds passwords. An empty mandatory setting stops the build with its name.
3. Create the broker login `smart-blinds` (always equal to the slug). Home Assistant must be 2026.12.2 or newer.
4. **Disconnect the motor supply** before you plug in USB: the upload and some serial monitors pull GPIO0 LOW, which switches the motor driver on.
5. Build and flash over USB: `pio run -e d1_mini -t upload`.
6. On a new unit set *Travel length* (motor steps from closed to open) in Home Assistant **before the first `OPEN`**. The default is 104000 steps: a shorter blind would run past the top.
7. Tell the device where "closed" is, see below. Until then the cover is `unknown` and does not obey open, close and position commands.

Later updates can go over the air: `pio run -e d1_mini-OTA -t upload`. The upload listens on TCP port 41000 of the computer; let the router and the firewall through to it.

All settings: [docs/settings.md](docs/settings.md).

### Reference: telling the device where "closed" is
Needed when *Reference needed* shows a problem and the cover is `unknown`: once after the first start (also after an
update from 1.x), after a power cut or a reset while the motor was on, or when stored data was damaged. Until then the cover does not obey
open, close and position commands.

1. Press *Correct zero down* or *Correct zero up* until the blind is exactly closed. Each press moves it
   by *Correct zero step* (default 1000 motor steps, about 1 % of the travel). The wall buttons do the same.
2. Press *Set closed position*. The cover becomes `closed`.

**Press *Set closed position* only when the blind is really closed.** The device cannot check it and obeys
at any position: on an open blind, the next `OPEN` runs past the top by as much as the blind was open, up
to the full travel. Keep this button out of automations and scripts, and off dashboards and voice control.

If the blind has only drifted a little, use step 1 alone: it moves the blind without changing the
reported position.

## Home Assistant
The device announces itself through MQTT discovery; no YAML is needed.

| Entity | Key | Meaning |
|---|---|---|
| Smart Blinds | `cover` | `cover.smart_blinds`; 0-100, 100 = open |
| Correct zero step | `correct_step` | 100-10000 steps |
| Travel length | `max_position` | 1000-10000000 steps |
| Maximum speed | `max_speed` | 100-5000 steps/s |
| Acceleration | `acceleration` | 100-20000 steps/s² |
| Correct zero up, down | `correct_up`, `correct_down` | move the blind without changing the position |
| Set closed position | `set_closed` | see the warning above |
| Reference needed | `reference_needed` | the position is unknown |
| Last stop reason, storage status, restart reason, uptime, WiFi signal | `stop_reason`, `storage_status`, `restart_reason`, `uptime`, `rssi` | diagnostics; `rssi` is disabled by default |

Topics, values and commands: [docs/home-assistant.md](docs/home-assistant.md).

## Documentation
| Page | What is in it |
|---|---|
| [Hardware](docs/hardware.md) | Wiring |
| [Settings](docs/settings.md) | Build-time settings |
| [Behaviour](docs/behaviour.md) | Wall buttons, power cuts, updates, safe mode |
| [Home Assistant](docs/home-assistant.md) | Entities, topics, commands |
| [Troubleshooting](docs/troubleshooting.md) | What to do when something goes wrong |
| [Development](docs/development.md) | Tests, hardware checklist |
| [Changelog](CHANGELOG.md) | What changed in each version |

## Dependencies
Installed by PlatformIO, pinned in `platformio.ini`: espressif8266 4.2.1, HA-Device-Kit 1.0.0, PubSubClient3 3.3.2, Unity 2.6.1 (tests).

## Copyright
Copyright (c) 2021 Sen Morgan. Licensed under the MIT license, see [LICENSE.md](LICENSE.md).
