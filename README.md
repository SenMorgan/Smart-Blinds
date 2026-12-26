# Smart Blinds

Moves a roller blind with a stepper motor: two wall buttons, and a cover in Home Assistant over MQTT.
Started in 2019; version 2 is built on [HA-Device-Kit](https://github.com/SenMorgan/HA-Device-Kit).

![](Smart-blinds.gif)

Needs Home Assistant 2026.12.2 or newer and an MQTT broker. No YAML: the device announces itself.

## Hardware

Wemos D1 mini (ESP8266, 4 MB) and a stepper driver with STEP, DIR and ENABLE (A4988 in the drawing).

![](Smart-Blinds-Breadboard-Scheme.png)

| Signal | Pin | Level |
|---|---|---|
| STEP | D1, GPIO5 | rising edge = one step |
| DIR | D2, GPIO4 | HIGH = opening |
| ENABLE | D3, GPIO0 | LOW = motor on; the board pulls it up, so the motor is off during a reset |
| LED | D4, GPIO2 | LOW = on |
| Button up / down | D6, GPIO12 / D7, GPIO13 | HIGH = pressed; needs an external pull-down |

There is **no end stop and no position sensor**. The position is a count of motor steps from a point
that you confirm by eye.

## First flash

1. Copy `platformio_override.ini.example` to `platformio_override.ini` and fill it in. The file is
   ignored by git. An empty mandatory setting stops the build with its name.
2. Create the broker login `smart-blinds` (always equal to the slug).
3. **Disconnect the motor supply** before you plug in USB: the upload and some serial monitors pull GPIO0 LOW,
   which switches the motor driver on.
4. `pio run -e d1_mini -t upload` over USB, later `pio run -e d1_mini-OTA -t upload`.
5. On a new unit set *Travel length* (motor steps from closed to open) in Home Assistant **before the first
   `OPEN`**. The default is 104000 steps: a shorter blind would run past the top.

| Setting | Meaning |
|---|---|
| `ota_password`, `ota_host` | password of over-the-air updates; where to find the device |
| `WIFI_SSID`, `WIFI_PASSWORD` | the network |
| `WIFI_SSID_2`, `WIFI_PASSWORD_2` | optional second network |
| `MQTT_HOST`, `MQTT_PORT`, `MQTT_PASSWORD` | the broker; prefer an IP address to a name |
| `HAKIT_SLUG`, `HAKIT_DEVICE_ID`, `BLINDS_DEVICE_NAME` | a second unit needs its own three |
| `LEGACY_OID_COVER`, `LEGACY_OID_PREFIX` | entity ids of a unit that ran 1.x |
| `BLINDS_WIFI_STORED_FALLBACK` | `1` for the first update over 1.x only: the network stored by 1.x is the last candidate, so a typing error does not lock you out |

There is no access point and no web page. Everything else is set in Home Assistant.

## Reference: telling the device where "closed" is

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

## Behaviour

- **No movement starts by itself**: not after a power cut, a restart, a reconnect or a failed update.
  Retained commands are deleted at every connect, and for 3 s after it only `STOP` is obeyed.
- Wall buttons: a press of 0.1 s starts a movement; while the blind moves, a press of either button always
  stops it, also a short tap (from about 30 ms) and while the other one is held or stuck. Two buttons at
  once start nothing. To turn round, press once to stop and once more to go. If the *other* button is held for 0.1 s
  within 1 s of a start by a button, the blind turns round by itself; a shorter tap only stops it.
  A switch with two positions and no middle works too: a flip starts the blind, the next one stops it. A flip back
  within 1 s of the start turns the blind round. So if the switch already stands on the side you want, flip it away and
  back at once. The buttons and the switch work without WiFi and without the broker. A press while the
  device waits for a broker that does not answer is carried out up to 2 s later; an older one is dropped.
- A power cut at rest keeps the position. A reset or crash while the motor is on (a movement and
  the 2 s after it) makes it unknown: the motor may have slipped. A movement is never continued.
- If the program hangs during a movement, the motor starts to slow down after a quarter of a second and stops.
- The motor is held for 2 s after a movement, then switched off.
- Updates wait until the blind stands still and the motor is off.
- After three crashes in a row, each within a minute, the device starts in safe mode for 10 minutes: only
  WiFi and updates, the LED blinks fast, buttons and motor are off.

## Entities

| Entity | Topic | Values |
|---|---|---|
| `cover.smart_blinds_cover` | `smart-blinds/cover/state`, `…/cover/position` | `opening`, `closing`, `stopped`, `None` (unknown); 0-100, 100 = open, no message while unknown |
| `number.…_correct_step` | `smart-blinds/correct_step/state` | 100-10000 steps |
| `number.…_max_position` (Travel length) | `smart-blinds/max_position/state` | 1000-10000000 steps |
| `number.…_max_speed` | `smart-blinds/max_speed/state` | 100-5000 steps/s |
| `number.…_acceleration` | `smart-blinds/acceleration/state` | 100-20000 steps/s² |
| `button.…_correct_up`, `…_correct_down`, `…_set_closed` | none | |
| `binary_sensor.…_reference_needed` | `smart-blinds/state` | `ON`, `OFF` |
| `sensor.…_stop_reason` | `smart-blinds/state` | `none`, `target`, `command`, `button`, `loop_stall`, `restart` |
| `sensor.…_storage_status` | `smart-blinds/state` | `ok`, `migrated`, `defaults`, `error` |
| `sensor.…_restart_reason`, `…_uptime`, `…_rssi` | `smart-blinds/state` | `rssi` is disabled by default; it is in every state message but never causes one |

`smart-blinds/state` is one JSON document, not retained, sent on a change and every 5 minutes. The
other topics are retained. `smart-blinds/availability` is `online` or `offline`.

| Command topic | Payload |
|---|---|
| `smart-blinds/cover/set` | `OPEN`, `CLOSE`, `STOP` |
| `smart-blinds/cover/position/set` | 0-100 |
| `smart-blinds/correct_up/set`, `…/correct_down/set`, `…/set_closed/set` | `PRESS` |
| `smart-blinds/<number>/set` | see the ranges above; refused while the motor is on |

Anything else is refused, and the present state is sent again. Never send commands retained.

## If something goes wrong

- **Unreachable:** disconnect the motor supply, connect USB, `pio run -e d1_mini -t upload`. Settings and position survive.
- **`storage_status` is `defaults`:** enter the four numbers again, then do the reference.
- **`storage_status` is `error`:** the flash could not be written. The device refuses to move, since a
  power cut would leave a wrong position; look at the serial log (115200 baud).
- Serial log: `pio device monitor`, with the motor supply disconnected.

## Hardware checklist after a new firmware

1. *Correct zero up* moves the blind up by about 1 %, *down* moves it down.
2. Open and close five times: smooth, and the closed position has not crept.
3. `STOP` from Home Assistant and from either wall button; a further press starts again.
4. `250` and `abc` on the position topic, `open` on the command topic: nothing moves.
5. A retained `OPEN`, then a broker restart: nothing moves, the retained message is gone.
6. Power cut during a movement: `unknown`, `OPEN` does nothing, the reference procedure repairs it.
7. Power cut at rest: position and numbers unchanged.
8. Reset button during a movement: the motor lets go, the cover is `unknown`, the reference repairs it.
9. Broker off for 10 minutes, then WiFi off for 5: the wall buttons work, clean recovery.
10. Many messages to `smart-blinds/x/set` during a movement: the sound stays even. The serial log shows the
    longest pause of the program while moving.
11. Restart Home Assistant: all entities come back.
12. Update with the same version; with a wrong password (refused, nothing moves); started during a
    movement (waits or times out).
13. 24 hours: no unexplained reconnects.

## Development

    pio test -e native                    # logic and whole-device scenarios, needs gcc
    pio run -e d1_mini

`lib/` holds everything that decides, without Arduino code; `src/` is the hardware. See `CLAUDE.md`.

## License

Copyright (c) 2021 Sen Morgan. MIT, see `LICENSE.md`.
