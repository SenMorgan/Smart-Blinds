# Settings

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
