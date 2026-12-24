// Host tests: the real src/main.cpp and the real AccelStepper run against stubs of the
// network, EEPROM and clock (see stub/). One scenario per process: test_firmware <number>
// Run all of them with: python tests/host/run.py
#include "../../src/main.cpp"

uint64_t nowUs = 0;
int pins[20];
SerialT Serial;
ESPT ESP;
WiFiT WiFi;
MDNST MDNS;
OTAT ArduinoOTA;
uint8_t flashMem[512];
EET EEPROM;
std::map<std::string, std::string> portal;
bool portalSave = false, lastUserNull = false, brokerUp = true, wifiErased = false, writeFails = false;
std::string shown, apPass;
std::vector<Msg> sent;
int connects = 0, apStarts = 0, failures = 0;

void check(bool ok, const char *name)
{
  printf("  %s %s\n", ok ? "ok  " : "FAIL", name);
  failures += !ok;
}
void rx(const char *topic, const char *payload) { callback(String(topic), (byte *)payload, strlen(payload)); }
void cmd(const char *payload) { rx("blinds/set", payload); }
void run(double seconds)
{
  for (uint64_t end = nowUs + (uint64_t)(seconds * 1e6); nowUs < end;)
  {
    nowUs += 100;
    loop();
  }
}
Params flash()
{
  Params p;
  memcpy((void *)&p, flashMem, sizeof(p));
  return p;
}
void write_flash(const Params &p) { memcpy(flashMem, (const void *)&p, sizeof(p)); }
bool flash_known() { return flash().positionUnknown != POSITION_UNKNOWN_MARKER; }
bool was_sent(const char *topic, const char *payload = nullptr)
{
  for (auto &m : sent)
    if (m.t == topic && (!payload || m.p == payload))
      return true;
  return false;
}
long pos() { return stepper.currentPosition(); }
void seed(long position)
{
  Params p;
  p.savedPos = position;
  p.resetCounter = p.resetCounterComp = 5;
  strcpy(p.hostname, "blinds");
  strcpy(p.mqttServer, "broker");
  strcpy(p.mqttPort, "1883");
  strcpy(p.mqttTopic, "blinds/");
  strcpy(p.otaPass, "otasecret");
  strcpy(p.mqttPass, "mqttsecret");
  p.maxPosition = 20000;
  p.maxSpeed = 2000;
  p.acceleration = 1800;
  write_flash(p);
}
// power loss / reset: RAM is lost, flash is kept
void reboot()
{
  params = Params();
  stepper = AccelStepper(1, PIN_STEP, PIN_DIR);
  stepperMode = 0;
  pendingCorrection = 0;
  coverState = COVER_STATE_STOPPED;
  correctStepSavePending = discoveryPending = statesPending = false;
  ArduinoOTA.begun = false;
  mqttClient.disconnect();
  sent.clear();
  setup();
}
bool ota_alive()
{
  int n = ArduinoOTA.n;
  run(0.01);
  return ArduinoOTA.n > n;
}

void full_move()
{
  seed(0);
  setup();
  cmd("OPEN");
  sent.clear();
  run(4);
  check(pos() > 0 && pos() < 20000, "moving");
  check(!flash_known(), "flash marked as outdated while moving");
  check(was_sent("blinds/position") && was_sent("blinds/state", "opening"), "position and state reported while moving");
  check(!was_sent("blinds/uptime"), "no telemetry while moving");
  run(15);
  check(pos() == 20000 && flash_known() && flash().savedPos == 20000, "target reached and saved");
  check(was_sent("blinds/position", "100") && was_sent("blinds/state", "open"), "final reports");
  check(pins[PIN_ENABLE] == 1, "driver released");
  sent.clear();
  cmd("CLOSE");
  run(20);
  check(pos() == 0 && flash().savedPos == 0 && was_sent("blinds/state", "closed"), "closed and saved");
}
void reset_while_moving()
{
  seed(0);
  setup();
  cmd("OPEN");
  run(4);
  reboot();
  run(1);
  check(!position_known() && !was_sent("blinds/position"), "position is not reported after reset");
  check(was_sent("blinds/state", "stopped") && !was_sent("blinds/state", "closed"), "stale opening state is replaced");
  check(ota_alive(), "OTA available");
  cmd("CLOSE");
  run(1);
  rx("blinds/set_position", "50");
  run(20);
  check(position_known() && flash_known() && was_sent("blinds/position", "50"), "known after the next completed move");
  reboot();
  check(position_known() && pos() == 10000, "normal reset keeps the position");
}
void reset_while_holding()
{
  seed(0);
  setup();
  rx("blinds/set_position", "10");
  for (int i = 0; i < 200000 && stepperMode != 2; i++)
    run(0.0001);
  check(stepperMode == 2 && !flash_known(), "not saved yet in hold mode");
  reboot();
  check(!position_known(), "position unknown after reset in hold mode");
}
void cancelled_first_move()
{
  memset(flashMem, 0, sizeof(flashMem));
  portalSave = true;
  portal = {{"mqttServer", "broker"}};
  setup();
  rx("blinds/set_position", "50");
  stepper_prog(); // idle -> moving
  stepper.moveTo(pos());
  sent.clear();
  run(3);
  check(position_known() && was_sent("blinds/state", "closed"), "state reported");
  check(ota_alive(), "OTA available");
}
void command_while_holding()
{
  seed(0);
  setup();
  rx("blinds/set_position", "10");
  for (int i = 0; i < 200000 && stepperMode != 2; i++)
    run(0.0001);
  int ota = ArduinoOTA.n;
  cmd("CORRECT_UP");
  cmd("OPEN");
  run(5);
  check(ArduinoOTA.n == ota && pos() > 2000, "hold -> moving, OTA still blocked");
  run(20);
  check(pos() == 20000 && flash().savedPos == 20000 && flash_known(), "finished and saved");
  check(stepperMode == 0 && ota_alive(), "OTA available again");
}
void set_position_payloads()
{
  seed(10000);
  setup();
  for (auto p : {"", " ", "abc", "None", "50%", "nan", "inf"})
  {
    rx("blinds/set_position", p);
    check(stepper.targetPosition() == 10000, (std::string("ignored '") + p + "'").c_str());
  }
  struct { const char *p; long target; } valid[] = {{"75", 15000}, {" 25 ", 5000}, {"49.6", 10000}, {"250", 20000}, {"-5", 0}, {"0", 0}};
  for (auto &v : valid)
  {
    rx("blinds/set_position", v.p);
    check(stepper.targetPosition() == v.target, v.p);
  }
}
void corrections()
{
  seed(0);
  setup();
  cmd("OPEN");
  run(3);
  float speed = stepper.speed();
  cmd("CORRECT_UP");
  cmd("CORRECT_UP");
  check(speed > 1000 && stepper.speed() == speed && stepper.targetPosition() == 20000, "no abrupt stop while moving");
  long last = pos();
  bool shifted = false;
  for (int i = 0; i < 300000; i++)
  {
    run(0.0001);
    if (last - pos() == 2000 || last - pos() == 1999)
      shifted = true;
    last = pos();
  }
  check(shifted && pos() == 20000, "both corrections applied after the move");
  cmd("CORRECT_DOWN");
  run(0.01);
  check(pos() >= 20990 && pos() <= 21000, "applied right away when idle");
  run(10);
  check(pos() == 20000 && flash().savedPos == 20000 && flash_known(), "returned and saved");
  cmd("CLOSE");
  run(3);
  cmd("CORRECT_UP");
  cmd("STOP");
  run(5);
  long stopped = pos();
  run(5);
  check(pos() == stopped && !stepper.isRunning() && pendingCorrection == 0, "STOP cancels pending correction");
  cmd("STOP");
  run(1);
  check(pos() == stopped && ota_alive(), "STOP when idle does nothing");
}
void deferred_while_moving()
{
  seed(0);
  setup();
  check(ota_alive(), "OTA available when idle");
  cmd("OPEN");
  run(0.01);
  int ota = ArduinoOTA.n, mdns = MDNS.n;
  rx(HA_STATUS_TOPIC, "online");
  rx("blinds/correct_step/set", "1e30");
  sent.clear();
  run(8);
  check(ArduinoOTA.n == ota && MDNS.n > mdns, "no OTA while moving, mDNS alive");
  check(!was_sent(HA_DISCOVERY_TOPIC), "no discovery while moving");
  run(18);
  check(was_sent(HA_DISCOVERY_TOPIC) && was_sent("blinds/uptime"), "discovery and telemetry after the move");
  check(ota_alive(), "OTA available again");
  check(flash().correctStep == CORRECTION_STEP_MAX && flash_known(), "clamped correction step saved");
}
void portal_settings()
{
  seed(0);
  portalSave = true;
  portal = {{"mqttPort", ""}, {"max_poss", "9999999999"}, {"max_speed", "1e38"}, {"acceleration", "nan"}, {"mqttTopic", "a/#"}, {"otaPass", "newota"}};
  setup();
  Params p = flash();
  check(shown.find("secret") == std::string::npos, "stored passwords are not shown");
  check(apPass == CONFIG_AP_PASSWORD, "access point has a password");
  check(!strcmp(p.mqttPass, "mqttsecret"), "empty password field keeps the current one");
  check(!strcmp(p.otaPass, "newota"), "new password is saved");
  check(!strcmp(p.mqttPort, "1883") && !strcmp(p.mqttTopic, "blinds/"), "port and topic defaults");
  check(p.maxPosition == 104000 && p.maxSpeed == 2000 && p.acceleration == 1800, "stepper defaults");
  check(lastUserNull, "anonymous login without a username");
}
void connection_loss()
{
  seed(0);
  setup();
  run(31);
  WiFi.st = 6;
  mqttClient.disconnect();
  int tries = connects;
  run(70);
  check(connects == tries && apStarts == 1, "WiFi lost: no MQTT attempts, no access point");
  pins[BUTTON_1] = 1;
  run(3);
  check(pos() > 0, "buttons work without WiFi");
  pins[BUTTON_1] = 0;
  run(20);
  check(flash().savedPos == 20000 && flash_known(), "position saved without WiFi");
  WiFi.st = WL_CONNECTED;
  brokerUp = false;
  run(65);
  check(connects > tries && connects <= tries + 3, "broker down: retries every 30 s");
  brokerUp = true;
  sent.clear();
  run(35);
  check(was_sent("blinds/position", "100") && was_sent(HA_DISCOVERY_TOPIC), "reconnected and reported");
}
void buttons()
{
  seed(0);
  setup();
  run(0.2);
  pins[BUTTON_1] = 1;
  run(2);
  check(pos() > 0, "UP moves");
  pins[BUTTON_1] = 0;
  run(0.2);
  cmd("CORRECT_UP");
  pins[BUTTON_1] = 1;
  run(4);
  long stopped = pos();
  run(3);
  check(pos() == stopped && stopped < 20000, "second press stops and cancels correction");
  check(flash().savedPos == (uint32_t)stopped && flash_known(), "saved");
  pins[BUTTON_1] = 0;
  run(0.2);
  pins[BUTTON_2] = 1;
  run(20);
  check(pos() == 0, "DOWN closes");
}
void upgrade_and_bad_flash()
{
  for (int fill : {0x00, 0xFF})
  {
    seed(12345);
    memset(flashMem + offsetof(Params, correctStep), fill, 512 - offsetof(Params, correctStep));
    reboot();
    check(pos() == 12345 && position_known() && params.maxPosition == 20000 && params.correctStep == 1000,
          fill ? "upgrade from v1.0 (0xFF)" : "upgrade from v1.0 (0x00)");
    check(!strcmp(params.otaPass, "otasecret") && !strcmp(params.mqttPass, "mqttsecret"), "settings kept");
  }
  for (long garbage : {-1500000000L, 1500000000L, (long)0x80000000})
  {
    seed(garbage);
    reboot();
    check(pos() == 0 && !position_known(), "garbage position rejected");
  }
  memset(flashMem, 0xFF, sizeof(flashMem));
  reboot();
  check(params.maxPosition == 104000 && !position_known(), "erased flash: defaults");
}
void triple_reset()
{
  seed(5000);
  Params p = flash();
  p.resetCounter = 7; // two interrupted boots, this is the third one
  write_flash(p);
  bool restarted = false;
  try { setup(); } catch (int) { restarted = true; }
  check(restarted && wifiErased && flash().resetCounter == 0, "settings erased by triple reset");
}
void flash_wear()
{
  seed(0);
  setup();
  int commits = EEPROM.commits;
  run(120);
  check(EEPROM.commits == commits, "no flash writes when idle");
  cmd("OPEN");
  run(20);
  check(EEPROM.commits == commits + 2, "two flash writes per move");
}

int count_sent(const char *topic)
{
  int n = 0;
  for (auto &m : sent)
    n += m.t == topic;
  return n;
}
void topic_migration()
{
  seed(12345);
  Params p = flash();
  strcpy(p.mqttTopic, "/blinds/");
  write_flash(p);
  brokerUp = false; // the old topics must be cleaned even if the broker is not available at boot
  setup();
  check(!strcmp(flash().mqttTopic, "blinds/") && pos() == 12345 && position_known(), "topic migrated, position kept");
  brokerUp = true;
  run(40);
  for (auto t : {"/blinds/availability", "/blinds/position", "/blinds/state", "/blinds/correct_step"})
    check(was_sent(t, "") && count_sent(t) == 1, (std::string("cleared ") + t).c_str());
  check(was_sent("blinds/position", "62") && was_sent("blinds/availability", "online"), "new topics are used");
  reboot();
  check(!was_sent("/blinds/state"), "cleaned only once");
  p = flash();
  strcpy(p.mqttTopic, "/home/custom/");
  write_flash(p);
  reboot();
  check(was_sent("/home/custom/position") && !was_sent("blinds/position"), "custom topic is kept");
}
void publish_rate()
{
  seed(0);
  setup();
  run(20);
  sent.clear();
  run(290);
  check(count_sent("blinds/uptime") <= 1 && count_sent("blinds/rssi") <= 1, "no frequent reports");
  run(20);
  check(count_sent("blinds/uptime") >= 1 && was_sent("blinds/availability"), "heartbeat every 5 minutes");
  sent.clear();
  WiFi.rssi = -52;
  run(20);
  check(!was_sent("blinds/rssi"), "small RSSI change is not reported");
  WiFi.rssi = -60;
  run(20);
  check(was_sent("blinds/rssi", "-60") && count_sent("blinds/rssi") == 1, "noticeable RSSI change is reported");
  mqttClient.disconnect();
  int tries = connects;
  run(2);
  check(connects == tries + 1, "reconnects right after the connection loss");
}
void home_assistant_restart()
{
  seed(0);
  setup();
  run(20);
  sent.clear();
  mqttClient.onLoop = [] { nowUs += 2000; rx(HA_STATUS_TOPIC, "online"); };
  run(4);
  check(!was_sent(HA_DISCOVERY_TOPIC), "discovery is delayed");
  run(2);
  check(was_sent(HA_DISCOVERY_TOPIC) && !was_sent("blinds/uptime"), "discovery sent");
  run(11);
  check(was_sent("blinds/uptime") && was_sent("blinds/rssi"), "not retained values follow it");
}
void discovery_failure()
{
  seed(0);
  setup();
  run(20);
  int stops = espClient.stops, disconnects = mqttClient.disconnects;
  writeFails = true;
  rx(HA_STATUS_TOPIC, "online");
  run(5.1);
  check(espClient.stops > stops && mqttClient.disconnects == disconnects, "connection is dropped without sending more data");
  writeFails = false;
  sent.clear();
  run(40);
  check(was_sent(HA_DISCOVERY_TOPIC), "retried after reconnect");
}
void ota_password()
{
  seed(0);
  setup();
  check(ArduinoOTA.begun && ArduinoOTA.password == "otasecret", "OTA enabled with the password");
  Params p = flash();
  p.otaPass[0] = 0;
  write_flash(p);
  reboot();
  check(!ArduinoOTA.begun, "OTA disabled without a password");
}
void long_uptime()
{
  seed(0);
  setup();
  nowUs += 60ull * 24 * 3600 * 1000000; // 60 days
  sent.clear();
  run(1);
  bool ok = false;
  for (auto &m : sent)
    ok |= m.t == "blinds/uptime" && atol(m.p.c_str()) >= 60L * 24 * 3600;
  check(ok, "uptime does not wrap after 49.7 days");
}

struct { const char *name; void (*fn)(); } scenarios[] = {
    {"full move", full_move}, {"reset while moving", reset_while_moving}, {"reset while holding", reset_while_holding},
    {"cancelled first move", cancelled_first_move}, {"command while holding", command_while_holding}, {"set_position payloads", set_position_payloads},
    {"corrections", corrections}, {"deferred while moving", deferred_while_moving}, {"portal settings", portal_settings},
    {"connection loss", connection_loss}, {"buttons", buttons}, {"upgrade and bad flash", upgrade_and_bad_flash},
    {"triple reset", triple_reset}, {"flash wear", flash_wear},
    {"topic migration", topic_migration}, {"publish rate", publish_rate}, {"Home Assistant restart", home_assistant_restart},
    {"discovery failure", discovery_failure}, {"OTA password", ota_password}, {"long uptime", long_uptime}};

int main(int argc, char **argv)
{
  const int count = sizeof(scenarios) / sizeof(scenarios[0]);
  int i = argc > 1 ? atoi(argv[1]) : -1;
  if (argc > 1 && !strcmp(argv[1], "discovery")) // for run.py
  {
    seed(0);
    setup();
    for (auto &m : sent)
      if (m.t == HA_DISCOVERY_TOPIC)
        printf("%s", m.p.c_str());
    return 0;
  }
  if (i < 0 || i >= count)
  {
    printf("%d\n", count);
    return 0;
  }
  printf("%s\n", scenarios[i].name);
  scenarios[i].fn();
  return failures != 0;
}
