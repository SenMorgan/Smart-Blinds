# Smart Blinds Controller

Motorized Smart Roller Blinds Controller with MQTT and WEB configuration portal. <br>
The project was created on 07.08.2019 in Arduino IDE and rebuild in PlatformIO 01.09.2021

<br>


[![Build with PlatformIO](https://img.shields.io/badge/Build%20with-PlatformIO-orange)](https://platformio.org/)

[![ESP8266](https://img.shields.io/badge/ESP-8266-000000.svg?longCache=true&style=flat&colorA=AA101F)](https://www.espressif.com/en/products/socs/esp8266)

[![ESP32](https://img.shields.io/badge/ESP-32-000000.svg?longCache=true&style=flat&colorA=AA101F)](https://www.espressif.com/en/products/socs/esp32)

[![License: MIT](https://img.shields.io/badge/License-MIT-brightgreen.svg)](https://opensource.org/licenses/MIT)

<br>

![](Smart-blinds.gif)

<br>

## Wiring Schematic

![](Smart-Blinds-Breadboard-Scheme.png)

<br>

## Getting Started 

- Upload latest release to your ESPx module.
- When your ESP starts up, it sets it up in Station mode and tries to connect to a previously saved Access Point.
- If this is unsuccessful (or no previous network saved) it moves the ESP into Access Point mode and spins up a DNS and WebServer. Reading buttons and stepper control are not enabled at that point.
- Using any WiFi-enabled device with a browser (computer, phone, tablet) connect to the newly created Access Point with default name **Smart_Blinds** and no password.
- Because of the Captive Portal and the DNS server you will either get a 'Join to network' type of popup or get any domain you try to access redirected to the configuration portal. If not, type *192.168.4.1* in your browser.
- Choose one of the access points scanned and enter the password.
- Set up your MQTT, OTA and stepper motor setting.
- Click *Save*.
- ESP now will try to connect. If successful, it relinquishes control back to your app. If not, please reset ESP and reconnect to AP to reconfigure the device.
- Build-in LED will flash 5 times when it will be ready.
- When the ESP has connected to WiFi and MQTT, you can start sending commands by MQTT.

<br>

Remember that you have only **180 seconds** by default to configure your ESP. After timeout, AP will be disabled and ESP will be able to read buttons and control the stepper.
If you want to change some settings after a successful connection, then you have two ways:
- Switch off your Access Point and reset ESP - when ESP starts up, it sets it up in Station mode.
- Erase all settings by pressing *Reset* button 3 times - build-in LED will start blinking many times and AP will be activated.

<br>

## MQTT:
 - MQTT and all other settings can be found in `lib/defs/def.h`. The base topic (default `/blinds/`) can be changed in the configuration portal.
 - Position, availability, uptime and Wi-Fi signal are reported every `PUBLISH_STEP_LONG` (default **30**) seconds. While moving, position is also published on every 1% change (at most every `PUBLISH_POSITION_MIN_INTERVAL`, default **0.25** s).

| Topic | Direction | Payload | Retained |
|---|---|---|---|
| `/blinds/set` | to device | `OPEN`, `CLOSE`, `STOP`, `CORRECT_UP`, `CORRECT_DOWN` | no |
| `/blinds/set_position` | to device | `0`..`100` | no |
| `/blinds/correct_step/set` | to device | correction step in motor steps (`100`..`10000`) | no |
| `/blinds/position` | from device | `0`..`100` (100 = open) | yes |
| `/blinds/state` | from device | `opening`, `closing`, `open`, `closed`, `stopped` | yes |
| `/blinds/correct_step` | from device | current correction step | yes |
| `/blinds/availability` | from device | `online` / `offline` (LWT) | yes |
| `/blinds/uptime` | from device | seconds since boot | no |
| `/blinds/rssi` | from device | Wi-Fi signal in dBm | no |

`CORRECT_UP` / `CORRECT_DOWN` shift the zero point by the correction step (default `CORRECTION_OFFSET` = 1000 motor steps). The step is saved to EEPROM a few seconds after the last change.

<br>

## Home Assistant

The device announces itself via MQTT device-based discovery (`homeassistant/device/smart_blinds/config`), no YAML is needed.
It creates the device *Bedroom Blinds* with the cover (`cover.bedroom`, `unique_id: bedroom_cover`), *Correct Zero Up/Down* buttons,
a *Correct Zero Step* slider and *Uptime* / *Wi-Fi Signal* diagnostic sensors. Discovery is republished after every reconnect
and whenever Home Assistant publishes `online` to `homeassistant/status`.

If you still have a manual YAML cover with `unique_id: bedroom_cover`, remove it.

<br>

## Notes

All libraries are downloaded automatically by PlatformIO (see `lib_deps` in `platformio.ini`).

Use the `d1_mini` environment for the first flash over USB (`pio run -e d1_mini -t upload`) and `d1_mini-OTA` for updates over the air. Put the OTA password (set in the configuration portal) into `platformio_override.ini` under `[env:d1_mini-OTA]` as `--auth=<password>` in `upload_flags`; this file is ignored by git.

<br>

## Dependencies
WiFiManager library v2.0.17+ https://github.com/tzapu/WiFiManager

Stepper Motor library v1.61 https://github.com/waspinator/AccelStepper

MQTT library v2.8 https://github.com/knolleary/pubsubclient

<br>

## Copyright

Copyright (c) 2021 Sen Morgan. Licensed under the MIT license, see LICENSE.md