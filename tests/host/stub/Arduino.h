#pragma once
#include <string>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>
#include <algorithm>
using std::isfinite; using std::max; using std::min;
typedef uint8_t byte; typedef bool boolean;
#define PROGMEM
#define pgm_read_byte(p) (*(p))
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define F(x) x
enum {D1=1,D2,D3,D4,D5,D6,D7};
extern uint64_t nowUs; extern int pins[20];
inline unsigned long millis(){return nowUs/1000;} inline unsigned long micros(){return nowUs;}
inline uint64_t micros64(){return nowUs;} inline long random(long n){return n-1;}
inline void delay(unsigned long m){nowUs+=m*1000ull;} inline void delayMicroseconds(unsigned u){nowUs+=u;}
inline void yield(){} inline void pinMode(int,int){} inline void digitalWrite(int p,int v){pins[p]=v;} inline int digitalRead(int p){return pins[p];}
#define constrain(a,l,h) ((a)<(l)?(l):((a)>(h)?(h):(a)))
inline long map(long x,long a,long b,long c,long d){long D=d-c,V=b-a,e=x-a;return (e*D+V/2)/V+c;}
#ifndef __APPLE__
inline size_t strlcpy_(char*d,const char*s,size_t n){size_t l=strlen(s);if(n){size_t c=l<n-1?l:n-1;memcpy(d,s,c);d[c]=0;}return l;}
#define strlcpy strlcpy_
#endif
struct String:std::string{ String(){} String(const char*s):std::string(s){} String(const std::string&s):std::string(s){}
 String(int v):std::string(std::to_string(v)){} String(long v):std::string(std::to_string(v)){} String(unsigned v):std::string(std::to_string(v)){} String(unsigned long v):std::string(std::to_string(v)){} String(unsigned long long v):std::string(std::to_string(v)){}
 String(float v){char b[40];snprintf(b,40,"%.2f",v);assign(b);}
 long toInt()const{return atol(c_str());} float toFloat()const{return atof(c_str());}
 void trim(){size_t a=find_first_not_of(" \t\r\n"),b=find_last_not_of(" \t\r\n"); if(a==npos)clear(); else assign(substr(a,b-a+1));}
 String&operator+=(char c){push_back(c);return*this;} };
inline String operator+(const String&a,const String&b){return String((const std::string&)a+(const std::string&)b);}
inline String operator+(const char*a,const String&b){return String(a+(const std::string&)b);}
inline String operator+(const String&a,const char*b){return String((const std::string&)a+b);}
struct SerialT{void begin(int){} template<class T>void println(T){} }; extern SerialT Serial;
struct ESPT{void restart(){throw 1;}}; extern ESPT ESP;
