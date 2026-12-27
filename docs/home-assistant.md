# Home Assistant

Home Assistant 2026.12.2 or newer and an MQTT broker. No YAML: the device announces itself.

## Entities
| Entity | Topic | Values |
|---|---|---|
| `cover.smart_blinds` | `smart-blinds/cover/state`, `…/cover/position` | `opening`, `closing`, `stopped`, `None` (unknown); 0-100, 100 = open, no message while unknown |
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
| `smart-blinds/<number>/set` | see the ranges above; refused while the motor is on, and a travel length shorter than the present position |

Anything else is refused, and the present state is sent again. Never send commands retained.
