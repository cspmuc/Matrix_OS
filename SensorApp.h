#pragma once
#include "App.h"
#include "RichText.h"
#include <map>
#include <vector>

extern DisplayManager display;

struct SensorItem {
    String icon;
    String text;
    String color;
};

struct SensorPage {
    String title;
    int layoutType;
    unsigned long ttl; 
    unsigned long lastReceived;
    int priority; // <--- NEU: Prio der Seite
    std::vector<SensorItem> items;

    // Vorformatierte RichText-Strings & Animations-Flag (keine Heap-Allokation im Render-Loop)
    String cachedTitle;
    std::vector<String> cachedContents;
    bool hasAnimation = false;
};

class SensorApp : public App {
private:
    RichText richText;
    std::map<String, SensorPage> pages;
    std::map<String, SensorPage>::iterator currentPageIt;
    unsigned long lastPageSwitch = 0;
    unsigned long lastAnimFrame = 0;
    const unsigned long SWITCH_DELAY = 8000UL;
    const unsigned long ANIM_FRAME_DELAY = 50UL; // 20 FPS für animierte Icons statt 100 FPS

    bool needsRedraw = true;
    bool cycleComplete = false; // <--- NEU: Merker für Durchlauf

    // Feste Strings als Member (vermeidet temporäre String-Konstruktionen pro Frame)
    const String fontSmall = "Small";
    const String fontMedium = "Medium";
    const String msgNoData = "{c:muted}No Sensor Data";

    void buildPageCache(SensorPage& p) {
        p.cachedTitle = "";
        p.cachedTitle.reserve(9 + p.title.length());
        p.cachedTitle += "{c:peach}";
        p.cachedTitle += p.title;

        p.hasAnimation = false;
        p.cachedContents.resize(p.items.size());

        for (size_t i = 0; i < p.items.size(); i++) {
            const SensorItem& item = p.items[i];
            if (!p.hasAnimation && (item.icon.indexOf("la:") != -1 || item.icon.indexOf("an:") != -1 ||
                item.text.indexOf("{la:") != -1 || item.text.indexOf("{an:") != -1)) {
                p.hasAnimation = true;
            }

            String& content = p.cachedContents[i];
            content = "";
            size_t needed = item.text.length() + (item.icon.length() > 0 ? item.icon.length() + 3 : 0) + (p.layoutType == 1 ? 3 : 0);
            content.reserve(needed);

            if (item.icon.length() > 0) {
                content += "{";
                content += item.icon;
                content += "} ";
            }
            if (p.layoutType == 1) {
                content += "{b}";
            }
            content += item.text;
        }
    }

public:
    SensorApp() { currentPageIt = pages.begin(); }

    void onActive() override {
        cycleComplete = false;
        lastPageSwitch = millis();
        lastAnimFrame = 0;
        if (!pages.empty()) {
            currentPageIt = pages.begin(); 
        }
        needsRedraw = true;
    }

    // NEU: Der Prio-Scanner für die Sensor-App
    int getPriority() override {
        if (pages.empty()) return 3; // Nichts da -> Normal
        
        int highestPrio = 3;
        for (auto const& [id, page] : pages) {
            if (page.priority < highestPrio) {
                highestPrio = page.priority; // Niedrigere Zahl = Höhere Prio
            }
        }
        return highestPrio;
    }

    // NEU: Parameter für Signatur-Übereinstimmung hinzugefügt
    bool isReadyToSwitch(float durationMultiplier = 1.0) override {
        return cycleComplete; // Sensoren ignorieren den Zeit-Faktor
    }

    // NEU: Parameter int priority hinzugefügt
    void updatePage(const String& id, const String& title, int ttl, int priority, const std::vector<SensorItem>& newItems) {
        bool wasEmpty = pages.empty();
        SensorPage& p = pages[id];
        p.title = title;
        p.ttl = (ttl > 0) ? (unsigned long)ttl : 1UL;
        p.priority = priority;
        p.items = newItems;
        p.lastReceived = millis();
        if (newItems.size() == 1) p.layoutType = 1; 
        else if (newItems.size() == 2) p.layoutType = 2; 
        else p.layoutType = 4; 

        buildPageCache(p);

        if (wasEmpty || pages.size() == 1) {
            currentPageIt = pages.begin();
            if (wasEmpty) {
                lastPageSwitch = millis();
                cycleComplete = false;
            }
        }
        
        needsRedraw = true;
    }

    bool draw(DisplayManager& display, bool force) override {
        unsigned long now = millis();
        
        // 1. Garbage Collection
        auto it = pages.begin();
        bool listChanged = false;
        while (it != pages.end()) {
            if (now - it->second.lastReceived > (it->second.ttl * 1000UL)) {
                bool isCurrent = (it == currentPageIt);
                it = pages.erase(it); 
                listChanged = true;
                if (isCurrent) {
                    currentPageIt = it;
                    if (currentPageIt == pages.end()) currentPageIt = pages.begin();
                }
            } else { ++it; }
        }
        if (listChanged) {
            needsRedraw = true;
            if (pages.empty()) lastPageSwitch = now;
        }

        // 2. Leere Liste
        if (pages.empty()) {
            // NEU: Zeige "No Data" für mindestens 3 Sekunden, anstatt sofort abzubrechen
            if (now - lastPageSwitch > 3000UL) {
                cycleComplete = true; 
            }

            if (force || needsRedraw) {
                display.clear();
                richText.drawCentered(display, 39, msgNoData, fontSmall);
                needsRedraw = false;
                return true;
            }
            return false;
        }

        // --- Dynamische Anzeigedauer berechnen ---
        unsigned long currentDelay = SWITCH_DELAY;
        if (currentPageIt != pages.end()) {
            if (currentPageIt->second.priority == 1) {
                currentDelay = SWITCH_DELAY * 2UL; // Prio 1: 100% länger (doppelte Zeit)
            } else if (currentPageIt->second.priority == 2) {
                currentDelay = (SWITCH_DELAY * 3UL) / 2UL; // Prio 2: 50% länger
            }
        }

        // 3. Seitenwechsel
        if (now - lastPageSwitch > currentDelay) {
            if (cycleComplete && currentApp == AUTO) {
                // AUTO-MODUS: Wir sind am Ende und warten auf den Fade. 
                // Nichts tun, letztes Bild einfach einfrieren!
            } else {
                lastPageSwitch = now;
                currentPageIt++;
                
                if (currentPageIt == pages.end()) {
                    cycleComplete = true; // Wir sind einmal komplett durch!
                    
                    if (currentApp == AUTO) {
                        currentPageIt--; // Gehe einen Schritt zurück (auf die letzte Seite) und bleibe dort für den Fade
                    } else {
                        currentPageIt = pages.begin(); // Manueller Modus: Endlos vorne wieder anfangen
                    }
                }
                needsRedraw = true; 
            }
        }
        if (currentPageIt == pages.end()) currentPageIt = pages.begin(); // Fallback Sicherheit

        // --- Animations-Check (vorberechnet in updatePage) ---
        bool hasAnimation = (currentPageIt != pages.end()) ? currentPageIt->second.hasAnimation : false;
        bool animTick = hasAnimation && (now - lastAnimFrame >= ANIM_FRAME_DELAY);

        // 4. Update Check
        // Animierte Seiten werden sauber auf 20 FPS gedrosselt statt mit 100 FPS zu laufen
        if (!force && !needsRedraw && !animTick) {
            return false; 
        }
        if (hasAnimation) {
            lastAnimFrame = now;
        }

        // 5. Zeichnen
        display.clear(); 

        if (currentPageIt != pages.end()) {
            drawPage(display, currentPageIt->second);
        }
        
        // Page Indicators
        if (pages.size() > 1) {
            int totalW = pages.size() * 4; 
            int startX = (M_WIDTH - totalW) / 2;
            int idx = 0;
            for(auto pIt = pages.begin(); pIt != pages.end(); ++pIt) {
                bool isActive = (pIt == currentPageIt);
                int prio = pIt->second.priority; // Holt sich die Prio der jeweiligen Seite
                uint16_t c;
                
                if (prio == 1) {
                    // Prio 1: Rot
                    c = isActive ? display.color565(255, 0, 0) : display.color565(120, 0, 0);
                } else if (prio == 2) {
                    // Prio 2: Strahlendes Gelb
                    c = isActive ? display.color565(255, 255, 0) : display.color565(180, 180, 0);
                } else {
                    // Prio 3 (Normal): Weiß / Dunkelgrau
                    c = isActive ? display.color565(255, 255, 255) : display.color565(70, 70, 70);
                }
                
                display.drawPixel(startX + (idx * 4), 63, c);
                display.drawPixel(startX + (idx * 4) + 1, 63, c);
                idx++;
            }
        }

        needsRedraw = false;
        return true;
    }

private:
    void drawPage(DisplayManager& display, const SensorPage& p) {
        richText.drawCentered(display, 12, p.cachedTitle, fontSmall);
        display.drawFastHLine(0, 15, M_WIDTH, display.color565(50, 50, 50));
        
        if (p.layoutType == 1 && !p.items.empty()) {
            uint16_t color = richText.getColorByName(display, p.items[0].color);
            richText.drawCentered(display, 46, p.cachedContents[0], fontMedium, color);
            
        } else if (p.layoutType == 2) {
            int yPos = 33;
            for (size_t i = 0; i < p.items.size(); i++) {
                uint16_t color = richText.getColorByName(display, p.items[i].color);
                richText.drawCentered(display, yPos, p.cachedContents[i], fontMedium, color);
                yPos += 22; 
            }
        } else {
            for (size_t i = 0; i < p.items.size() && i < 4; i++) {
                uint16_t color = richText.getColorByName(display, p.items[i].color);
                int row = i / 2; int col = i % 2;
                int xBase = col * 64; int yBase = 31 + (row * 22); 
                richText.drawString(display, xBase + 4, yBase, p.cachedContents[i], fontSmall, color);
            }
        }
    }
};