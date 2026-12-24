#pragma once
#include "ESP8266WiFi.h"
struct Msg { std::string t, p; bool retained; };
extern std::vector<Msg> sent;
extern int connects;
extern bool brokerUp, lastUserNull, writeFails;
struct PubSubClient
{
  WiFiClient &client;
  std::string topic, payload;
  size_t expected = 0;
  int disconnects = 0;
  PubSubClient(WiFiClient &c) : client(c) {}
  void setServer(const char *, int) {}
  template <class F> void setCallback(F) {}
  void setSocketTimeout(int) {}
  bool connect(const char *, const char *user, const char *, const char *, int, bool, const char *)
  {
    connects++;
    lastUserNull = !user;
    return client.alive = brokerUp;
  }
  bool connected() { return client.alive; }
  std::function<void()> onLoop; // simulates a message received inside loop()
  bool loop()
  {
    if (onLoop)
    {
      auto f = onLoop;
      onLoop = nullptr;
      f();
    }
    return client.alive;
  }
  void disconnect() { client.alive = false; disconnects++; }
  void subscribe(const char *) {}
  bool publish(const char *t, const char *p, bool retained = false)
  {
    if (!client.alive)
      return false;
    sent.push_back({t, p, retained});
    return true;
  }
  bool beginPublish(const char *t, size_t length, bool)
  {
    topic = t;
    payload.clear();
    expected = length;
    return client.alive;
  }
  size_t write(const uint8_t *data, size_t n)
  {
    if (writeFails)
      return 0;
    payload.append((const char *)data, n);
    return n;
  }
  int endPublish()
  {
    if (payload.size() != expected)
      throw 2; // the length announced to the broker is wrong
    sent.push_back({topic, payload, true});
    return 1;
  }
};
