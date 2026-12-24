# Smart Blinds: notes for agents

## Device
Wemos D1 mini (ESP8266, 4 MB, `eagle.flash.4m1m.ld`, DOUT), a stepper motor with a STEP/DIR driver that
moves a roller blind, a two-position wall switch on two inputs, MQTT cover in Home Assistant. Class M: mains powered.
No end stop, no position sensor. Pins: `lib/defs/def.h` and `docs/hardware.md`. Firmware 2.0.0 on `HA-Device-Kit` v1.0.0.

## Layout
`lib/` holds all decisions (header-only, no Arduino, host-tested): `blinds/` (step_planner, motion,
position_store, settings, buttons, commands, guarded_socket, boot_guard, units), `app/` (everything
together), `ha_discovery/`, `defs/`. `src/` is glue: `main.cpp`, `stepper_hal.*` (timer1, GPIO).

## Commands
    pio test -e native
    pio run -e d1_mini
    python -m unittest scripts/test_migrate_override.py
    HAKIT_UPDATE_GOLDEN=1 pio test -e native -f test_discovery
    docker run --rm -v "${PWD}:/work" -w /work hakit-contract:1.0.0 python -m hakit_contract.lint contract
    docker run --rm -v "${PWD}:/work" -w /work hakit-contract:1.0.0 pytest contract -q
    python ../HA-Device-Kit/tools/check_secrets.py .
If `pio` is not on PATH: `~/.platformio/penv/Scripts/pio.exe`. Build the image with
`docker build -t hakit-contract:1.0.0 ../HA-Device-Kit/contract` (`--build-arg HA_VERSION=2026.12.2` for the
minimum version). To try an unpublished kit, end the ignored override file with
`[kit] lib = symlink://../HA-Device-Kit`, and remove it afterwards.

## Forbidden
- Never open, print or quote `platformio_override.ini`, `.rollback/` or `.vscode/`. Never use
  `pio run -v`, `-t envdump` or espota debug output: they print credentials.
- No personal values (room, address, network name) in tracked files.
- `HA-Device-Kit` is not patched from here.

## Invariants
- No movement starts by itself. `Motion::begin()` starts nothing; retained commands are deleted at every
  connect and all commands except `STOP` are ignored for 3 s after it.
- Unknown stays unknown: only `Motion::setClosed()` makes the position known.
- *Set closed position* is obeyed at any position at rest; the device cannot check it. Use it only on a blind
  that is really closed, else the next `OPEN` runs past the top. Never in an automation, script or test by an agent.
- A stop takes speed / acceleration seconds (1.1 s at the defaults): keep the acceleration at or above
  half the speed, so that no stop takes more than 2 s.
- The flash says "in motion" before the driver goes on. If that write fails, nothing moves.
- A reset while the motor is on makes the position unknown.
- While the blind moves, every press of a wall button stops it and starts nothing: one HIGH of 15 ms
  (`kMinStopMs`, timed by the interrupt). A start needs two samples 50 ms apart. Never relax the start.
- A wall switch with two positions and no middle keeps one line HIGH. The one exception to the rule above is for
  it: the other button, held 0.1 s, turns the blind round if a button started it at most 1 s before (`Motion::turn()`,
  `Buttons::turnRound()`). It stops first. The same button never does, nor after a command from Home Assistant or a hang of `loop()`.
- `GuardedSocket` never calls `Base::read()`: WiFiClient calls back through the vtable (endless recursion).
- While the motor is on (`!app.idle()`): no flash write, connect, OTA `handle()`, `WiFi.begin()` or serial
  output; publish only with `publishIfIdle`; the socket is a `GuardedSocket` with `setMoving(true)`.
- `onStepTimer` and all it calls are in IRAM or ROM, with 32-bit integers only (float helpers are in
  flash). After a change: `xtensa-lx106-elf-objdump -dC firmware.elf`, no call to `402xxxxx`.
- The driver is off before every restart. `custom_crash_callback` in `src/main.cpp` does it for a panic and sets
  the kit's crash mark; `nm firmware.elf` must show it as `T`, not `W`. Do not add `HAKIT_CRASH_MARK_CALLBACK()`.
- RTC blocks: 32-36 crash counter, 37-43 position (magic `0x534F5042`), 44-45 step count written by the
  timer interrupt. Every range has a `static_assert(isProjectRtcRange(...))` in `position_store.h`.
- Flash: the first four sectors of the filesystem area, settings (magic `0x54455342`) and position, two
  slots each. Never add a filesystem or change the linker script. The EEPROM sector is the 1.x data: only read.
  Its CRC is in the position record; a change means that 1.x ran in between, so the position is unknown.
- State keys, `unique_id`s and `def_ent_id`s are frozen; `contract/` pins them.
- RSSI and uptime are in every state document and never cause a publish.
- Home Assistant accepts `None` on the cover state topic only. Unknown position = empty retained message.

## Flash wear
A move: 2 sector writes, one in each slot of the position. Settings: 1 write 5 s after the last change. A
boot: 0, the first one after 1.x 2 (`flash_budget`).

## Constants
`kTrustLegacyPosition` false (settings.h), `kTrustAfterResetInMotion` false (position_store.h): the safe side.
`BLINDS_WIFI_STORED_FALLBACK` 0 (def.h); 1 only for a first flash over 1.x.

## Flash
An upload moves nothing by itself, but the motor moves a real blind: flash only while it is at rest. The computer's OTA
port is 41000. USB only with the motor supply disconnected: auto-reset and some monitors pull GPIO0 LOW, the driver goes on.

A unit that runs 1.x: `espota` succeeds against a device without a password whatever `--auth` says. Check first that its
mDNS record `_arduino._tcp` says `auth_upload=yes`. Close the blind fully, by eye and 0 %, wait 5 s, delete the old
discovery document, then flash. Nobody moves the blind before `storage_status` is `migrated`, the four numbers are as before
and the same image is accepted again over OTA. `reference_needed` `ON` is expected: with the blind closed, seen by eye, press
*Set closed position* once.

## Rollback
Works while the device answers OTA, in safe mode too. Delete the discovery document first (empty retained message),
or entities of 2.0.0 stay behind.

    python ../HA-Device-Kit/tools/flash_image.py -e d1_mini-OTA --ip <DEVICE_IP> --sha256 <HEX> <image>

1.x finds its settings, broker login and WiFi credentials as they were, and believes the position it had when 2.0.0 was
flashed. Close the blind with 2.0.0 first, confirm by eye, wait 5 s, flash. If 2.0.0 cannot move it: afterwards only
`CORRECT_UP`/`CORRECT_DOWN` until the blind is closed. Before that no `OPEN`, `CLOSE`, position or wall button: the blind would run past its end.

Safe mode (LED blinks fast) lasts 10 minutes, then the normal firmware is tried again; upload while it blinks. Back on 2.0.0
the position is unknown: do the reference.

## Test hook (bench board only)
`PLATFORMIO_BUILD_FLAGS=-DTEST_CRASH_AFTER_S=20`: a panic in `loop()`, safe mode after three. Unset it and rebuild.

## Measured
Image 350 288 B (flash use 346 136 B), static RAM 33 404 B of 81 920, discovery payload 4 152 B.
