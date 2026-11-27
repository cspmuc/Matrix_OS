#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector> 
#include "App.h"
#include "WeatherRenderer.h"
#include "RichText.h" 

struct HourlyForecast {
    String time;
    String cond;
    float temp = 0.0f;
    int precipProb = 0;
    float precip = 0.0f; // <-- NEU: Hier speichern wir jetzt auch die Regenmenge

    // Vorformatierte RichText-Strings (vermeidet Heap-Allokationen im Render-Loop)
    String cachedTime;
    String cachedTemp;
    String cachedPrecipProb;
    String cachedPrecipAmt;
};

struct WeatherData {
    String condition = "unknown";
    float temp = 0.0;     
    float tempMax = 0.0;  
    float precip = 0.0;   
    float wind = 0.0;     
    String day = "";      
    
    int windDir = 0;        
    float windGust = 0.0;   
    int precipProb = 0;     

    // Vorformatierte RichText-Strings für die 3-Tages-Ansicht
    String cachedDay;
    String cachedTempRange;
    String cachedWindRange;
    String cachedPrecipProb;
    String cachedPrecipAmt;

    std::vector<HourlyForecast> hourly; 
};

struct LocalSensorData {
    float ltemp = 0.0; 
    float humidity = 0.0;
    float pm25 = 0.0;
    int voc = 0;

    // Vorformatierte RichText-Strings für Seite 1
    String cachedTemp;
    String cachedHumidity;
    String cachedPm25;
    String cachedVoc;
};

class WeatherApp : public App {
private:
    WeatherRenderer renderer;
    RichText richText; 
    int currentFrame = 0;
    unsigned long lastFrameTime = 0;
    const int frameDelay = 80; 

    WeatherData currentW;
    WeatherData forecasts[3];
    LocalSensorData localSensors; 
    
    unsigned long dataTimestamp = 0;
    unsigned long dataValidityMs = 0;
    bool hasData = false;

    unsigned long lastInfoToggle = 0;
    int infoPage = 0; 
    bool cycleComplete = false;
    float currentMultiplier = 1.0; 
    const int BASE_SWITCH_DELAY = 12000; 

    // Feste Strings als Member (keine temporären String-Kopien pro Frame)
    const String fontSmall = "Small";
    const String titleLocation = "{c:#FFC800}Feldmoching";
    const String msgNoWeather = "{c:muted}No Weather!";

    void formatLocalStrings() {
        char buf[64];
        snprintf(buf, sizeof(buf), "{c:white}%.1f°C", localSensors.ltemp);
        localSensors.cachedTemp = buf;

        snprintf(buf, sizeof(buf), "{c:white}%.0f%%", localSensors.humidity);
        localSensors.cachedHumidity = buf;

        snprintf(buf, sizeof(buf), "{c:white}%.1f", localSensors.pm25);
        localSensors.cachedPm25 = buf;

        snprintf(buf, sizeof(buf), "{c:white}%d", localSensors.voc);
        localSensors.cachedVoc = buf;
    }

    void formatForecastStrings(WeatherData& f) {
        char buf[64];
        snprintf(buf, sizeof(buf), "{c:#CCCCCC}%s", f.day.c_str());
        f.cachedDay = buf;

        snprintf(buf, sizeof(buf), "{c:#64C8FF}%d{c:#888888}|{c:#FFC800}%d", (int)round(f.temp), (int)round(f.tempMax));
        f.cachedTempRange = buf;

        snprintf(buf, sizeof(buf), "{c:#64C8FF}%d{c:#888888}|{c:#FFC800}%d", (int)round(f.wind), (int)round(f.windGust));
        f.cachedWindRange = buf;

        snprintf(buf, sizeof(buf), "{c:#64C8FF}%d%%", f.precipProb);
        f.cachedPrecipProb = buf;

        if (f.precip < 0.1f) {
            f.cachedPrecipAmt = "{c:#AAAAAA}0mm";
        } else {
            snprintf(buf, sizeof(buf), "{c:#AAAAAA}%.1fmm", f.precip);
            f.cachedPrecipAmt = buf;
        }
    }

    void formatHourlyStrings(HourlyForecast& hf) {
        char buf[64];
        snprintf(buf, sizeof(buf), "{c:#CCCCCC}%.5s", hf.time.c_str());
        hf.cachedTime = buf;

        snprintf(buf, sizeof(buf), "{c:#FFC800}%dC", (int)round(hf.temp));
        hf.cachedTemp = buf;

        snprintf(buf, sizeof(buf), "{c:#64C8FF}%d%%", hf.precipProb);
        hf.cachedPrecipProb = buf;

        if (hf.precip < 0.1f) {
            hf.cachedPrecipAmt = "{c:#AAAAAA}0mm";
        } else {
            snprintf(buf, sizeof(buf), "{c:#AAAAAA}%.1fmm", hf.precip);
            hf.cachedPrecipAmt = buf;
        }
    }

    void drawColRichText(DisplayManager& display, int cx, int y, const String& text) {
        int w = richText.getTextWidth(display, text, fontSmall);
        richText.drawString(display, cx - (w / 2), y, text, fontSmall);
    }

public:
    WeatherApp() {
        formatLocalStrings();
        for (int i = 0; i < 3; i++) {
            formatForecastStrings(forecasts[i]);
        }
    }

    void setup() {
        lastFrameTime = millis();
        lastInfoToggle = millis(); 
    }

    void onActive() override {
        cycleComplete = false;
        infoPage = 0; 
        lastInfoToggle = millis();
        currentMultiplier = 1.0;
        
        renderer.shuffleAnimations();
    }

    bool isReadyToSwitch(float durationMultiplier = 1.0) override {
        currentMultiplier = durationMultiplier; 
        return cycleComplete;
    }

    void updateData(JsonDocument* doc) {
        dataValidityMs = ((*doc)["validity"] | 3600UL) * 1000UL; 

        if (doc->containsKey("current")) {
            currentW.condition = (*doc)["current"]["cond"] | "unknown";
            currentW.temp = (*doc)["current"]["temp"] | 0.0;
            currentW.precip = (*doc)["current"]["precip"] | 0.0;
            currentW.wind = (*doc)["current"]["wind"] | 0.0;
            currentW.windDir = (*doc)["current"]["wind_dir"] | 0;
            currentW.windGust = (*doc)["current"]["wind_gust"] | 0.0;
        }

        if (doc->containsKey("forecasts") && (*doc)["forecasts"].is<JsonArray>()) {
            JsonArray arr = (*doc)["forecasts"].as<JsonArray>();
            for (int i = 0; i < 3 && i < arr.size(); i++) {
                forecasts[i].day = arr[i]["day"] | "--";
                forecasts[i].condition = arr[i]["cond"] | "unknown";
                forecasts[i].temp = arr[i]["tmin"] | 0.0;
                forecasts[i].tempMax = arr[i]["tmax"] | 0.0;
                forecasts[i].precip = arr[i]["precip"] | 0.0;
                forecasts[i].wind = arr[i]["wind"] | 0.0;
                forecasts[i].windDir = arr[i]["wind_dir"] | 0;
                forecasts[i].windGust = arr[i]["wind_gust"] | 0.0;
                forecasts[i].precipProb = arr[i]["precip_prob"] | 0;
                formatForecastStrings(forecasts[i]);
            }
        }

        // Parsen der stündlichen Daten (In-Place Resize spart Heap-Reallokationen)
        if (doc->containsKey("hourly") && (*doc)["hourly"].is<JsonArray>()) {
            JsonArray arr = (*doc)["hourly"].as<JsonArray>();
            size_t count = arr.size();
            currentW.hourly.resize(count);
            for (size_t i = 0; i < count; i++) {
                HourlyForecast& hf = currentW.hourly[i];
                hf.time = arr[i]["time_str"] | "--:--";
                hf.cond = arr[i]["cond"] | "unknown";
                hf.temp = arr[i]["temp"] | 0.0;
                hf.precipProb = arr[i]["precip_prob"] | 0;
                hf.precip = arr[i]["precip"] | 0.0; // <-- NEU: Menge einlesen
                formatHourlyStrings(hf);
            }
        }

        if (doc->containsKey("local")) {
            localSensors.ltemp = (*doc)["local"]["ltemp"] | 0.0;
            localSensors.humidity = (*doc)["local"]["humidity"] | 0.0;
            localSensors.pm25 = (*doc)["local"]["pm25"] | 0.0;
            localSensors.voc = (*doc)["local"]["voc"] | 0;
            formatLocalStrings();
        }
        
        dataTimestamp = millis();
        hasData = true;
    }

    bool draw(DisplayManager& display, bool force) override {
        unsigned long now = millis();
        bool needsRedraw = force;

        if (now - lastFrameTime >= frameDelay) {
            currentFrame = (currentFrame + 1) % 16;
            lastFrameTime = now;
            needsRedraw = true; 
        }

        if (!hasData || (now - dataTimestamp > dataValidityMs)) {
            if (now - lastInfoToggle > 3000) cycleComplete = true; 
            if (!needsRedraw) return false;
            display.clear();
            richText.drawCentered(display, M_HEIGHT / 2 + 4, msgNoWeather, fontSmall);
            return true;
        }

        unsigned long switchDelay = BASE_SWITCH_DELAY * currentMultiplier;

        if (now - lastInfoToggle >= switchDelay) {
            if (cycleComplete && currentApp == AUTO) {
                // Warten auf Fade
            } else {
                lastInfoToggle = now;
                infoPage++;
                
                renderer.shuffleAnimations();
                
                if (infoPage >= 5) {
                    cycleComplete = true; 
                    if (currentApp == AUTO) infoPage = 4; 
                    else infoPage = 0; 
                }
                needsRedraw = true;
            }
        }

        if (!needsRedraw) return false;
        display.clear(); 

        // ==========================================
        // SEITE 1: Aktuelles Wetter & Lokale Sensoren
        // ==========================================
        if (infoPage == 0) {
            richText.drawCentered(display, 11, titleLocation, fontSmall);
            display.drawLine(66, 15, 66, 62, display.color565(60, 60, 60));

            // --- LINKE SEITE ---
            int iconSize = 30;
            int iconX = 32 - (iconSize / 2); 
            int iconY = 15; 
            renderer.drawWeatherIcon(display, iconX, iconY, iconSize, currentW.condition, currentFrame);

            // Temperatur
            int tW = richText.getTextWidth(display, localSensors.cachedTemp, fontSmall);
            int totalTempW = 16 + 2 + tW; 
            int tX = 32 - (totalTempW / 2);

            renderer.drawThermometer(display, tX, 49, 16, currentFrame, localSensors.ltemp);
            richText.drawString(display, tX + 18, 61, localSensors.cachedTemp, fontSmall);

            // --- RECHTE SEITE ---
            int tx = 71; 
            
            // Feuchtigkeit
            renderer.drawHumidity(display, tx, 14, 14, currentFrame, localSensors.humidity);
            richText.drawString(display, tx + 16, 26, localSensors.cachedHumidity, fontSmall);
            
            // PM2.5
            renderer.drawPM25(display, tx, 31, 14, currentFrame, localSensors.pm25);
            richText.drawString(display, tx + 16, 43, localSensors.cachedPm25, fontSmall);
            
            // VOC
            renderer.drawVOC(display, tx, 48, 14, currentFrame, localSensors.voc);
            richText.drawString(display, tx + 16, 60, localSensors.cachedVoc, fontSmall);
            
            return true;
        }

        // ==========================================
        // SEITE 2: Stündliche Vorhersage (+2h, +4h, +8h)
        // ==========================================
        if (infoPage == 1) {
            int colWidth = M_WIDTH / 3;
            
            // --- NEU: Dynamischer Toggle-Logik ---
            // Wir berechnen die Zeit, die wir uns schon auf dieser Seite befinden
            unsigned long timeOnPage = now - lastInfoToggle; 
            // Alle 2000ms wechseln wir den Zustand (Modulo 2 gibt uns 0 oder 1)
            bool showAmount = (timeOnPage / 2000) % 2 != 0; 

            for (size_t i = 0; i < 3 && i < currentW.hourly.size(); i++) {
                int cx = (i * colWidth) + (colWidth / 2);
                
                // 1. Uhrzeit (oben)
                drawColRichText(display, cx, 11, currentW.hourly[i].cachedTime);
                
                // 2. Wetter-Icon (mittig)
                int iconSize = 22; 
                int iconX = cx - (iconSize / 2);
                int iconY = 18;
                renderer.drawWeatherIcon(display, iconX, iconY, iconSize, currentW.hourly[i].cond, currentFrame);
                
                // 3. Temperatur (darunter)
                drawColRichText(display, cx, 50, currentW.hourly[i].cachedTemp);
                
                // 4. Regeninfo (Ganz unten mit Toggle)
                drawColRichText(display, cx, 63, showAmount ? currentW.hourly[i].cachedPrecipAmt : currentW.hourly[i].cachedPrecipProb);
            }
            return true;
        }

        // ==========================================
        // SEITEN 3 bis 5: Die 3-Tages-Vorhersage
        // ==========================================
        int colWidth = M_WIDTH / 3; 

        for (int i = 0; i < 3; i++) {
            int cx = (i * colWidth) + (colWidth / 2); 
            
            drawColRichText(display, cx, 11, forecasts[i].cachedDay);

            if (infoPage == 4) {
                // WIND
                renderer.drawWindRose(display, cx, 28, 11, forecasts[i].windDir, currentFrame);
                drawColRichText(display, cx, 57, forecasts[i].cachedWindRange);

            } else {
                // TEMPERATUR & REGEN
                int iconSize = 24;
                int iconX = cx - (iconSize / 2); 
                int iconY = 16;
                renderer.drawWeatherIcon(display, iconX, iconY, iconSize, forecasts[i].condition, currentFrame);

                if (infoPage == 2) {
                    drawColRichText(display, cx, 57, forecasts[i].cachedTempRange);
                } else if (infoPage == 3) {
                    drawColRichText(display, cx, 51, forecasts[i].cachedPrecipProb);
                    drawColRichText(display, cx, 63, forecasts[i].cachedPrecipAmt);
                }
            }
        }

        return true; 
    }

    int getPriority() override { return 3; }
};