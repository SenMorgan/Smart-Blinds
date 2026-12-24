#pragma once
#include "Arduino.h"
extern bool wifiErased;
#define WFM_LABEL_BEFORE 1
extern int apStarts; extern std::string apPass;
extern std::map<std::string,std::string> portal; extern bool portalSave; extern std::string shown;
struct WiFiManagerParameter{std::string id,v;WiFiManagerParameter(const char*){}WiFiManagerParameter(const char*i,const char*,const char*d,int){id=i;v=d;}
void init(const char*i,const char*,const char*d,int,const char*,int){id=i;v=d;}const char*getValue(){return v.c_str();}};
struct WiFiManager{std::vector<WiFiManagerParameter*>p;void(*cb)()=0;void setSaveConfigCallback(void(*f)()){cb=f;}void addParameter(WiFiManagerParameter*x){p.push_back(x);}
void setDarkMode(bool){}void setScanDispPerc(bool){}void setHostname(const char*){}void setConfigPortalTimeout(int){}void setBreakAfterConfig(bool){}void stopConfigPortal(){}void resetSettings(){wifiErased=true;}
bool autoConnect(const char*,const char*pw=0){apStarts++;apPass=pw?pw:"";for(auto x:p)shown+=x->v+"|";if(portalSave){for(auto x:p)if(portal.count(x->id))x->v=portal[x->id];cb();}return true;}};
