# Changelog

Format: [Keep a Changelog](https://keepachangelog.com/). Versions: semantic; a change of the Home
Assistant contract is a new major version.

## [2.0.0] - unreleased

### Added
- Entities: *Reference needed*, *Last stop reason*, *Storage status*, *Restart reason*, the button *Set
  closed position*, and the numbers *Travel length*, *Maximum speed* and *Acceleration*.
- Safe mode after three crashes in a row, panics included. Optional second WiFi network.
- Host tests of the whole device, Home Assistant contract tests, CI.

### Changed
- While the blind moves, a press of either wall button always stops it, also a short tap or with the other one
  held. In 1.x a second press within a second kept it going or turned it round.
- Built on `ha-device-kit` 1.0.0 and PubSubClient3 3.3.2. AccelStepper and WiFiManager are gone.
- A timer interrupt makes the steps, so the network cannot disturb the motor.
- The start no longer waits for WiFi and no longer powers the motor ("beep").
- Settings and position live in checksummed double flash slots; a movement costs two sector writes.

### Fixed
- After a power cut during a movement the next completed movement made a wrong position "known".
- A retained command moved the blind after every reconnect.
- A slow network could stall the motor. A hanging program let it run on.
- The access point with a public default password accepted firmware.
- Position commands outside 0-100 were limited instead of refused.

### Contract / migration
- Topics: `blinds/…` becomes `smart-blinds/…`. Delete the old retained topics `blinds/availability`,
  `blinds/position`, `blinds/state` and `blinds/correct_step`, and the same under `/blinds/`.
- `CORRECT_UP` and `CORRECT_DOWN` are buttons with their own topics.
- The cover state is `opening`, `closing`, `stopped` or `None`; `open` and `closed` are gone, Home Assistant
  derives them from the position.
- The `unique_id` of the cover changes to `smart_blinds_cover`. Remove the old device before the first
  start of 2.0.0. `LEGACY_OID_COVER` and `LEGACY_OID_PREFIX` keep the entity ids.
- *Uptime* is the time of the last start and gets a new entity id. *RSSI* is disabled by default and
  never causes a message.
- No access point, no web page and no reset by pressing Reset three times: WiFi, broker and
  passwords are build settings.
- Speed, acceleration, travel and correction step are taken over from 1.x at the first start. The position is
  not: the cover is `unknown` until *Set closed position* is pressed once with the blind closed.
- The 1.x data is not changed, so 1.2.0 finds its settings again; its position is as old as the update.

## [1.2.0]
Hardened motion, access point and updates. The base of 2.0.0 and its rollback firmware.
