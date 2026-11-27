#pragma once
#include "App.h"
#include "RichText.h" 
#include <time.h>
#include <stdio.h>
#include "ConfigManager.h"

extern ConfigManager configManager; 

enum AnimState {
    IDLE,
    FADE_TO_GREEN,
    MATRIX_RAIN,
    FADE_TO_GOLD
};

class WordClockApp : public App {
private:
    RichText richText;
    const char* stundenNamen[13] = {"zwölf", "eins", "zwei", "drei", "vier", "fünf", "sechs", "sieben", "acht", "neun", "zehn", "elf", "zwölf"};
    
    struct tm lastKnownTime;
    bool hasValidTime = false;
    
    int lastCalculatedHour = -1;
    int lastCalculatedMinute = -1; 
    int lastCalculated_mR = -1;
    bool firstRun = true;
    bool justActivated = false; // <--- NEU: Verhindert den Animations-Rückstand
    int currentJitterX = 0;

    unsigned long lastTimeCheck = 0;
    const unsigned long TIME_CHECK_INTERVAL = 1000UL; 
    const unsigned long ANIM_FRAME_DELAY = 30UL; // ~33 FPS für alle Animationsphasen statt 100 FPS
    unsigned long activeSince = 0; 

    String z1, z2, z3, lEsIst; 
    const String* activeLines[4];
    int activeLineCount = 0;

    String oldLines[4];
    int oldLineCount = 0;
    int oldJitterX = 0;
    float oldAnimYOffset = 0;

    AnimState animState = IDLE;
    unsigned long animStateStartTime = 0;
    float animYOffset = 0;
    unsigned long lastAnimFrame = 0;
    uint16_t currentDotCol = 0;
    
    int targetHour = -1;
    int targetMinute = -1;
    int target_mR = -1;

    // Feste Strings als Member (vermeidet temporäre String-Allokationen)
    const String fontSmall = "Small";
    const String msgNoNtp = "{c:red}NTP not synced";

    struct RainDrop {
        float x;
        float y;
        float speed;
        int length;
    };
    RainDrop drops[20];

    void formatBlendedColorTag(char* out, size_t outSize, uint8_t r1, uint8_t g1, uint8_t b1, uint8_t r2, uint8_t g2, uint8_t b2, float ratio) {
        ratio = max(0.0f, min(1.0f, ratio));
        uint8_t r = r1 + (r2 - r1) * ratio;
        uint8_t g = g1 + (g2 - g1) * ratio;
        uint8_t b = b1 + (b2 - b1) * ratio;
        snprintf(out, outSize, "{c:#%02X%02X%02X}", r, g, b);
    }

    void updateClockText(int h, int m, const char* cHigh, const char* cDim) {
        char buf[48];
        snprintf(buf, sizeof(buf), "{b}%sEs ist", cDim);
        lEsIst = buf;

        int mR = (m / 5) * 5; 
        int s = h % 12;
        int nextS = (s + 1) % 12;
        const char* s_curr = stundenNamen[(s == 0) ? 12 : s];
        const char* s_next = stundenNamen[(nextS == 0) ? 12 : nextS];

        z1 = ""; z2 = ""; z3 = "";

        if (mR == 0) { 
            const char* std = (s == 1) ? "ein" : s_curr;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, std); z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%sUhr", cDim);      z3 = buf;
        }
        else if (mR == 5) {
            snprintf(buf, sizeof(buf), "{b}%sfünf", cHigh);       z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%snach", cDim);        z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_curr); z3 = buf;
        }
        else if (mR == 10) {
            snprintf(buf, sizeof(buf), "{b}%szehn", cHigh);       z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%snach", cDim);        z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_curr); z3 = buf;
        }
        else if (mR == 15) {
            snprintf(buf, sizeof(buf), "{b}%sviertel", cHigh);    z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%snach", cDim);        z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_curr); z3 = buf;
        }
        else if (mR == 20) {
            snprintf(buf, sizeof(buf), "{b}%szwanzig", cHigh);    z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%snach", cDim);        z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_curr); z3 = buf;
        }
        else if (mR == 25) {
            snprintf(buf, sizeof(buf), "{b}%sfünf vor", cHigh);   z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%shalb", cDim);        z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next); z3 = buf;
        }
        else if (mR == 30) {
            snprintf(buf, sizeof(buf), "{b}%shalb", cDim);        z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next); z2 = buf;
        }
        else if (mR == 35) {
            snprintf(buf, sizeof(buf), "{b}%sfünf nach", cHigh);  z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%shalb", cDim);        z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next); z3 = buf;
        }
        else if (mR == 40) {
            snprintf(buf, sizeof(buf), "{b}%szwanzig", cHigh);    z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%svor", cDim);         z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next); z3 = buf;
        }
        else if (mR == 45) {
            snprintf(buf, sizeof(buf), "{b}%sdreiviertel", cHigh); z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next);  z2 = buf;
        }
        else if (mR == 50) {
            snprintf(buf, sizeof(buf), "{b}%szehn", cHigh);       z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%svor", cDim);         z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next); z3 = buf;
        }
        else if (mR == 55) {
            snprintf(buf, sizeof(buf), "{b}%sfünf", cHigh);       z1 = buf;
            snprintf(buf, sizeof(buf), "{b}%svor", cDim);         z2 = buf;
            snprintf(buf, sizeof(buf), "{b}%s%s", cHigh, s_next); z3 = buf;
        }
        
        activeLineCount = 0;
        activeLines[activeLineCount++] = &lEsIst;
        if (z1.length() > 0) activeLines[activeLineCount++] = &z1;
        if (z2.length() > 0) activeLines[activeLineCount++] = &z2;
        if (z3.length() > 0) activeLines[activeLineCount++] = &z3;
    }

public:
    WordClockApp() {
        // Puffer einmalig reservieren, damit bei Farb-Fades keine Reallokationen auftreten
        lEsIst.reserve(40);
        z1.reserve(40);
        z2.reserve(40);
        z3.reserve(40);
        for (int i = 0; i < 4; i++) {
            oldLines[i].reserve(40);
        }
    }

    void onActive() override {
        activeSince = millis(); 
        justActivated = true; // <--- NEU: Setzt den Trigger, dass wir frisch aufgewacht sind
    }

    bool isReadyToSwitch(float durationMultiplier = 1.0) override {
        unsigned long durationMs = (unsigned long)((configManager.autoMode.wordclock_duration_sec * 1000UL) * durationMultiplier);
        return (millis() - activeSince >= durationMs);
    }

    bool draw(DisplayManager& display, bool force) override {
        unsigned long now = millis();
        bool needsRedraw = force;

        if (lastTimeCheck == 0 || (now - lastTimeCheck >= TIME_CHECK_INTERVAL)) {
            lastTimeCheck = now;
            time_t nowTime = time(nullptr);
            if (nowTime > 1600000000) { 
                localtime_r(&nowTime, &lastKnownTime);
                hasValidTime = true;
            }
        }
        
        if (!hasValidTime) {
            if (!force && lastCalculatedMinute == -2) return false;
            display.clear();
            richText.drawCentered(display, M_HEIGHT / 2 + 4, msgNoNtp, fontSmall);
            lastCalculatedMinute = -2; 
            return true;
        }

        int h = lastKnownTime.tm_hour;
        int m = lastKnownTime.tm_min;
        int mR = (m / 5) * 5; 

        // --- NEU: Geräuschloses Aufholen der Zeit beim App-Wechsel ---
        if (justActivated) {
            justActivated = false;
            
            // WICHTIG: IMMER den Text einmal mit Standardfarben (Gold/Silber) neu bauen!
            // Das löscht eventuell hängengebliebene Grüntöne aus abgebrochenen Animationen.
            updateClockText(h, m, "{c:#FFC800}", "{c:#AAAAAA}");
            currentDotCol = display.color565(255, 200, 0);
            
            if (mR != lastCalculated_mR || firstRun) {
                lastCalculatedHour = h;
                lastCalculatedMinute = m;
                lastCalculated_mR = mR;
                srand(h * 60 + mR);
                currentJitterX = (rand() % 5) - 2; 
                firstRun = false;
            } else {
                lastCalculatedMinute = m;
            }
            animState = IDLE;
            needsRedraw = true;
        }
        // --- Trigger: Die Uhrzeit ändert sich, WÄHREND die App aktiv ist ---
        else if (mR != lastCalculated_mR && animState == IDLE) {
            animState = FADE_TO_GREEN;
            animStateStartTime = now;
            lastAnimFrame = now;
            targetHour = h;
            targetMinute = m;
            target_mR = mR;
            currentDotCol = display.color565(255, 200, 0);
            needsRedraw = true;
        } 
        else if (m != lastCalculatedMinute && animState == IDLE) {
            lastCalculatedMinute = m;
            needsRedraw = true;
        }

        // Einheitliche Framerate-Drossel für alle laufenden Animationsphasen
        bool animTick = (animState != IDLE) && (now - lastAnimFrame >= ANIM_FRAME_DELAY);
        if (animTick) {
            lastAnimFrame = now;
            needsRedraw = true;
        }

        if (!needsRedraw) return false; 

        if (animTick) {
            if (animState == FADE_TO_GREEN) {
                float ratio = (now - animStateStartTime) / 1000.0f; 
                
                if (ratio >= 1.0f) {
                    animState = MATRIX_RAIN;
                    currentDotCol = display.color565(0, 255, 0);
                    
                    updateClockText(lastCalculatedHour, lastCalculatedMinute, "{c:#88FF88}", "{c:#00AA00}");
                    oldLineCount = activeLineCount;
                    for(int i = 0; i < activeLineCount; i++) oldLines[i] = *(activeLines[i]);
                    oldJitterX = currentJitterX;
                    
                    lastCalculatedHour = targetHour;
                    lastCalculatedMinute = targetMinute;
                    lastCalculated_mR = target_mR;
                    
                    srand(targetHour * 60 + target_mR);
                    currentJitterX = (rand() % 5) - 2; 
                    
                    animYOffset = M_HEIGHT + 30.0f; 
                    oldAnimYOffset = 0.0f;          
                    for(int i=0; i<20; i++) {
                        drops[i].x = random(M_WIDTH);
                        drops[i].y = random(M_HEIGHT) - M_HEIGHT; 
                        drops[i].speed = random(6, 18) / 10.0f; 
                        drops[i].length = random(5, 15);         
                    }
                    
                    updateClockText(lastCalculatedHour, lastCalculatedMinute, "{c:#88FF88}", "{c:#00AA00}"); 
                } else {
                    char cHighTag[16];
                    char cDimTag[16];
                    formatBlendedColorTag(cHighTag, sizeof(cHighTag), 255, 200, 0, 136, 255, 136, ratio);
                    formatBlendedColorTag(cDimTag, sizeof(cDimTag), 170, 170, 170, 0, 170, 0, ratio);
                    updateClockText(lastCalculatedHour, lastCalculatedMinute, cHighTag, cDimTag);
                    
                    uint8_t r = 255 + (0 - 255) * ratio;
                    uint8_t g = 200 + (255 - 200) * ratio;
                    currentDotCol = display.color565(r, g, 0);
                }
            }
            else if (animState == MATRIX_RAIN) {
                currentDotCol = display.color565(0, 255, 0);
                
                if (animYOffset > -50.0f) {
                    animYOffset -= 1.5f; 
                    if (animYOffset < -50.0f) animYOffset = -50.0f; 
                }

                oldAnimYOffset += 1.5f;

                bool dropsRemaining = false;
                for(int i=0; i<20; i++) {
                    drops[i].y += drops[i].speed;
                    
                    if (drops[i].y > M_HEIGHT + drops[i].length) {
                        if (animYOffset > -50.0f) {
                            drops[i].y = random(10) - 20;
                            drops[i].x = random(M_WIDTH);
                            dropsRemaining = true;
                        }
                    } else {
                        dropsRemaining = true; 
                    }
                }

                if (animYOffset <= -50.0f && !dropsRemaining && oldAnimYOffset > M_HEIGHT + 30.0f) { 
                    animState = FADE_TO_GOLD;
                    animStateStartTime = now;
                }
            }
            else if (animState == FADE_TO_GOLD) {
                float ratio = (now - animStateStartTime) / 1000.0f; 
                
                if (ratio >= 1.0f) {
                    animState = IDLE;
                    updateClockText(lastCalculatedHour, lastCalculatedMinute, "{c:#FFC800}", "{c:#AAAAAA}");
                    currentDotCol = display.color565(255, 200, 0);
                } else {
                    char cHighTag[16];
                    char cDimTag[16];
                    formatBlendedColorTag(cHighTag, sizeof(cHighTag), 136, 255, 136, 255, 200, 0, ratio);
                    formatBlendedColorTag(cDimTag, sizeof(cDimTag), 0, 170, 0, 170, 170, 170, ratio);
                    updateClockText(lastCalculatedHour, lastCalculatedMinute, cHighTag, cDimTag);
                    
                    uint8_t r = 0 + (255 - 0) * ratio;
                    uint8_t g = 255 + (200 - 255) * ratio;
                    currentDotCol = display.color565(r, g, 0);
                }
            }
        }

        if (animState == IDLE) {
            currentDotCol = display.color565(255, 200, 0);
        }

        display.clear();

        if (animState == MATRIX_RAIN) {
            for(int i=0; i<20; i++) {
                int dx = drops[i].x;
                int dy = (int)drops[i].y;
                display.drawPixel(dx, dy, display.color565(150, 255, 150)); 
                
                for(int l=1; l<drops[i].length; l++) {
                    int tailY = dy - l;
                    if (tailY >= 0 && tailY < M_HEIGHT) {
                        int fade = 255 - (l * 255 / drops[i].length);
                        display.drawPixel(dx, tailY, display.color565(0, fade/2, 0)); 
                    }
                }
            }
        }

        int displayMinute = lastCalculatedMinute;
        if (displayMinute % 5 >= 1) display.drawPixel(0, 0, currentDotCol);
        if (displayMinute % 5 >= 2) display.drawPixel(M_WIDTH - 1, 0, currentDotCol);
        if (displayMinute % 5 >= 3) display.drawPixel(M_WIDTH - 1, M_HEIGHT - 1, currentDotCol);
        if (displayMinute % 5 >= 4) display.drawPixel(0, M_HEIGHT - 1, currentDotCol);

        int lineHeight = richText.getLineHeight(fontSmall);      
        int baselineOffset = richText.getBaselineOffset(fontSmall); 
        int spacing = 1; 
        uint16_t defaultTextCol = display.color565(170, 170, 170);
        
        if (animState == MATRIX_RAIN) {
            int oldTotalHeight = (oldLineCount * lineHeight);
            if (oldLineCount > 1) oldTotalHeight += (oldLineCount - 1) * spacing;
            int oldTopY = (M_HEIGHT - (oldTotalHeight - (lineHeight - baselineOffset))) / 2;
            int oldCurrentY = oldTopY + baselineOffset;
            
            for (int i = 0; i < oldLineCount; i++) {
                const String& text = oldLines[i];
                int w = richText.getTextWidth(display, text, fontSmall);
                int x = (M_WIDTH - w) / 2;
                
                if (i == 0 && oldLineCount > 1) x -= 20; 
                else if (i == oldLineCount - 1 && oldLineCount > 1) x += 20; 
                x += oldJitterX;
                
                float lineDelay = (oldLineCount - 1 - i) * 15.0f;
                float lineOffset = max(0.0f, oldAnimYOffset - lineDelay);
                int yPos = oldCurrentY + (int)lineOffset;

                if (yPos > -10 && yPos < M_HEIGHT + 10) {
                    richText.drawString(display, x, yPos, text, fontSmall, defaultTextCol);
                }
                oldCurrentY += lineHeight + spacing;
            }
        }

        int totalTextHeight = (activeLineCount * lineHeight);
        if (activeLineCount > 1) totalTextHeight += (activeLineCount - 1) * spacing;
        int topY = (M_HEIGHT - (totalTextHeight - (lineHeight - baselineOffset))) / 2;
        int currentY = topY + baselineOffset;
        
        for (int i = 0; i < activeLineCount; i++) {
            const String& text = *(activeLines[i]);
            int w = richText.getTextWidth(display, text, fontSmall);
            int x = (M_WIDTH - w) / 2;
            
            if (i == 0 && activeLineCount > 1) x -= 20; 
            else if (i == activeLineCount - 1 && activeLineCount > 1) x += 20; 
            x += currentJitterX;
            
            int yPos = currentY;
            if (animState == MATRIX_RAIN) {
                float lineOffset = max(0.0f, animYOffset - (i * 15.0f));
                yPos -= (int)lineOffset;
            }

            if (yPos > -10 && yPos < M_HEIGHT + 10) {
                richText.drawString(display, x, yPos, text, fontSmall, defaultTextCol);
            }
            currentY += lineHeight + spacing;
        }

        return true; 
    }
};