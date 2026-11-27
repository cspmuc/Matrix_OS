#pragma once
#include <WiFi.h>
#include <ESPmDNS.h>      
#include <ArduinoOTA.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "config.h"
#include "ConfigManager.h" 
#include "DisplayManager.h"
#include "SensorApp.h" 
#include <time.h> 
#include <esp_heap_caps.h> 
#include "WeatherApp.h" 

extern void status(const String& msg, uint16_t color);
extern void queueOverlay(String msg, int durationSec, String colorName, int scrollSpeed);
extern void forceOverlay(String msg, int durationSec, String colorName);
extern void queueAnimation(OverlayType animType, int durationSec); 
// --- NEU: Globale Funktion für den MQTT Timer ---
extern void triggerSysInfo(int durationSec);

extern WeatherApp weatherApp;

#ifndef SPIRAM_ALLOCATOR_DEFINED
#define SPIRAM_ALLOCATOR_DEFINED
struct SpiRamAllocator {
  void* allocate(size_t size) { return heap_caps_malloc(size, MALLOC_CAP_SPIRAM); }
  void deallocate(void* pointer) { heap_caps_free(pointer); }
  void* reallocate(void* ptr, size_t new_size) { return heap_caps_realloc(ptr, new_size, MALLOC_CAP_SPIRAM); }
};
using SpiRamJsonDocument = BasicJsonDocument<SpiRamAllocator>;
#endif

class MatrixNetworkManager {
private:
    WiFiClient espClient;
    PubSubClient client;
    
    AppMode& currentAppRef;
    int& brightnessRef;
    DisplayManager& displayRef;
    SensorApp& sensorAppRef; 
    ConfigManager& conf; 

    static MatrixNetworkManager* instance;
    
    bool otaInitialized = false;
    bool timeInitialized = false;
    bool timeSynced = false;
    bool mqttInitialized = false;
    
    unsigned long lastWifiCheck = 0;
    unsigned long lastMqttRetry = 0;
    unsigned long lastTimeCheck = 0;
    int lastSavedBrightness = 150; 

    void handleMqttMessage(char* topic, byte* payload, unsigned int length) {
        // Einfache Text-Kommandos direkt ohne JSON-Allokation und ohne Heap-Strings verarbeiten
        if (strcmp(topic, "matrix/cmd/power") == 0) {
            if (length == 3 && strncmp((const char*)payload, "OFF", 3) == 0) {
                if (brightnessRef > 0) lastSavedBrightness = brightnessRef; 
                brightnessRef = 0;
            }
            else if (length == 2 && strncmp((const char*)payload, "ON", 2) == 0 && brightnessRef == 0) {
                brightnessRef = (lastSavedBrightness > 0) ? lastSavedBrightness : conf.system.startup_brightness;
            }
            publishState();
            return;
        }

        SpiRamJsonDocument* doc = new SpiRamJsonDocument(8192);
        DeserializationError error = deserializeJson(*doc, payload, length);
        
        if (error) {
             // --- NEU: Trigger via purem Text-Payload ---
             if (strcmp(topic, "matrix/cmd/sysinfo") == 0) {
                 triggerSysInfo(300); // 5 Minuten Fallback
                 Serial.println(F("MQTT: SysInfo Overlay triggered (Text Payload)"));
             }
             delete doc;
             return;
        }
        
        if (strcmp(topic, "matrix/cmd/brightness") == 0 && doc->containsKey("val")) {
            brightnessRef = (*doc)["val"].as<int>();
            if (brightnessRef > 0) lastSavedBrightness = brightnessRef; 
            publishState();
        }
        else if (strcmp(topic, "matrix/cmd/app") == 0 && doc->containsKey("app")) {
            const char* newApp = (*doc)["app"] | "";
            if (strcmp(newApp, "wordclock") == 0) currentAppRef = WORDCLOCK;
            else if (strcmp(newApp, "sensors") == 0) currentAppRef = SENSORS;
            else if (strcmp(newApp, "testpattern") == 0) currentAppRef = TESTPATTERN;
            else if (strcmp(newApp, "ticker") == 0) currentAppRef = TICKER;
            else if (strcmp(newApp, "plasma") == 0) currentAppRef = PLASMA;
            else if (strcmp(newApp, "weather") == 0) currentAppRef = WEATHER; 
            else if (strcmp(newApp, "pong") == 0) currentAppRef = PONG;   
            else if (strcmp(newApp, "off") == 0) currentAppRef = OFF;
            else if (strcmp(newApp, "auto") == 0) currentAppRef = AUTO; 
            publishState(); 
            
            char ovlBuf[32];
            snprintf(ovlBuf, sizeof(ovlBuf), "Modus: %s", newApp);
            queueOverlay(ovlBuf, 10, "cyan", 30);
        }     
        else if (strcmp(topic, "matrix/cmd/overlay") == 0) {
             String msg = (*doc)["msg"] | "";
             int dur = (*doc)["duration"] | 5;    
             String col = (*doc)["color"] | "white";
             int speed = (*doc)["speed"] | 30; 
             bool urgent = (*doc)["urgent"] | false;
             
             Serial.print(F("MQTT Overlay: ")); Serial.println(msg);
             
             if (msg.length() > 0) {
                 if (urgent) {
                     forceOverlay(msg, dur, col);
                 } else {
                     queueOverlay(msg, dur, col, speed);
                 }
             }
        }
        else if (strcmp(topic, "matrix/cmd/animation") == 0 && doc->containsKey("anim")) {
            const char* anim = (*doc)["anim"] | "";
            int dur = (*doc)["duration"] | 3; 
            if (strcmp(anim, "ghost_eyes") == 0) {
                queueAnimation(OVL_ANIM_GHOST, dur);
            }
        }
        // --- NEU: SysInfo Trigger mit JSON Payload ---
        else if (strcmp(topic, "matrix/cmd/sysinfo") == 0) {
            int dur = (*doc)["duration"] | 300; // Standard 5 Minuten (300s)
            triggerSysInfo(dur);
            Serial.println(F("MQTT: SysInfo Overlay triggered (JSON Payload)"));
        }
        else if (strcmp(topic, "matrix/cmd/sensor_page") == 0) {
            String id = (*doc)["id"] | "default";
            String title = (*doc)["title"] | "INFO";
            int ttl = (*doc)["ttl"] | 60; 
            int prio = (*doc)["priority"] | 3; 
            
            std::vector<SensorItem> items;
            JsonArray jsonItems = (*doc)["items"].as<JsonArray>();
            items.reserve(jsonItems.size());
            for (JsonObject item : jsonItems) {
                SensorItem si;
                si.icon = item["icon"] | "";
                si.text = item["text"] | "--"; 
                si.color = item["color"] | "white";
                items.push_back(si);
            }
            if (!items.empty()) sensorAppRef.updatePage(id, title, ttl, prio, items);
        }
        else if (strcmp(topic, "matrix/data/weather") == 0) { 
            weatherApp.updateData(doc);
        }

        delete doc;
    }

    static void mqttCallbackTrampoline(char* topic, byte* payload, unsigned int length) {
        if (instance) instance->handleMqttMessage(topic, payload, length);
    }

    void configureStaticIP() {
        if (conf.network.use_static_ip) {
            IPAddress ip, gateway, subnet, dns;
            ip.fromString(conf.network.static_ip);
            gateway.fromString(conf.network.static_gateway);
            subnet.fromString(conf.network.static_subnet);
            dns.fromString(conf.network.static_dns);
            
            if (!WiFi.config(ip, gateway, subnet, dns)) {
                Serial.println(F("Network: Failed to configure Static IP"));
            } else {
                Serial.println(F("Network: Static IP configured"));
            }
        }
    }

public:
    MatrixNetworkManager(AppMode& app, int& bright, DisplayManager& disp, SensorApp& sensors, ConfigManager& config) 
        : client(espClient), currentAppRef(app), brightnessRef(bright), displayRef(disp), sensorAppRef(sensors), conf(config) {
        instance = this;
    }

    String getIp() { return WiFi.localIP().toString(); }
    bool isConnected() { return WiFi.status() == WL_CONNECTED; }
    bool isTimeSynced() { return timeSynced; }

    bool begin() {
        WiFi.setSleep(false); 
        
        if (WiFi.status() == WL_CONNECTED) return true;
        if (WiFi.status() != WL_CONNECTED) {
             
             WiFi.disconnect(true, true); 
             delay(100);
             
             WiFi.mode(WIFI_STA);
             
             WiFi.setHostname(conf.network.hostname.c_str()); 
             
             configureStaticIP();
             WiFi.begin(conf.network.wifi_ssid.c_str(), conf.network.wifi_pass.c_str());
        }
        if (WiFi.status() == WL_CONNECTED) {
            tryInitServices(); 
            return true;
        } 
        return false;
    }

    void tryInitServices() {
        if (WiFi.status() != WL_CONNECTED) return;

        if (!otaInitialized) {
            setupOTA();
            // ArduinoOTA.begin() startet den mDNS-Responder bereits intern mit dem Hostnamen
            // und registriert _arduino._tcp. Hier nur noch den HTTP-Service für das Webinterface ergänzen.
            MDNS.addService("http", "tcp", 80);
            Serial.print(F("mDNS & OTA active: "));
            Serial.print(conf.network.hostname);
            Serial.println(F(".local"));
            
            otaInitialized = true;
        }
        if (!timeInitialized) {
            configTzTime(conf.time.timezone.c_str(), conf.time.ntp_server.c_str());
            timeInitialized = true; 
        }
        if (!mqttInitialized) { 
            client.setServer(conf.mqtt.server.c_str(), conf.mqtt.port);
            client.setCallback(mqttCallbackTrampoline);
            
            client.setBufferSize(4096); 
            client.setKeepAlive(30); 
            mqttInitialized = true;
        }
    }

    void setupOTA() {
        ArduinoOTA.setHostname(conf.network.hostname.c_str());
        ArduinoOTA.setPassword(conf.system.ota_password.c_str());
        ArduinoOTA.setMdnsEnabled(true);

        ArduinoOTA.onStart([this]() { 
            displayRef.setAppFade(1.0);
            displayRef.clear();
            displayRef.setTextColor(displayRef.color565(255, 255, 0)); 
            displayRef.printCentered("UPDATE", 32);
            displayRef.show(); 
        });

        ArduinoOTA.onEnd([this]() { 
            displayRef.clear();
            displayRef.setTextColor(displayRef.color565(0, 255, 0)); 
            displayRef.printCentered("SUCCESS!", 32);
            displayRef.show();
            delay(2000); 
        });

        ArduinoOTA.onProgress([this](unsigned int progress, unsigned int total) {
            int p = (total > 0) ? (int)((progress * 100ULL) / total) : 0;
            static int lastP = -1; 
            
            if (p != lastP) {
                lastP = p;
                displayRef.clear();
                displayRef.setTextColor(displayRef.color565(255, 255, 0));
                displayRef.printCentered("UPDATING...", 17);
                
                int w = map(p, 0, 100, 0, 100);
                displayRef.drawRect(14, 28, 102, 12, displayRef.color565(100, 100, 100)); 
                displayRef.fillRect(15, 29, w, 10, displayRef.color565(0, 255, 0));       
                
                char pctBuf[8];
                snprintf(pctBuf, sizeof(pctBuf), "%d%%", p);
                displayRef.printCentered(pctBuf, 57);
                displayRef.show();
            }
        });

        ArduinoOTA.onError([this](ota_error_t error) { 
            displayRef.clear();
            displayRef.setTextColor(displayRef.color565(255, 0, 0)); 
            displayRef.printCentered("OTA ERROR!", 25);
            displayRef.show();
            delay(3000); 
        });

        ArduinoOTA.begin();
    }
    
    void checkTimeSync() {
        if (!timeInitialized || timeSynced) return; 
        
        time_t now = time(nullptr);
        if (now > 1600000000) { 
            timeSynced = true;
            Serial.println(F("Network: NTP Time Synchronized successfully."));
        }
    }

    void loop() {
        if (otaInitialized) ArduinoOTA.handle();

        unsigned long now = millis();
        
        if (WiFi.status() != WL_CONNECTED) {
            if (otaInitialized) {
                ArduinoOTA.end();
                MDNS.end();
                otaInitialized = false;
            }
            if (now - lastWifiCheck > 10000) { 
                lastWifiCheck = now;
                mqttInitialized = false; 
                WiFi.disconnect();
                
                WiFi.setHostname(conf.network.hostname.c_str()); 
                configureStaticIP(); 
                WiFi.begin(conf.network.wifi_ssid.c_str(), conf.network.wifi_pass.c_str()); 
            }
            return; 
        }

        tryInitServices();
        
        if (!timeSynced && (now - lastTimeCheck > 1000)) {
            lastTimeCheck = now;
            checkTimeSync();
        }

        if (!client.connected()) {
            if (now - lastMqttRetry > 5000) { 
                bool serverReachable = false;
                {
                    WiFiClient testClient;
                    if (testClient.connect(conf.mqtt.server.c_str(), conf.mqtt.port, 200)) {
                        serverReachable = true;
                        testClient.stop();
                    }
                }

                if (serverReachable) {
                    if (client.connect(conf.network.hostname.c_str(), conf.mqtt.user.c_str(), conf.mqtt.pass.c_str(), "matrix/status", 0, true, "OFF")) {
                        client.subscribe("matrix/cmd/#");
                        client.subscribe("matrix/data/#"); 
                        publishState();
                        Serial.println(F("MQTT: Connected"));
                    }
                } else {
                    Serial.println(F("MQTT: Server not reachable (TCP Fail) - Skipping blocking connect"));
                }
                lastMqttRetry = millis(); 
            }
        } else {
            client.loop();
        }
    }

    void publishState() {
        if (!client.connected()) return;
        if (brightnessRef > 0) client.publish("matrix/status", "ON", true);
        else client.publish("matrix/status", "OFF", true);

        char brightBuf[8];
        snprintf(brightBuf, sizeof(brightBuf), "%d", brightnessRef);
        client.publish("matrix/status/brightness", brightBuf, true);

        const char* appStr = "off";
        switch(currentAppRef) {
            case WORDCLOCK:   appStr = "wordclock"; break;
            case SENSORS:     appStr = "sensors"; break;
            case TESTPATTERN: appStr = "testpattern"; break;
            case TICKER:      appStr = "ticker"; break;
            case PLASMA:      appStr = "plasma"; break;
            case WEATHER:     appStr = "weather"; break; 
            case PONG:        appStr = "pong"; break;   
            case AUTO:        appStr = "auto"; break; 
            default:          appStr = "off"; break;
        }
        client.publish("matrix/status/app", appStr, true);
    }
};

MatrixNetworkManager* MatrixNetworkManager::instance = nullptr;