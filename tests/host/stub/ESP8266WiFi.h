#pragma once
#include "Arduino.h"
#define WL_CONNECTED 3
struct WiFiT{int st=3,rssi=-50;int status(){return st;}int RSSI(){return rssi;}}; extern WiFiT WiFi;
struct WiFiClient{bool alive=false;int stops=0;void setTimeout(int){}void stop(){alive=false;stops++;}};
