#pragma once
#include <string>
struct OTAT{int n=0;bool begun=false;std::string password;void handle(){n++;}void setHostname(const char*){}void setPassword(const char*p){password=p;}template<class F>void onStart(F){}template<class F>void onProgress(F){}template<class F>void onEnd(F){}void begin(){begun=true;}}; extern OTAT ArduinoOTA;
