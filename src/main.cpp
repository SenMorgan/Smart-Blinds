/**************************************************************
 *  main.cpp
 *
 *  Created in Arduino IDE: 07 August 2019
 *  Rebuild in PlatformIO: 01 September 2021
 *  Author: SenMorgan https://github.com/SenMorgan
 * 
 *  All definitions are in /lib/defs/def.h
 *  
 ***************************************************************/

#include "def.h"
#include "ha_discovery.h"
#include <ESP8266WiFi.h>
#include <DNSServer.h>
#include <ESP8266WebServer.h>
#include <WiFiManager.h>
#include <AccelStepper.h>
#include <EEPROM.h>
#include <ArduinoOTA.h>
#include <ESP8266mDNS.h>
#include <PubSubClient.h>

WiFiManager WiFiMan;
AccelStepper stepper(1, PIN_STEP, PIN_DIR);

WiFiClient espClient;
PubSubClient mqttClient(espClient);

uint32_t lastPublishTime = 0, publishInterval = 0, stepperLastTriggered = 0;
bool publishNow = true;
bool saveToEEPROMflag = false;
// set when Home Assistant restarts and discovery must be sent again
bool discoveryPending = false;
// correction step is saved to EEPROM only after it stayed unchanged for a while
bool correctStepSavePending = false;
uint32_t correctStepChangedTime = 0;
// last published position in % (-1 = nothing published yet) and when it was sent
long lastPublishedPercent = -1;
uint32_t lastPositionPublishTime = 0;
// last cover state (opening/closing/open/closed/stopped)
const char *coverState = COVER_STATE_STOPPED;

// value of Params::positionUnknown meaning "no saved position yet" (first boot / after erase)
const uint32_t POSITION_UNKNOWN_MARKER = 0x504F533F; // "POS?"

class FloatParameter : public WiFiManagerParameter
{
public:
  FloatParameter(const char *id, const char *placeholder, float value, const uint8_t length = 10)
      : WiFiManagerParameter("")
  {
    init(id, placeholder, String(value).c_str(), length, "", WFM_LABEL_BEFORE);
  }

  float getValue()
  {
    return String(WiFiManagerParameter::getValue()).toFloat();
  }
};

class IntParameter : public WiFiManagerParameter
{
public:
  IntParameter(const char *id, const char *placeholder, long value, const uint8_t length = 10)
      : WiFiManagerParameter("")
  {
    init(id, placeholder, String(value).c_str(), length, "", WFM_LABEL_BEFORE);
  }

  long getValue()
  {
    return String(WiFiManagerParameter::getValue()).toInt();
  }
};

// EEPROM memory structure
struct Params
{
  uint32_t savedPos = 0;
  char hostname[32] = "";
  char otaPass[32] = "";
  char mqttServer[32] = "";
  char mqttPort[6] = "";
  char mqttTopic[32] = "";
  char mqttLogin[32] = "";
  char mqttPass[32] = "";
  uint32_t resetCounter = 0;
  uint32_t resetCounterComp = 0;
  long maxPosition = 0;
  float maxSpeed = 0;
  float acceleration = 0;
  // fields below were appended in v1.1.0, older devices read them as 0x00/0xFF
  // and get them fixed by sanitize_params()
  long correctStep = CORRECTION_OFFSET;
  uint32_t positionUnknown = 0;
} params;

static_assert(sizeof(Params) <= 512, "Params do not fit into emulated EEPROM");

// headers to be appended with topics
char willTopic[128] = "";
char cmdTopic[128] = "";
char setPosTopic[128] = "";
char publishTopic[128] = "";
char availabililtyTopic[128] = "";
char uptimeTopic[128] = "";
char rssiTopic[128] = "";
char stateTopic[128] = "";
char correctStepTopic[128] = "";
char correctStepSetTopic[128] = "";

// Copy string with truncation and guaranteed null-termination
template <size_t N>
void copy_str(char (&dst)[N], const char *src)
{
  strlcpy(dst, src ? src : "", N);
}

// Build full topic: base topic from settings + suffix
template <size_t N>
void make_topic(char (&dst)[N], const char *suffix)
{
  snprintf(dst, N, "%s%s", params.mqttTopic, suffix);
}

// Make sure all values read from EEPROM are sane (erased flash is 0xFF,
// strings may be unterminated, numbers may be NaN/zero)
void sanitize_params()
{
  params.hostname[sizeof(params.hostname) - 1] = '\0';
  params.otaPass[sizeof(params.otaPass) - 1] = '\0';
  params.mqttServer[sizeof(params.mqttServer) - 1] = '\0';
  params.mqttPort[sizeof(params.mqttPort) - 1] = '\0';
  params.mqttTopic[sizeof(params.mqttTopic) - 1] = '\0';
  params.mqttLogin[sizeof(params.mqttLogin) - 1] = '\0';
  params.mqttPass[sizeof(params.mqttPass) - 1] = '\0';

  if (params.hostname[0] == '\0')
    copy_str(params.hostname, DEFAULT_HOSTNAME);
  if (params.mqttTopic[0] == '\0')
    copy_str(params.mqttTopic, DEFAULT_TOPIC);
  if (params.maxPosition <= 0)
    params.maxPosition = DEFAULT_MAX_POSITION;
  if (!(params.maxSpeed > 0)) // also catches NaN
    params.maxSpeed = DEFAULT_STEPPER_MAX_SPEED;
  if (!(params.acceleration > 0))
    params.acceleration = DEFAULT_STEPPER_ACCELERATION;
  if (params.correctStep < CORRECTION_STEP_MIN || params.correctStep > CORRECTION_STEP_MAX)
    params.correctStep = CORRECTION_OFFSET;
}

bool position_known()
{
  return params.positionUnknown != POSITION_UNKNOWN_MARKER;
}

// Current position in 0~100% range
// (position may go out of range after CORRECT_UP/DOWN commands)
long position_percent()
{
  return constrain(map(stepper.currentPosition(), 0, params.maxPosition, 0, 100), 0L, 100L);
}

// Cover state when the stepper is not moving
const char *idle_state()
{
  long percent = position_percent();
  if (percent >= 100)
    return COVER_STATE_OPEN;
  if (percent <= 0)
    return COVER_STATE_CLOSED;
  return COVER_STATE_STOPPED;
}

// Publish current position (retained), but only when the controller knows it
void publish_position()
{
  static char buff[12];
  if (!position_known())
    return;
  long percent = position_percent();
  snprintf(buff, sizeof(buff), "%ld", percent);
  if (mqttClient.publish(publishTopic, buff, true))
  {
    lastPublishedPercent = percent;
    lastPositionPublishTime = millis();
  }
}

// Publish current cover state (retained), but only when the position is known
void publish_state()
{
  if (!position_known() || !mqttClient.connected())
    return;
  mqttClient.publish(stateTopic, coverState, true);
  Serial.println(String("State: ") + coverState);
}

// Change cover state and publish it if it is different from the previous one
void set_cover_state(const char *state)
{
  if (strcmp(state, coverState) == 0)
    return;
  coverState = state;
  publish_state();
}

// Publish actual correction step (retained) so the slider in HA shows the real value
void publish_correct_step()
{
  static char buff[12];
  snprintf(buff, sizeof(buff), "%ld", params.correctStep);
  mqttClient.publish(correctStepTopic, buff, true);
}

// Stream discovery payload from flash, replacing HA_TOPIC_PLACEHOLDER with the base topic.
// When client is nullptr only counts the length. Returns number of bytes (0 on write error).
size_t stream_discovery(PubSubClient *client)
{
  const size_t baseLen = strlen(params.mqttTopic);
  uint8_t chunk[64];
  size_t chunkLen = 0, total = 0;
  bool ok = true;

  auto write = [&](const uint8_t *data, size_t len)
  {
    if (client && ok)
      ok = client->write(data, len) == len;
    total += len;
  };

  for (const char *p = HA_DISCOVERY_PAYLOAD;; p++)
  {
    char c = pgm_read_byte(p);
    if (c == HA_TOPIC_PLACEHOLDER || c == '\0' || chunkLen == sizeof(chunk))
    {
      write(chunk, chunkLen);
      chunkLen = 0;
    }
    if (c == '\0')
      break;
    if (c == HA_TOPIC_PLACEHOLDER)
      write((const uint8_t *)params.mqttTopic, baseLen);
    else
      chunk[chunkLen++] = c;
  }
  return ok ? total : 0;
}

// Publish Home Assistant discovery config (retained).
// The payload is streamed, so it never needs a big MQTT buffer, and its length is known
// before sending, so the broker never stores a partial or empty config.
bool publish_discovery()
{
  // base topic is inserted into JSON strings - refuse characters that would break it
  if (strpbrk(params.mqttTopic, "\"\\") != nullptr)
  {
    Serial.println("Discovery skipped: MQTT topic contains invalid characters");
    return false;
  }
  const size_t length = stream_discovery(nullptr);
  bool ok = mqttClient.beginPublish(HA_DISCOVERY_TOPIC, length, true) &&
            stream_discovery(&mqttClient) == length &&
            mqttClient.endPublish();
  if (!ok)
  {
    Serial.println("Discovery publish FAILED, dropping connection");
    // a half-sent packet must not be followed by other data on the same connection
    mqttClient.disconnect();
    return false;
  }
  Serial.println("Discovery published, " + String(length) + " bytes");
  return true;
}

// Returns 1 if successfully reconnected to MQTT server
bool reconnect()
{
  // connecting to MQTT server, LWT: retained "offline" with QoS 1
  if (mqttClient.connect(params.hostname, params.mqttLogin, params.mqttPass,
                         willTopic, MQTT_QOS, MQTT_RETAIN, MQTT_WILL_MESSAGE))
  {
    // overwrite retained "offline" will message right away
    mqttClient.publish(availabililtyTopic, MQTT_AVAILABILITY_MESSAGE, true);
    mqttClient.subscribe(cmdTopic);
    mqttClient.subscribe(setPosTopic);
    mqttClient.subscribe(correctStepSetTopic);
    mqttClient.subscribe(HA_STATUS_TOPIC);
    Serial.println("Successfully connected to " +
                   String(params.mqttServer) + ":" + String(params.mqttPort));
    if (!publish_discovery())
      return 0;
    // so Home Assistant never shows "unknown" after a reboot
    publish_correct_step();
    publish_position();
    publish_state();
    return mqttClient.connected();
  }
  Serial.println("Can't connect to MQTT server...");
  return 0;
}

// Saving all received data
void callback(String topic, byte *payload, uint16_t length)
{
  String msgString = "";
  for (uint16_t i = 0; i < length; i++)
    msgString += (char)payload[i];

  // commands topic
  if (topic == cmdTopic)
  {
    if (msgString == MQTT_CMD_OPEN)
    {
      stepper.moveTo(params.maxPosition);
      Serial.println("Received command OPEN");
    }
    else if (msgString == MQTT_CMD_CLOSE)
    {
      stepper.moveTo(0);
      Serial.println("Received command CLOSE");
    }
    else if (msgString == MQTT_CMD_STOP)
    {
      stepper.stop();
      Serial.println("Received command STOP");
    }
    else if (msgString == MQTT_CMD_CORRECT_UP)
    {
      // save actual positon, correct driver's zero point and return to saved position
      long actualPosition = stepper.currentPosition();
      stepper.setCurrentPosition(actualPosition - params.correctStep);
      stepper.moveTo(actualPosition);
      Serial.println("Received command CORRECT UP");
    }

    else if (msgString == MQTT_CMD_CORRECT_DOWN)
    {
      // save actual positon, correct driver's zero point and return to saved position
      long actualPosition = stepper.currentPosition();
      stepper.setCurrentPosition(actualPosition + params.correctStep);
      stepper.moveTo(actualPosition);
      Serial.println("Received command CORRECT DOWN");
    }
  }
  // position topic
  else if (topic == setPosTopic)
  {
    stepper.moveTo(map(constrain(msgString.toInt(), 0, 100), 0, 100, 0, params.maxPosition));
    Serial.println("Received go to " + msgString);
  }
  // correction step topic - only stores the value, never moves the shade
  else if (topic == correctStepSetTopic)
  {
    char *end = nullptr;
    double value = strtod(msgString.c_str(), &end);
    // ignore empty / non-numeric payloads ("abc", "12abc", "nan", "inf")
    if (msgString.length() == 0 || end == msgString.c_str() || *end != '\0' || !isfinite(value))
    {
      Serial.println("Ignored invalid correction step: " + msgString);
      return;
    }
    params.correctStep = constrain(lround(value), (long)CORRECTION_STEP_MIN, (long)CORRECTION_STEP_MAX);
    // save to EEPROM later, when HA stops sending new slider values
    correctStepSavePending = true;
    correctStepChangedTime = millis();
    publish_correct_step();
    Serial.println("Correction step set to " + String(params.correctStep));
  }
  // Home Assistant restarted - send discovery again (from loop(), not from this callback)
  else if (topic == HA_STATUS_TOPIC)
  {
    if (msgString == HA_STATUS_ONLINE)
      discoveryPending = true;
  }
}

// Publish data to server
void publish_data()
{
  static char buff[20];

  // publish current position to server in 0~100% range
  publish_position();

  mqttClient.publish(availabililtyTopic, MQTT_AVAILABILITY_MESSAGE, true);
  // uptime in seconds as plain integer
  snprintf(buff, sizeof(buff), "%lu", (unsigned long)(millis() / 1000));
  mqttClient.publish(uptimeTopic, buff);
  Serial.println("Data was sent, time from start: " + String(buff) + " sec");
  // Wi-Fi signal strength in dBm
  snprintf(buff, sizeof(buff), "%d", (int)WiFi.RSSI());
  mqttClient.publish(rssiTopic, buff);
}

// Reading buttons states
void buttons_read(void)
{
  static uint32_t lastReadTimeStamp, buttonPressedTimeStamp;
  // button state flag
  static bool buttonUpReleased, buttonDownReleased;

  // if it is time to read buttons states
  if (millis() - lastReadTimeStamp >= READ_BUTTONS_STEP)
  {
    lastReadTimeStamp = millis();
    // if button UP pressed
    if (digitalRead(BUTTON_1) && buttonUpReleased)
    {
      // set the flag to pevent entering more times
      buttonUpReleased = false;
      // if stepper isn't moving OR buttons was toggled in CHANGE_DIRRECTION_DELAY period
      if (!stepper.distanceToGo() || millis() - buttonPressedTimeStamp <= CHANGE_DIRRECTION_DELAY)
      {
        buttonPressedTimeStamp = millis();
        stepper.moveTo(params.maxPosition);
      }
      else
        stepper.stop();
    }
    // reset flag if button released
    else if (!digitalRead(BUTTON_1) && !buttonUpReleased)
      buttonUpReleased = true;
    // if button DOWN pressed
    else if (digitalRead(BUTTON_2) && buttonDownReleased)
    {
      // set the flag to pevent entering more times
      buttonDownReleased = false;
      // if stepper isn't moving OR buttons was toggled in CHANGE_DIRRECTION_DELAY period
      if (!stepper.distanceToGo() || millis() - buttonPressedTimeStamp <= CHANGE_DIRRECTION_DELAY)
      {
        buttonPressedTimeStamp = millis();
        stepper.moveTo(0);
      }
      else
        stepper.stop();
    }
    // reset flag if button released
    else if (!digitalRead(BUTTON_2) && !buttonDownReleased)
      buttonDownReleased = true;
  }
}

// Controlling stepper modes and saving position to EEPROM
void stepper_prog(void)
{
  static uint8_t stepperMode = 0;

  switch (stepperMode)
  {
  case 0: // idle positon - not moving
    // waiting for target position to be changed
    if (stepper.distanceToGo() != 0)
    {
      stepper.enableOutputs();
      // force immediate publish to allow faster reporting
      publishNow = true;
      stepperMode++;
    }
    break;
  case 1: // active mode - stepper is running
    // report direction for any source (MQTT, buttons, set_position); a new target
    // in the opposite direction switches the state immediately
    if (stepper.distanceToGo() != 0)
      set_cover_state(stepper.distanceToGo() > 0 ? COVER_STATE_OPENING : COVER_STATE_CLOSING);
    // making stepper to move and checking if the target position reached
    if (!stepper.run())
    {
      stepperLastTriggered = millis();
      stepperMode++;
      // after the first completed movement the position is considered known
      params.positionUnknown = 0;
      set_cover_state(idle_state());
      // report final position right away
      publishNow = true;
    }
    break;
  case 2: // antidrift mode - holding motor for some time to prevent drifting
    // if target position changed - go back to mode 1
    if (stepper.distanceToGo() != 0)
      stepperMode = 1;
    // when timer ended - stop stepper holding and save new position
    else if (millis() - stepperLastTriggered > AFTER_STOP_DELAY)
    {
      stepper.disableOutputs();
      params.savedPos = stepper.currentPosition();
      EEPROM.put(0, params);
      EEPROM.commit();
      stepperMode = 0;
      stepperLastTriggered = millis();
    }
    break;
  }
}

// Callback notifying us of the need to save config
void saveConfigCallback()
{
  Serial.println("Saving to EEPROM...");
  saveToEEPROMflag = true;
  WiFiMan.stopConfigPortal();
}

// Clearing all saved values (WiFi, hostname, MQTT)
void clear_setting_memory()
{
  for (int i = 0; i < 512; i++)
  {
    EEPROM.write(i, 0);
  }
  EEPROM.commit();
  delay(400);
  WiFiMan.resetSettings();
  delay(100);
}

void setup(void)
{
  pinMode(STATUS_LED, OUTPUT);
  digitalWrite(STATUS_LED, 0);

  EEPROM.begin(512);
  // read data from EEPROM
  EEPROM.get(0, params);
  // brand new / fully erased flash reads as 0xFF - start from clean defaults
  if (params.resetCounter == UINT32_MAX)
    params = Params();

  // increment reset counter and save it to EEPROM
  params.resetCounter++;
  EEPROM.put(0, params);
  EEPROM.commit();

  // some delay for the user to be able to call EEPROM erase command
  // by pressing reset button a few times
  delay(RESET_BUTTON_DELAY);

  Serial.begin(115200);
  Serial.println("\n Starting");

  // if it is first boot or if reset counter is empty (cleaned EEPROM)
  if (params.resetCounter == 1)
  {
    Serial.println("Setting default values");
    params.resetCounterComp = params.resetCounter;
    // set and save default hostname
    strcpy(params.hostname, DEFAULT_HOSTNAME);
    strcpy(params.mqttTopic, DEFAULT_TOPIC);
    params.maxPosition = DEFAULT_MAX_POSITION;
    params.maxSpeed = DEFAULT_STEPPER_MAX_SPEED;
    params.acceleration = DEFAULT_STEPPER_ACCELERATION;
    params.correctStep = CORRECTION_OFFSET;
    // there is no saved position yet - don't report 0% until the first movement
    params.positionUnknown = POSITION_UNKNOWN_MARKER;
    EEPROM.put(0, params);
    EEPROM.commit();
    delay(100);
  }
  // if reset buton was pressed more than RESET_BUTTON_CYCLES times quickly
  else if ((params.resetCounter - params.resetCounterComp) >= RESET_BUTTON_CYCLES)
  {
    Serial.println("Erasing WiFi and MQTT settings!");
    clear_setting_memory();
    // blink buildin LED many times
    for (int i = 0; i < 50; i++)
    {
      digitalWrite(STATUS_LED, !digitalRead(STATUS_LED));
      delay(50);
    }
    ESP.restart();
  }
  // if reset button wasn't pressed enough quickly - save same value
  params.resetCounterComp = params.resetCounter;
  sanitize_params();
  EEPROM.put(0, params);
  EEPROM.commit();

  // set actual stepper position as saved one
  stepper.setCurrentPosition(params.savedPos);
  // print saved data
  Serial.println("Reading from EEPROM...");
  Serial.println("Hostname: " + String(params.hostname));
  Serial.println(String("OTA password: ") + (params.otaPass[0] ? "<set>" : "<empty>"));
  Serial.println("MQTT server: " + String(params.mqttServer));
  Serial.println("MQTT port: " + String(params.mqttPort));
  Serial.println("MQTT topic: " + String(params.mqttTopic));
  Serial.println("MQTT login: " + String(params.mqttLogin));
  Serial.println(String("MQTT password: ") + (params.mqttPass[0] ? "<set>" : "<empty>"));
  Serial.println("Resets count: " + String(params.resetCounter));
  Serial.println("Resets count compare: " + String(params.resetCounterComp));
  Serial.println("Maximum position: " + String(params.maxPosition));
  Serial.println("Maximum speed: " + String(params.maxSpeed));
  Serial.println("Acceleration: " + String(params.acceleration));
  Serial.println("Correction step: " + String(params.correctStep));
  Serial.println(String("Position known: ") + (position_known() ? "yes" : "no"));

  // setup some web configuration parameters
  WiFiManagerParameter custom_device_settings("<p>Device Settings</p>");
  WiFiManagerParameter custom_hostname("hostname", "Device Hostname", params.hostname, 32);
  WiFiManagerParameter custom_ota_pass("otaPass", "OTA Password", params.otaPass, 32);

  WiFiManagerParameter custom_mqtt_settings("<p>MQTT Settings</p>");
  WiFiManagerParameter custom_mqtt_server("mqttServer", "MQTT Server", params.mqttServer, 32);
  WiFiManagerParameter custom_mqtt_port("mqttPort", "MQTT Port", params.mqttPort, 6);
  WiFiManagerParameter custom_mqtt_topic("mqttTopic", "MQTT Topic", params.mqttTopic, 32);
  WiFiManagerParameter custom_mqtt_login("mqttLogin", "MQTT Login", params.mqttLogin, 32);
  WiFiManagerParameter custom_mqtt_pass("mqttPass", "MQTT Password", params.mqttPass, 32);

  WiFiManagerParameter custom_stepper_settings("<p>Stepper Settings</p>");
  IntParameter custom_max_position("max_poss", "Maximum Stepper Position", params.maxPosition);
  FloatParameter custom_max_speed("max_speed", "Maximum Stepper Speed", params.maxSpeed);
  FloatParameter custom_acceleration("acceleration", "Stepper Acceleration", params.acceleration);

  // callbacks
  WiFiMan.setSaveConfigCallback(saveConfigCallback);

  // add all parameters
  WiFiMan.addParameter(&custom_device_settings);
  WiFiMan.addParameter(&custom_hostname);
  WiFiMan.addParameter(&custom_ota_pass);
  WiFiMan.addParameter(&custom_mqtt_settings);
  WiFiMan.addParameter(&custom_mqtt_server);
  WiFiMan.addParameter(&custom_mqtt_port);
  WiFiMan.addParameter(&custom_mqtt_topic);
  WiFiMan.addParameter(&custom_mqtt_login);
  WiFiMan.addParameter(&custom_mqtt_pass);
  WiFiMan.addParameter(&custom_stepper_settings);
  WiFiMan.addParameter(&custom_max_position);
  WiFiMan.addParameter(&custom_max_speed);
  WiFiMan.addParameter(&custom_acceleration);

  // invert theme, dark
  WiFiMan.setDarkMode(true);
  // show scan RSSI as percentage, instead of signal stength graphic
  WiFiMan.setScanDispPerc(true);
  // set hostname as saved one
  WiFiMan.setHostname(params.hostname);
  // sets timeout until configuration portal gets turned off
  WiFiMan.setConfigPortalTimeout(180);
  // needed to use saveWifiCallback
  WiFiMan.setBreakAfterConfig(true);
  // use autoconnect and start web portal
  if (!WiFiMan.autoConnect(params.hostname))
  {
    Serial.println("failed to connect and hit timeout");
  }
  // if new params in config portal was chenged - save them to EEPROM
  if (saveToEEPROMflag)
  {
    // portal fields may be as long as the buffers, so copy with truncation
    copy_str(params.hostname, custom_hostname.getValue());
    copy_str(params.otaPass, custom_ota_pass.getValue());
    copy_str(params.mqttServer, custom_mqtt_server.getValue());
    copy_str(params.mqttPort, custom_mqtt_port.getValue());
    copy_str(params.mqttTopic, custom_mqtt_topic.getValue());
    copy_str(params.mqttLogin, custom_mqtt_login.getValue());
    copy_str(params.mqttPass, custom_mqtt_pass.getValue());

    params.maxPosition = custom_max_position.getValue();
    params.maxSpeed = custom_max_speed.getValue();
    params.acceleration = custom_acceleration.getValue();
    // fall back to defaults for empty / invalid values
    sanitize_params();

    EEPROM.put(0, params);
    EEPROM.commit();
    Serial.println("Saved!");
  }

  // appending topics (base topic is at most 31 chars, so 128-byte buffers always fit)
  make_topic(willTopic, MQTT_WILL_TOPIC);
  make_topic(cmdTopic, MQTT_CMD_TOPIC);
  make_topic(setPosTopic, MQTT_SET_POSITION_TOPIC);
  make_topic(publishTopic, MQTT_PUBLISH_TOPIC);
  make_topic(availabililtyTopic, MQTT_AVAILABILITY_TOPIC);
  make_topic(uptimeTopic, MQTT_UPTIME_TOPIC);
  make_topic(rssiTopic, MQTT_RSSI_TOPIC);
  make_topic(stateTopic, MQTT_STATE_TOPIC);
  make_topic(correctStepTopic, MQTT_CORRECT_STEP_TOPIC);
  make_topic(correctStepSetTopic, MQTT_CORRECT_STEP_SET_TOPIC);

  // initial cover state from the saved position
  coverState = idle_state();

  // MQTT initializing
  mqttClient.setServer(params.mqttServer, atoi(params.mqttPort));
  mqttClient.setCallback(callback);
  Serial.println("Connecting to MQTT server...");
  reconnect();

  // Arduino OTA initializing
  ArduinoOTA.setHostname(params.hostname);
  ArduinoOTA.setPassword(params.otaPass);
  // stepper isn't served during OTA, so release the coils to avoid overheating
  ArduinoOTA.onStart([]()
                     { stepper.disableOutputs(); });
  ArduinoOTA.begin();
  ArduinoOTA.onProgress([](uint16_t progress, uint16_t total)
                        { digitalWrite(STATUS_LED, !digitalRead(STATUS_LED)); });
  ArduinoOTA.onEnd([]()
                   { digitalWrite(STATUS_LED, 1); });

  // stepper driver initializing
  stepper.setEnablePin(PIN_ENABLE);
  stepper.setPinsInverted(false, false, false, false, true);
  stepper.setMaxSpeed(params.maxSpeed);
  stepper.setAcceleration(params.acceleration);

  // make some sound and blink to know that blinds are ready to work
  stepper.enableOutputs();
  for (int i = 0; i < 10; i++)
  {
    digitalWrite(STATUS_LED, !digitalRead(STATUS_LED));
    delay(100);
  }
  digitalWrite(STATUS_LED, 1);
  stepper.disableOutputs();
}

void loop(void)
{
  ArduinoOTA.handle();

  uint32_t timeNow = millis();
  bool connectedToServer = mqttClient.loop();

  // if it is time to publish data (subtraction keeps it safe across millis() overflow)
  if (publishNow || timeNow - lastPublishTime >= publishInterval)
  {
    // if we are connected to MQTT server
    if (connectedToServer)
    {
      digitalWrite(STATUS_LED, 0); // blink buildin LED
      publish_data();              // publish data
      digitalWrite(STATUS_LED, 1); // switch off buildin LED

      publishNow = false;
      lastPublishTime = timeNow;
      publishInterval = PUBLISH_STEP_LONG;
    }
    // we can try to reconnect only if stepper isn't moving
    else if (!stepper.distanceToGo() && timeNow - stepperLastTriggered > RECONNECT_DELAY)
    {
      // publish immediately after successful reconnect, otherwise retry later
      publishNow = reconnect();
      lastPublishTime = timeNow;
      publishInterval = PUBLISH_STEP_LONG;
    }
  }

  // while moving - publish position on every 1% change (rate limited)
  if (connectedToServer && stepper.distanceToGo() != 0 &&
      timeNow - lastPositionPublishTime >= PUBLISH_POSITION_MIN_INTERVAL &&
      position_percent() != lastPublishedPercent)
  {
    publish_position();
  }

  // Home Assistant came online again - republish discovery
  if (discoveryPending && connectedToServer)
  {
    discoveryPending = false;
    publish_discovery();
  }

  // save correction step once it stayed unchanged for a while
  // (and not while moving: flash write blocks the CPU and would make the stepper stutter)
  if (correctStepSavePending && !stepper.isRunning() &&
      timeNow - correctStepChangedTime >= CORRECTION_STEP_SAVE_DELAY)
  {
    correctStepSavePending = false;
    EEPROM.put(0, params);
    EEPROM.commit();
    Serial.println("Correction step saved: " + String(params.correctStep));
  }

  buttons_read();
  stepper_prog();
  yield();
}