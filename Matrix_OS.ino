#include <ArduinoJson.h>
#include <math.h>
#include <vector>
#include <deque>
#include "config.h"

#include "DisplayManager.h"
#include "NetworkManager.h"
#include "WordClockApp.h"
#include "TestPatternApp.h"
#include "SensorApp.h"
#include "TickerApp.h"
#include "PlasmaApp.h"
#include "RichText.h"
#include "StorageManager.h" 
#include "WebManager.h"     
#include "IconManager.h" 
#include "ConfigManager.h"
#include "WeatherApp.h"
#include "PongApp.h"

WeatherApp weatherApp;
PongApp appPong;

int pong_p1_dir = 0;
int pong_p2_dir = 0;
bool pong_p1_ready = false;
bool pong_p2_ready = false;
bool pong_start_trigger = false;

AppMode currentApp = WORDCLOCK;
int brightness = 150;
ConfigManager configManager;
DisplayManager display;
IconManager iconManager;
RichText richTextOverlay; 

WordClockApp appWordClock;
TestPatternApp appTestPattern;
SensorApp appSensors;
TickerApp appTicker;
PlasmaApp appPlasma;
StorageManager storage;
WebManager webServer;       

MatrixNetworkManager network(currentApp, brightness, display, appSensors, configManager);
bool isBooting = true;

// --- NEU: Globale Timer für das SysInfo Overlay (millis-Überlaufsicher) ---
bool sysInfoOverlayActive = false;
unsigned long sysInfoOverlayStartTime = 0;
unsigned long sysInfoOverlayDurationMs = 0;

void triggerSysInfo(int durationSec) {
    if (durationSec <= 0) {
        sysInfoOverlayActive = false;
        return;
    }
    sysInfoOverlayStartTime = millis();
    sysInfoOverlayDurationMs = (unsigned long)durationSec * 1000UL;
    sysInfoOverlayActive = true;
}

struct BootLogEntry { String text; uint16_t color; };
std::vector<BootLogEntry> bootLogs; 
int bootLogCounter = 1;

struct OverlayMessage { 
    OverlayType type; 
    String text; 
    int durationSec;
    String colorName; 
    int scrollSpeed; 
    bool isUrgent;
};

std::deque<OverlayMessage> overlayQueue;
bool isOverlayActive = false;
unsigned long overlayStartTime = 0;
unsigned long overlayDurationMs = 0;
OverlayMessage currentOverlay;
String overlayFormattedMsg;
const String overlayFontMedium = "Medium";

int overlayScrollX = 0;
unsigned long overlayLastScrollStep = 0;
int overlayTextWidth = 0;
int overlayBoxWidth = 0;
bool overlayIsScrolling = false;
int overlayBoxX = 0;
int overlayBoxY = 0;

const int frameDelay = 10;
float fadeVal = 1.0;
const float fadeStep = 0.1; 
AppMode displayedApp = WORDCLOCK;
bool wasOverlayActive = false;
bool wasDebugActive = false;

void queueOverlay(String msg, int durationSec, String colorName, int scrollSpeed) {
    if (currentApp == PONG || displayedApp == PONG) return; 
    Serial.print(F("Overlay Queued: "));
    Serial.println(msg);
    if (overlayQueue.size() < 5) overlayQueue.push_back({OVL_TEXT, msg, durationSec, colorName, scrollSpeed, false});
}

void forceOverlay(String msg, int durationSec, String colorName) {
    overlayQueue.clear();
    isOverlayActive = false;
    overlayQueue.push_back({OVL_TEXT, msg, durationSec, colorName, 0, true});
}

void queueAnimation(OverlayType animType, int durationSec) {
    if (currentApp == PONG || displayedApp == PONG) return; 
    Serial.println(F("Animation Queued"));
    if (overlayQueue.size() < 5) overlayQueue.push_back({animType, "", durationSec, "", 0, false});
}

void status(const String& msg, uint16_t color = 0xFFFF) {
  Serial.print(F("[STATUS] ")); Serial.println(msg);
  if (isBooting) {
      char buf[64]; snprintf(buf, sizeof(buf), "%02d %s", bootLogCounter++, msg.c_str());
      bootLogs.push_back({String(buf), color});
      if (bootLogs.size() > 8) bootLogs.erase(bootLogs.begin());
      
      display.clear(); 
      display.setAppFade(1.0);
      display.setTextSize(1); 
      display.setFont(NULL); 
      
      int y = 0;
      for (const auto& entry : bootLogs) {
        display.setTextColor(display.color565(100, 100, 100)); 
        display.setCursor(2, y);
        display.print(entry.text.substring(0, 3)); 
        display.setTextColor(entry.color); 
        display.setCursor(20, y); 
        display.print(entry.text.substring(3)); 
        y += 8; 
      }
      display.show(); 
      delay(50);
  }
}

void processAndDrawOverlay(DisplayManager& display) {
    unsigned long now = millis();
    if (isOverlayActive) { 
        if (now - overlayStartTime >= overlayDurationMs) isOverlayActive = false;
    }
    
    if (!isOverlayActive && !overlayQueue.empty()) {
        currentOverlay = overlayQueue.front();
        overlayQueue.pop_front();
        isOverlayActive = true; 
        overlayStartTime = now; 
        overlayDurationMs = (currentOverlay.durationSec > 0) ? ((unsigned long)currentOverlay.durationSec * 1000UL) : 1000UL;
        if (currentOverlay.type == OVL_TEXT) {
            Serial.print(F("Overlay Started: "));
            Serial.println(currentOverlay.text);

            overlayFormattedMsg = "";
            overlayFormattedMsg.reserve(currentOverlay.colorName.length() + currentOverlay.text.length() + 4);
            overlayFormattedMsg += "{c:";
            overlayFormattedMsg += currentOverlay.colorName;
            overlayFormattedMsg += "}";
            overlayFormattedMsg += currentOverlay.text;

            overlayTextWidth = richTextOverlay.getTextWidth(display, overlayFormattedMsg, overlayFontMedium);
            
            int boxH = 34;
            overlayBoxWidth = 104; 
            overlayIsScrolling = false;
            if (overlayTextWidth > (overlayBoxWidth - 10)) { 
                overlayBoxWidth = M_WIDTH;
                overlayIsScrolling = true; 
            }
            
            overlayBoxX = (M_WIDTH - overlayBoxWidth) / 2;
            overlayBoxY = (M_HEIGHT - boxH) / 2;
            overlayScrollX = overlayBoxX + overlayBoxWidth;
            overlayLastScrollStep = now;
        }
    }
    
    if (isOverlayActive) {
        if (currentOverlay.type == OVL_TEXT) {
            int boxH = 34;

            display.dimRect(overlayBoxX, overlayBoxY, overlayBoxWidth, boxH); 
            
            uint16_t borderColor = display.color565(80, 80, 80);
            if (currentOverlay.isUrgent) borderColor = display.color565(255, 100, 0);
            display.drawRect(overlayBoxX, overlayBoxY, overlayBoxWidth, boxH, borderColor);
            int textY = overlayBoxY + (boxH / 2) + 5;
            
            if (!overlayIsScrolling) { 
                richTextOverlay.drawCentered(display, textY, overlayFormattedMsg, overlayFontMedium);
            } else {
                int speed = currentOverlay.scrollSpeed;
                if (speed < 1) speed = 30; 
                unsigned long stepDelay = 1000UL / speed;
                if (now - overlayLastScrollStep >= stepDelay) {
                    overlayScrollX--;
                    overlayLastScrollStep = now;
                    int startX = overlayBoxX + overlayBoxWidth;
                    int totalDist = overlayBoxWidth + overlayTextWidth + 20;
                    if (overlayScrollX < (startX - totalDist)) overlayScrollX = startX;
                }
                richTextOverlay.drawString(display, overlayScrollX, textY, overlayFormattedMsg, overlayFontMedium);
            }
            
            unsigned long elapsed = now - overlayStartTime;
            if (overlayDurationMs > 0 && elapsed < overlayDurationMs) {
                unsigned long remaining = overlayDurationMs - elapsed;
                int barWidth = map((long)remaining, 0L, (long)overlayDurationMs, 0, overlayBoxWidth - 2);
                display.drawFastHLine(overlayBoxX + 1, overlayBoxY + boxH - 2, barWidth, display.color565(200, 200, 200));
            }
        } 
        else if (currentOverlay.type == OVL_ANIM_GHOST) {
            display.dimRect(0, 0, M_WIDTH, M_HEIGHT);
            unsigned long elapsed = now - overlayStartTime;
            unsigned long totalDur = overlayDurationMs;
            int eyeBright = 255;
            
            if (elapsed < 300) {
                eyeBright = map((long)elapsed, 0L, 300L, 0, 255);
            } else if (totalDur > 300 && elapsed > totalDur - 300) {
                long timeLeft = (elapsed < totalDur) ? (long)(totalDur - elapsed) : 0L;
                eyeBright = map(timeLeft, 0L, 300L, 0, 255);
            }
            
            eyeBright = constrain(eyeBright, 0, 255);
            uint16_t eyeColor = display.color565(eyeBright, eyeBright, eyeBright);
            
            int leftEyeX = M_WIDTH / 2 - 14;
            int rightEyeX = M_WIDTH / 2 + 14;
            int eyeY = M_HEIGHT / 2 - 2;
            
            int pupilleOffsetX = 0;
            bool isBlinking = false;
            
            if (elapsed >= 600 && elapsed < 1300) pupilleOffsetX = -4;
            else if (elapsed >= 1300 && elapsed < 2000) pupilleOffsetX = 4;
            else if (elapsed >= 2000 && elapsed < 2200) isBlinking = true;
            
            if (!isBlinking) {
                display.fillEllipse(leftEyeX, eyeY, 6, 10, eyeColor);
                display.fillEllipse(rightEyeX, eyeY, 6, 10, eyeColor);
                display.fillCircle(leftEyeX + pupilleOffsetX, eyeY, 2, 0x0000);
                display.fillCircle(rightEyeX + pupilleOffsetX, eyeY, 2, 0x0000);
            } else {
                display.drawFastHLine(leftEyeX - 5, eyeY, 11, eyeColor);
                display.drawFastHLine(rightEyeX - 5, eyeY, 11, eyeColor);
            }
        }
    }
}

void drawDebugOverlay(DisplayManager& display);

void setup() {
  Serial.begin(115200);
  if (!display.begin()) while(1);
  
  status("Check Storage...", display.color565(255, 255, 255));
  bool fsMounted = storage.begin();
  
  if (!fsMounted) { 
      status("Storage Fail!", display.color565(255, 0, 0)); 
      delay(1000);
  } else { 
      status("Load Config...", display.color565(255, 255, 0)); 
      configManager.begin();
      if (configManager.autoMode.enabled) currentApp = AUTO;
      brightness = configManager.system.startup_brightness; 
      status("Load Icons...", display.color565(255, 255, 0));
      iconManager.begin();
  }
  
  status("Connect WiFi...", display.color565(255, 255, 255));
  network.begin(); 
  
  int retryCounter = 0;
  while(!network.isConnected()) {
      delay(500); 
      retryCounter++;
      if (retryCounter > 20) { 
          status("Retry WiFi...", display.color565(255, 100, 0));
          WiFi.disconnect(); 
          delay(100); 
          network.begin(); 
          retryCounter = 0;
      }
  }
  
  status("I:" + network.getIp(), display.color565(0, 255, 0)); 
  delay(1000);
  
  status("Start WebSrv...", display.color565(200, 200, 255)); 
  webServer.begin(); 
  
  status("Wait for Time...", display.color565(255, 165, 0)); 
  network.tryInitServices();
  
  int ntpRetryCount = 0;
  while(!network.isTimeSynced()) { 
      network.loop(); 
      delay(50); 
      if(ntpRetryCount++ > 40) break;
  } 
  
  weatherApp.setup();
  status("Start in 3s", display.color565(0, 255, 0));
  delay(3000); 
  
  isBooting = false;
  bootLogs.clear();
  bootLogs.shrink_to_fit();
}

unsigned long lastDebugTick = 0;
static bool wasDisplayOff = false;

void loop() {
    unsigned long now = millis();
    
    if (now - lastDebugTick > 2000) {
        Serial.print(F("Tick: "));
        Serial.print(now / 1000);
        Serial.print(F(" | IP: ")); Serial.print(WiFi.localIP()); 
        Serial.print(F(" | Heap: ")); Serial.println(ESP.getFreeHeap());
        lastDebugTick = now;
    }

    network.loop(); 
    webServer.handle();
    
    static unsigned long lastFrameTime = 0;
    if (now - lastFrameTime >= frameDelay) {
        lastFrameTime = now;
        
        display.setBrightness(brightness);
        
        auto getAppModeByName = [](const String& name) -> AppMode {
            if (name.equalsIgnoreCase("wordclock")) return WORDCLOCK;
            if (name.equalsIgnoreCase("sensors")) return SENSORS;
            if (name.equalsIgnoreCase("testpattern")) return TESTPATTERN;
            if (name.equalsIgnoreCase("ticker")) return TICKER;
            if (name.equalsIgnoreCase("plasma")) return PLASMA;
            if (name.equalsIgnoreCase("weather")) return WEATHER;
            if (name.equalsIgnoreCase("pong")) return PONG;
            return OFF;
        };
        
        auto getAppInstance = [](AppMode mode) -> App* {
            if (mode == WORDCLOCK) return &appWordClock;
            if (mode == SENSORS) return &appSensors;
            if (mode == TESTPATTERN) return &appTestPattern;
            if (mode == TICKER) return &appTicker;
            if (mode == PLASMA) return &appPlasma;
            if (mode == WEATHER) return &weatherApp;
            if (mode == PONG) return &appPong;
            return nullptr;
        };
        
        AppMode targetApp = currentApp;
        static int autoAppIndex = 0;
        static unsigned long autoAppFallbackTimer = 0;

        static bool firstRun = true;
        if (firstRun) {
            firstRun = false;
            autoAppFallbackTimer = millis();
            App* firstApp = getAppInstance(displayedApp);
            if (firstApp) firstApp->onActive();
        }

        if (currentApp == AUTO) {
            if (configManager.autoMode.apps.empty()) {
                targetApp = WORDCLOCK;
            } else {
                if (autoAppIndex >= configManager.autoMode.apps.size()) autoAppIndex = 0;
                targetApp = getAppModeByName(configManager.autoMode.apps[autoAppIndex]);
                
                App* runningApp = getAppInstance(displayedApp);
                unsigned long activeTime = millis() - autoAppFallbackTimer;
                
                static unsigned long lastPrioScan = 0;
                static float currentDurationMultiplier = 1.0;
                
                if (millis() - lastPrioScan > 1000) {
                    lastPrioScan = millis();
                    int highestSystemPrio = 3;
                    
                    for (const String& appName : configManager.autoMode.apps) {
                        App* app = getAppInstance(getAppModeByName(appName));
                        if (app) {
                            int p = app->getPriority();
                            if (p < highestSystemPrio) highestSystemPrio = p;
                        }
                    }
                    
                    if (highestSystemPrio == 1) currentDurationMultiplier = 0.4;
                    else if (highestSystemPrio == 2) currentDurationMultiplier = 0.6;
                    else currentDurationMultiplier = 1.0;
                }
                
                bool ready = false;
                if (runningApp) ready = runningApp->isReadyToSwitch(currentDurationMultiplier);
                if (activeTime > 120000) ready = true;
                
                if (ready && fadeVal >= 1.0 && displayedApp == targetApp) {
                    autoAppIndex++;
                    if (autoAppIndex >= configManager.autoMode.apps.size()) autoAppIndex = 0;
                    targetApp = getAppModeByName(configManager.autoMode.apps[autoAppIndex]);
                }
            }
        }

        bool appChanged = false;
        bool isFading = false;
        
        if (displayedApp != targetApp) {
            fadeVal -= fadeStep;
            isFading = true; 
            if (fadeVal <= 0.0) { 
                fadeVal = 0.0;
                displayedApp = targetApp; 
                appChanged = true;
                
                autoAppFallbackTimer = millis(); 
                App* newApp = getAppInstance(displayedApp);
                if (newApp) newApp->onActive();
            }
        } else { 
            if (fadeVal < 1.0) { 
                fadeVal += fadeStep;
                isFading = true; 
                if (fadeVal >= 1.0) {
                    fadeVal = 1.0;
                }
            } else {
                isFading = false;
            }
        }
        display.setAppFade(fadeVal);
        
        if (brightness > 0) {
             bool justTurnedOn = wasDisplayOff;
             wasDisplayOff = false;

             if (sysInfoOverlayActive && (now - sysInfoOverlayStartTime >= sysInfoOverlayDurationMs)) {
                 sysInfoOverlayActive = false;
             }
             bool showDebug = configManager.system.show_debug_overlay || sysInfoOverlayActive;
             bool debugJustStarted = (!wasDebugActive && showDebug);
             bool debugJustEnded = (wasDebugActive && !showDebug);

             bool overlayPending = !overlayQueue.empty();
             
             bool forceRedraw = appChanged || isOverlayActive || overlayPending || (wasOverlayActive && !isOverlayActive) ||
                                debugJustEnded || justTurnedOn || isFading;
             
             bool screenUpdated = false;
             switch(displayedApp) {
               case WORDCLOCK:   screenUpdated = appWordClock.draw(display, forceRedraw); break;
               case SENSORS:     screenUpdated = appSensors.draw(display, forceRedraw); break;
               case TESTPATTERN: screenUpdated = appTestPattern.draw(display, forceRedraw); break;
               case TICKER:      screenUpdated = appTicker.draw(display, forceRedraw); break;
               case PLASMA:      screenUpdated = appPlasma.draw(display, forceRedraw); break;
               case WEATHER:     screenUpdated = weatherApp.draw(display, forceRedraw); break;
               case PONG:        screenUpdated = appPong.draw(display, forceRedraw); break;
               case OFF:
                   if (forceRedraw) {
                       display.clear();
                       screenUpdated = true;
                   }
                   break;
             }
             
             if (isOverlayActive || overlayPending) { 
                 display.setAppFade(1.0);
                 processAndDrawOverlay(display);
                 if (isOverlayActive) screenUpdated = true;
             }
             
             // --- NEU: Zeigt Overlay, wenn config.json es sagt ODER der MQTT Timer noch läuft ---
             if (showDebug) {
                 static unsigned long lastDebugRedraw = 0;
                 if (debugJustStarted || (now - lastDebugRedraw >= 1000)) {
                     screenUpdated = true;
                     lastDebugRedraw = now;
                 }
                 if (screenUpdated || forceRedraw) {
                     display.setAppFade(1.0);
                     drawDebugOverlay(display);
                     screenUpdated = true; 
                 }
             }

             if (screenUpdated) display.show();
             wasOverlayActive = isOverlayActive;
             wasDebugActive = showDebug;
        } else { 
             if (!wasDisplayOff) {
                 wasDisplayOff = true;
                 wasDebugActive = false;
                 display.clear();
                 display.show();
             }
        }
    }
    delay(1);
} 

// --- NEU: Erweitertes und platzsparendes Gesundheits-Overlay ---
void drawDebugOverlay(DisplayManager& display) {
    uint32_t freeHeap = ESP.getFreeHeap() / 1024;
    uint32_t minHeap = ESP.getMinFreeHeap() / 1024; 
    uint32_t freePsram = ESP.getFreePsram() / 1024;
    float temp = temperatureRead();
    long rssi = WiFi.RSSI();
    unsigned long upSecs = millis() / 1000;
    int h = upSecs / 3600;
    int m = (upSecs % 3600) / 60;
    
    display.setTextSize(1);
    display.setFont(NULL);
    
    // Schwarzer Kasten, Höhe auf 25 Pixel reduziert (da IP fehlt)
    display.fillRect(0, 0, M_WIDTH, 25, display.color565(0, 0, 0));
    
    // --- SPALTE 1 (Links): Speicher & WiFi ---
    display.setCursor(1, 1);
    display.setTextColor(display.color565(255, 255, 0));
    display.print(F("H:")); display.print(freeHeap);
    
    display.setCursor(1, 9);
    display.setTextColor(display.color565(0, 255, 255));
    display.print(F("P:")); display.print(freePsram);

    display.setCursor(1, 17);
    display.setTextColor(display.color565(100, 255, 100));
    display.print(F("W:")); display.print(rssi);

    // --- SPALTE 2 (Rechts): Gesundheit & Uptime (5 Pixel weiter nach rechts) ---
    display.setCursor(38, 1);
    display.setTextColor(display.color565(255, 150, 0));
    display.print(F("M:")); display.print(minHeap);
    
    display.setCursor(38, 9);
    display.setTextColor(display.color565(255, 100, 100));
    display.print(F("T:")); display.print((int)temp); display.print(F("C"));
    
    display.setCursor(38, 17);
    display.setTextColor(display.color565(200, 200, 200));
    display.print(h); display.print(F("h")); display.print(m); display.print(F("m"));
}