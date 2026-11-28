#pragma once
#include "App.h"
#include "RichText.h"

class TickerApp : public App {
private:
    RichText richText;
    String message = "{c:mint}Matrix OS RichTextEngine:{c:white}  Font Icons: {sun}{star}{arrow_u}  Bitmap Icons PNG: {ic:grinning_face}{ic:cowboy_hat_face}{ic:clown_face}  LaMetric Static: {ln:8441}  Animated: {la:61}";
    int scrollX = M_WIDTH;
    int totalWidth = -1;
    unsigned long lastScrollTime = 0;
    unsigned long lastAnimTime = 0;
    unsigned long scrollDelay = 30UL;
    const unsigned long ANIM_FRAME_DELAY = 50UL;
    bool hasAnimation = false;
    bool dirty = true;

    const String fontMedium = "Medium";

    void updateAnimationFlag() {
        hasAnimation = (message.indexOf("{la:") != -1 || message.indexOf("{an:") != -1);
    }

public:
    TickerApp() {
        updateAnimationFlag();
    }

    void onActive() override {
        unsigned long now = millis();
        lastScrollTime = now;
        lastAnimTime = now;
        dirty = true;
    }

    bool draw(DisplayManager& display, bool force) override {
        unsigned long now = millis();
        bool needsRedraw = force || dirty;

        if (totalWidth == -1) {
            totalWidth = richText.getTextWidth(display, message, fontMedium);
            scrollX = M_WIDTH;
            lastScrollTime = now;
            lastAnimTime = now;
            needsRedraw = true;
        } else if (now - lastScrollTime >= scrollDelay) {
            scrollX--; 
            lastScrollTime = now;
            if (scrollX < -totalWidth) {
                scrollX = M_WIDTH;
            }
            needsRedraw = true;
        }

        if (hasAnimation && (now - lastAnimTime >= ANIM_FRAME_DELAY)) {
            needsRedraw = true;
        }

        if (!needsRedraw) return false;

        display.clear(); // Ticker muss immer clean sein
        richText.drawString(display, scrollX, 38, message, fontMedium);

        if (hasAnimation) {
            lastAnimTime = now;
        }
        dirty = false;
        return true;
    }
    
    void setMessage(const String& msg) {
        message = msg;
        totalWidth = -1; 
        scrollX = M_WIDTH;
        updateAnimationFlag();
        dirty = true;
    }
    
    void setSpeed(int delayMs) {
        scrollDelay = (delayMs < 10) ? 10UL : (unsigned long)delayMs;
    }
};