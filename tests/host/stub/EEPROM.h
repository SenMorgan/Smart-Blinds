#pragma once
#include "Arduino.h"
extern uint8_t flashMem[512];
struct EET{uint8_t b[512];int commits=0;void begin(int){memcpy(b,flashMem,512);}void write(int i,uint8_t v){b[i]=v;}
template<class X>void get(int,X&x){memcpy((void*)&x,b,sizeof x);}template<class X>void put(int,const X&x){memcpy(b,(const void*)&x,sizeof x);}
bool commit(){memcpy(flashMem,b,512);commits++;return true;}}; extern EET EEPROM;
