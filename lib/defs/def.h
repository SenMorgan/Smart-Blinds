/**************************************************************
 *  def.h
 *
 *  Created on: 01 September 2021
 *  Author: SenMorgan https://github.com/SenMorgan
 *  
 ***************************************************************/

#ifndef DEF_H
#define DEF_H

#define FIRMWARE_VERSION            "1.1.0"

#define DEFAULT_HOSTNAME            "Smart_Blinds"
// how many times should reset button be pressed to call setting erase
#define RESET_BUTTON_CYCLES         3
// maximum delay between pressing reset button to call setting erase
#define RESET_BUTTON_DELAY          500

// MQTT definitions
#define DEFAULT_TOPIC               "/blinds/"
#define MQTT_WILL_TOPIC             "availability"
#define MQTT_QOS                    1
#define MQTT_RETAIN                 1
#define MQTT_WILL_MESSAGE           "offline"
#define MQTT_PUBLISH_TOPIC          "position"
#define MQTT_AVAILABILITY_TOPIC     "availability"
#define MQTT_AVAILABILITY_MESSAGE   "online"
#define MQTT_UPTIME_TOPIC           "uptime"
#define MQTT_RSSI_TOPIC             "rssi"
#define MQTT_STATE_TOPIC            "state"
#define MQTT_CORRECT_STEP_TOPIC     "correct_step"
#define MQTT_CORRECT_STEP_SET_TOPIC "correct_step/set"
#define MQTT_CMD_TOPIC              "set"
#define MQTT_CMD_OPEN               "OPEN"
#define MQTT_CMD_CLOSE              "CLOSE"
#define MQTT_CMD_STOP               "STOP"
#define MQTT_SET_POSITION_TOPIC     "set_position"
#define MQTT_CMD_CORRECT_UP         "CORRECT_UP"
#define MQTT_CMD_CORRECT_DOWN       "CORRECT_DOWN"

// cover states published to MQTT_STATE_TOPIC (Home Assistant defaults)
#define COVER_STATE_OPENING         "opening"
#define COVER_STATE_CLOSING         "closing"
#define COVER_STATE_OPEN            "open"
#define COVER_STATE_CLOSED          "closed"
#define COVER_STATE_STOPPED         "stopped"

// timer period in ms to check buttons states
#define READ_BUTTONS_STEP               50
// period in ms after toggling buttons in which changing direction is detected
// needs if you have a button with only 2-positions
#define CHANGE_DIRRECTION_DELAY         1000
// delay in ms to hold motor after the end of moving to prevent drifting
#define AFTER_STOP_DELAY                2000
// maximum steps value (calculated manually)
#define DEFAULT_MAX_POSITION            104000
// default value of motor steps to be moved when using correction
// (adjustable at runtime from Home Assistant, saved to EEPROM)
#define CORRECTION_OFFSET               1000
// allowed range and granularity of the correction step (motor steps)
#define CORRECTION_STEP_MIN             100
#define CORRECTION_STEP_MAX             10000
#define CORRECTION_STEP_STEP            100
// delay in ms after the last change of correction step before saving it to EEPROM
#define CORRECTION_STEP_SAVE_DELAY      5000
// maximum permitted speed for stepper motor
#define DEFAULT_STEPPER_MAX_SPEED       2000.0
// acceleration/deceleration rate for stepper motor
#define DEFAULT_STEPPER_ACCELERATION    1800.0
// reconnecting to MQTT takes some time, so we need this value to delay
// reconnecting when making operations
#define RECONNECT_DELAY                 30000
// delay in ms between periodic reports (position, availability, uptime, rssi)
#define PUBLISH_STEP_LONG               30000
// while moving, position is published on every 1% change, but not more often than this (ms)
#define PUBLISH_POSITION_MIN_INTERVAL   250

// stepper motor driver pins
#define PIN_STEP        D1
#define PIN_DIR         D2
#define PIN_ENABLE      D3
// other IOs
#define STATUS_LED      D4
#define BUTTON_1        D6
#define BUTTON_2        D7

#endif /* DEF_H */