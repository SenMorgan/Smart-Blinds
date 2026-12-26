#pragma once

// Entity ids of a unit that ran firmware 1.x. They can hold a room name, so they are settings in
// platformio_override.ini; without them the ids follow the device id. Keep the settings for good:
// Home Assistant applies the default entity id again whenever a removed device is announced anew.
// "uptime" is not here on purpose: it changed its meaning and starts a new history.

#ifdef LEGACY_OID_COVER
#define HA_OID_cover        , LEGACY_OID_COVER
#else
#define HA_OID_cover        , HAKIT_DEVICE_ID   // the main entity carries the name of the device: cover.smart_blinds
#endif
#ifdef LEGACY_OID_PREFIX
#define HA_OID_correct_up   , LEGACY_OID_PREFIX "_correct_up"
#define HA_OID_correct_down , LEGACY_OID_PREFIX "_correct_down"
#define HA_OID_correct_step , LEGACY_OID_PREFIX "_correct_step"
#define HA_OID_rssi         , LEGACY_OID_PREFIX "_rssi"
#endif
