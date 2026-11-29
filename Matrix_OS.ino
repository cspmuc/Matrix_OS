#include <ArduinoJson.h>
#include <math.h>
#include <vector>
#include <deque>
#include <esp_heap_caps.h>
#include <esp_wifi.h>
#include "qrcode.h"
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

struct BootLogEntry { String text; uint16_t color; };
std::vector<BootLogEntry> bootLogs; 
int bootLogCounter = 1;

// --- Standard-Vorlage für /config.json im Flash (falls LittleFS frisch formatiert wurde) ---
const char DEFAULT_CONFIG_JSON[] PROGMEM = R"rawliteral({
  "network": {
    "hostname": "MatrixOS",
    "wifi_ssid": "DEIN_WLAN",
    "wifi_pass": "DEIN_PASSWORT",
    "use_static_ip": false,
    "static_ip": "192.168.178.222",
    "static_subnet": "255.255.255.0",
    "static_gateway": "192.168.178.1",
    "static_dns": "192.168.178.1"
  },
  "mqtt": {
    "server": "192.168.178.222",
    "port": 1883,
    "user": "",
    "pass": ""
  },
  "time": {
    "ntp_server": "pool.ntp.org",
    "timezone": "CET-1CEST,M3.5.0/02:00:00,M10.5.0/03:00:00"
  },
  "system": {
    "ota_password": "otaflash",
    "startup_brightness": 150,
    "show_debug_overlay": false
  },
  "auto": {
    "enabled": true,
    "wordclock_duration_sec": 20,
    "apps": ["wordclock", "sensors", "weather", "plasma"]
  }
}
)rawliteral";

// --- Event-Flag & temporärer PSRAM-Zeiger für den AP-Setup-Modus ---
static volatile bool apEvApStart = false;

static constexpr int AP_QR_MAX_SIZE = 37;
static uint8_t* apQrMatrix = nullptr;
static int apQrSize = 0;
static int apTextX = 4;

static void apWifiEventHandler(WiFiEvent_t event, WiFiEventInfo_t info) {
    (void)info;
    switch (event) {
        case ARDUINO_EVENT_WIFI_AP_START:
            apEvApStart = true;
            Serial.println(F("[WiFi Evt] AP_START"));
            break;
        case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
            Serial.println(F("[WiFi Evt] AP_STACONNECTED"));
            break;
        case ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED:
            Serial.println(F("[WiFi Evt] AP_STAIPASSIGNED"));
            break;
        case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
            Serial.println(F("[WiFi Evt] AP_STADISCONNECTED"));
            break;
        default:
            break;
    }
}

static bool waitForApEvent(volatile bool& flag, unsigned long timeoutMs) {
    unsigned long start = millis();
    while (!flag && (millis() - start < timeoutMs)) {
        delay(10);
    }
    return flag;
}

static void apStatus(const String& msg, uint16_t color = 0xFFFF) {
    Serial.print(F("[AP] "));
    Serial.println(msg);

    bootLogs.push_back({msg, color});
    if (bootLogs.size() > 8) bootLogs.erase(bootLogs.begin());

    display.setAppFade(1.0);
    display.clear();
    display.setFont(NULL);
    display.setTextSize(1);

    int y = 0;
    for (const auto& entry : bootLogs) {
        display.setTextColor(entry.color);
        display.setCursor(1, y);
        display.print(entry.text);
        y += 8;
    }
    display.show();
}

static void apQrCallback(esp_qrcode_handle_t qrcode) {
    if (!apQrMatrix) {
        apQrSize = 0;
        return;
    }
    apQrSize = esp_qrcode_get_size(qrcode);
    if (apQrSize > AP_QR_MAX_SIZE) apQrSize = AP_QR_MAX_SIZE;
    for (int y = 0; y < apQrSize; y++) {
        for (int x = 0; x < apQrSize; x++) {
            apQrMatrix[y * AP_QR_MAX_SIZE + x] = esp_qrcode_get_module(qrcode, x, y) ? 1 : 0;
        }
    }
}

void updateApHttpCounter(uint32_t httpCount) {
    display.setAppFade(1.0);
    display.fillRect(apTextX, 28, M_WIDTH - apTextX, 8, 0x0000);
    display.setFont(NULL);
    display.setTextSize(1);
    display.setCursor(apTextX, 28);
    display.setTextColor(display.color565(140, 140, 140));
    display.print(F("HTTP:"));
    display.setTextColor(httpCount > 0 ? display.color565(255, 210, 0) : display.color565(120, 120, 120));
    display.print(httpCount);
    display.show();
}

void drawApSetupScreen(bool clientConnected, int apChannel, int txDbm, uint32_t httpCount = 0) {
    const char* qrPayload = clientConnected
        ? "http://192.168.4.1/editor?file=/config.json"
        : "WIFI:T:WPA;S:MOSS;P:matrixos;;";

    apQrSize = 0;
    apQrMatrix = (uint8_t*)heap_caps_malloc(AP_QR_MAX_SIZE * AP_QR_MAX_SIZE, MALLOC_CAP_SPIRAM);
    if (apQrMatrix) {
        esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
        cfg.display_func = apQrCallback;
        esp_qrcode_generate(&cfg, qrPayload);
    }

    display.setAppFade(1.0);
    display.clear();

    apTextX = 4;
    if (apQrSize > 0 && apQrMatrix) {
        // Exakt 1:1 pixelgenau (1 LED = 1 QR-Modul) für zuverlässiges Scannen auf der Matrix
        const int border = 3;
        int offsetX = 5;
        int offsetY = (M_HEIGHT - apQrSize) / 2;

        display.fillRect(offsetX - border, offsetY - border, apQrSize + (border * 2), apQrSize + (border * 2), 0xFFFF);

        for (int y = 0; y < apQrSize; y++) {
            for (int x = 0; x < apQrSize; x++) {
                if (apQrMatrix[y * AP_QR_MAX_SIZE + x]) {
                    display.drawPixel(offsetX + x, offsetY + y, 0x0000);
                }
            }
        }
        apTextX = offsetX + apQrSize + border + 5;
    }

    if (apQrMatrix) {
        heap_caps_free(apQrMatrix);
        apQrMatrix = nullptr;
    }

    display.setFont(NULL);
    display.setTextSize(1);

    if (!clientConnected) {
        display.setTextColor(display.color565(0, 220, 255));
        display.setCursor(apTextX, 3);
        display.print(F("AP CH")); display.print(apChannel);
        display.print(F(" ")); display.print(txDbm); display.print(F("dB"));

        display.setTextColor(display.color565(140, 140, 140));
        display.setCursor(apTextX, 16);
        display.print(F("SSID:"));
        display.setTextColor(display.color565(255, 255, 255));
        display.print(F("MOSS"));

        display.setTextColor(display.color565(140, 140, 140));
        display.setCursor(apTextX, 29);
        display.print(F("PASS:"));
        display.setTextColor(display.color565(255, 210, 0));
        display.setCursor(apTextX, 39);
        display.print(F("matrixos"));

        display.setTextColor(display.color565(90, 90, 90));
        display.setCursor(apTextX, 55);
        display.print(F("DN:Reboot"));
    } else {
        display.setTextColor(display.color565(0, 255, 100));
        display.setCursor(apTextX, 3);
        display.print(F("ONLINE CH")); display.print(apChannel);

        display.setTextColor(display.color565(0, 220, 255));
        display.setCursor(apTextX, 15);
        display.print(F("192.168.4.1"));

        display.setCursor(apTextX, 28);
        display.setTextColor(display.color565(140, 140, 140));
        display.print(F("HTTP:"));
        display.setTextColor(httpCount > 0 ? display.color565(255, 210, 0) : display.color565(120, 120, 120));
        display.print(httpCount);

        display.setTextColor(display.color565(255, 255, 255));
        display.setCursor(apTextX, 41);
        display.print(F("QR:Config"));

        display.setTextColor(display.color565(90, 90, 90));
        display.setCursor(apTextX, 55);
        display.print(F("DN:Reboot"));
    }

    display.show();
}

bool waitForApButton(unsigned long windowMs) {
    unsigned long start = millis();
    int lastBarW = -1;

    while (millis() - start < windowMs) {
        if (digitalRead(BTN_UP_PIN) == LOW) {
            delay(30);
            if (digitalRead(BTN_UP_PIN) == LOW) {
                return true;
            }
        }

        unsigned long elapsed = millis() - start;
        unsigned long remaining = (elapsed < windowMs) ? (windowMs - elapsed) : 0UL;
        int barW = map((long)remaining, 0L, (long)windowMs, 0, 98);

        if (barW != lastBarW) {
            lastBarW = barW;
            display.setAppFade(1.0);
            display.clear();
            display.setFont(NULL);
            display.setTextSize(1);
            display.setTextColor(display.color565(255, 210, 0));
            display.setCursor(19, 20);
            display.print(F("Press UP for AP"));

            display.drawRect(14, 36, 100, 8, display.color565(100, 100, 100));
            if (barW > 0) {
                display.fillRect(15, 37, barW, 6, display.color565(0, 220, 255));
            }
            display.show();
        }
        delay(20);
    }
    return false;
}

static void apHaltWaitReboot(const char* errLine) {
    apStatus(errLine, display.color565(255, 40, 40));
    apStatus("Press DOWN->Reboot", display.color565(255, 165, 0));
    while (true) {
        if (digitalRead(BTN_DOWN_PIN) == LOW) {
            delay(50);
            if (digitalRead(BTN_DOWN_PIN) == LOW) ESP.restart();
        }
        delay(20);
    }
}

void runApSetupMode(bool fsMounted) {
    isBooting = false;
    bootLogs.clear();

    // Reduzierte Helligkeit für sauberen 1:1-QR-Scan ohne Überstrahlen
    display.setBrightness(90);
    display.setAppFade(1.0);

    // Event-Handler strikt VOR der ersten Wi-Fi-Initialisierung registrieren
    WiFi.onEvent(apWifiEventHandler);

    // Falls LittleFS frisch formatiert wurde: Initiale /config.json anlegen
    if (fsMounted && !LittleFS.exists("/config.json")) {
        File f = LittleFS.open("/config.json", "w");
        if (f) {
            f.print(FPSTR(DEFAULT_CONFIG_JSON));
            f.close();
            apStatus("Default config OK", display.color565(0, 255, 100));
        }
    }

    // Direkter SoftAP-Start ohne vorherigen STA-Scan (vermeidet Arduino-ESP32 3.3.x STA->AP Bug)
    const int targetChannel = 6;
    apEvApStart = false;
    WiFi.persistent(false);

    apStatus("1.AP mode init...", display.color565(0, 220, 255));
    if (!WiFi.mode(WIFI_AP)) {
        apHaltWaitReboot("ERR: WiFi.mode(AP)");
    }

    apStatus("2.SoftAP CH6...", display.color565(0, 220, 255));
    if (!WiFi.softAP("MOSS", "matrixos", targetChannel, 0, 4)) {
        apHaltWaitReboot("ERR: softAP() FAIL");
    }

    if (!waitForApEvent(apEvApStart, 3000UL)) {
        apHaltWaitReboot("ERR: AP_START TMO");
    }

    // Nach AP_START: Power-Save aus, 15 dBm (MatrixPortal-S3-Empfehlung, vermeidet 20dBm-Verzerrung)
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_wifi_set_max_tx_power(60); // 60 * 0.25 dBm = 15.0 dBm

    int8_t actualTxRaw = 0;
    esp_wifi_get_max_tx_power(&actualTxRaw);
    int actualTxDbm = actualTxRaw / 4;

    wifi_config_t actualCfg;
    memset(&actualCfg, 0, sizeof(actualCfg));
    int actualChannel = targetChannel;
    if (esp_wifi_get_config(WIFI_IF_AP, &actualCfg) == ESP_OK && actualCfg.ap.channel > 0) {
        actualChannel = actualCfg.ap.channel;
    }

    char txBuf[22];
    snprintf(txBuf, sizeof(txBuf), "3.TX:%d.%ddB CH%d",
             actualTxRaw / 4,
             (actualTxRaw % 4) * 25 / 10,
             actualChannel);
    apStatus(txBuf, display.color565(0, 255, 100));

    // SoftAP-IP abwarten (Standard 192.168.4.1 ohne redundanten DHCP-Neustart)
    IPAddress expectedIP(192, 168, 4, 1);
    IPAddress apIP(0, 0, 0, 0);
    unsigned long ipStart = millis();
    while (millis() - ipStart < 3000UL) {
        apIP = WiFi.softAPIP();
        if (apIP != IPAddress(0, 0, 0, 0)) break;
        delay(20);
    }

    if (apIP != expectedIP) {
        IPAddress apMask(255, 255, 255, 0);
        WiFi.softAPConfig(expectedIP, expectedIP, apMask);
        ipStart = millis();
        while (millis() - ipStart < 3000UL) {
            apIP = WiFi.softAPIP();
            if (apIP == expectedIP) break;
            delay(20);
        }
    }

    if (apIP == IPAddress(0, 0, 0, 0)) {
        apHaltWaitReboot("ERR: No AP IP!");
    }
    apStatus("4.IP:" + apIP.toString(), display.color565(0, 255, 100));

    webServer.setApSetupMode(true);
    webServer.begin();
    apStatus("5.WebSrv READY", display.color565(0, 255, 100));

    // Kurze Lesepause (1,5 s) für Status-Log
    unsigned long pauseStart = millis();
    while (millis() - pauseStart < 1500UL) {
        webServer.handle();
        if (digitalRead(BTN_DOWN_PIN) == LOW) {
            delay(50);
            if (digitalRead(BTN_DOWN_PIN) == LOW) ESP.restart();
        }
        delay(10);
    }

    bootLogs.clear();
    bootLogs.shrink_to_fit();

    bool lastClientConnected = (WiFi.softAPgetStationNum() > 0);
    uint32_t lastHttpCount = webServer.getApHttpCount();
    drawApSetupScreen(lastClientConnected, actualChannel, actualTxDbm, lastHttpCount);

    unsigned long lastCheck = 0;
    while (true) {
        webServer.handle();

        unsigned long now = millis();
        if (now - lastCheck >= 250UL) {
            lastCheck = now;
            bool clientConnected = (WiFi.softAPgetStationNum() > 0);
            uint32_t httpCount = webServer.getApHttpCount();
            if (clientConnected != lastClientConnected) {
                lastClientConnected = clientConnected;
                lastHttpCount = httpCount;
                drawApSetupScreen(clientConnected, actualChannel, actualTxDbm, httpCount);
            } else if (clientConnected && httpCount != lastHttpCount) {
                lastHttpCount = httpCount;
                updateApHttpCounter(httpCount);
            }
        }

        // Notausgang: DOWN-Button startet ESP32 neu
        if (digitalRead(BTN_DOWN_PIN) == LOW) {
            delay(50);
            if (digitalRead(BTN_DOWN_PIN) == LOW) {
                display.clear();
                display.setFont(NULL);
                display.setTextSize(1);
                display.setTextColor(display.color565(255, 165, 0));
                display.setCursor(34, 28);
                display.print(F("Rebooting..."));
                display.show();
                delay(300);
                ESP.restart();
            }
        }

        delay(1);
    }
}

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
  pinMode(BTN_UP_PIN, INPUT_PULLUP);
  pinMode(BTN_DOWN_PIN, INPUT_PULLUP);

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

  // 3-Sekunden-Fenster für den Setup-AP-Modus (UP-Button)
  if (waitForApButton(3000UL)) {
      runApSetupMode(fsMounted);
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