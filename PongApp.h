#pragma once
#include "App.h"
#include "RichText.h"
#include "config.h" 
#include "ConfigManager.h"
#include "qrcode.h" 
#include <esp_heap_caps.h>
#include <math.h>

extern ConfigManager configManager;

// --- NEU: Sicherer, globaler Reset-Trigger ohne die config.h anpassen zu müssen ---
__attribute__((weak)) bool pong_end_trigger = false;

class PongApp : public App {
private:
    RichText richText;
    enum GameState { WAIT_PLAYERS, READY, COUNTDOWN, PLAYING, SCORED, GAME_OVER };
    GameState state = WAIT_PLAYERS;

    float p1_y = 0.0f, p2_y = 0.0f;
    float bx = 0.0f, by = 0.0f, bvx = 0.0f, bvy = 0.0f;
    float b_spin = 0.0f; 

    // Geschwindigkeiten in Pixel pro Sekunde (dt-skaliert für butterweiche Bewegung)
    static constexpr float BALL_INIT_VX = 55.0f;
    static constexpr float BALL_MAX_VX  = 190.0f;
    static constexpr float BALL_MAX_VY  = 210.0f;
    static constexpr float PADDLE_SPEED = 95.0f;

    int score1 = 0, score2 = 0;
    const int padH = 16; 
    unsigned long lastUpdate = 0;
    
    unsigned long stateTimer = 0;
    int countdownValue = 3;
    bool serveToP1 = true; 
    bool lastBlinkOn = true;

    static constexpr int QR_MAX_SIZE = 35;
    static uint8_t* qrMatrix;
    static int qrSize;
    bool needsRedraw = true; 

    // Vorformatierte & feste Strings (keine Heap-Allokationen im Render-Loop)
    String score1Str;
    String score2Str;
    String countdownStr;

    const String fontSmall = "Small";
    const String fontMedium = "Medium";
    const String txtScan = "{c:cyan}Scan";
    const String txtTo = "{c:muted}to";
    const String txtJoin = "{c:cyan}join";
    const String txtPress = "{c:warn}Press";
    const String txtStart = "{b}{c:gold}START";
    const String txtGame = "{c:warn}GAME";
    const String txtGoal = "{b}{c:gold}GOAL!";
    const String txtP1Wins = "{b}{c:cyan}P1 WINS!";
    const String txtP2Wins = "{b}{c:magenta}P2 WINS!";

    static void qrCallback(esp_qrcode_handle_t qrcode) {
        if (!qrMatrix) {
            qrSize = 0;
            return;
        }
        qrSize = esp_qrcode_get_size(qrcode);
        if (qrSize > QR_MAX_SIZE) qrSize = QR_MAX_SIZE; 
        for (int y = 0; y < qrSize; y++) {
            for (int x = 0; x < qrSize; x++) {
                qrMatrix[y * QR_MAX_SIZE + x] = esp_qrcode_get_module(qrcode, x, y) ? 1 : 0;
            }
        }
    }

    void updateScoreStrings() {
        char buf[8];
        snprintf(buf, sizeof(buf), "%d", score1);
        score1Str = buf;
        snprintf(buf, sizeof(buf), "%d", score2);
        score2Str = buf;
    }

    void updateCountdownString() {
        char buf[24];
        snprintf(buf, sizeof(buf), "{b}{c:white}%d", countdownValue);
        countdownStr = buf;
    }

    void resetBall(bool toP1) {
        bx = M_WIDTH / 2.0f; 
        by = M_HEIGHT / 2.0f;
        bvx = toP1 ? -BALL_INIT_VX : BALL_INIT_VX; 
        bvy = (float)random(-45, 46);
        
        if (fabsf(bvy) < 18.0f) {
            bvy = (bvy < 0.0f) ? -18.0f : 18.0f;
        }
        b_spin = 0.0f; 
    }

public:
    PongApp() {
        score1Str.reserve(4);
        score2Str.reserve(4);
        countdownStr.reserve(20);
        updateScoreStrings();
        updateCountdownString();
    }

    void onActive() override {
        unsigned long now = millis();
        p1_y = M_HEIGHT / 2.0f - padH / 2.0f;
        p2_y = M_HEIGHT / 2.0f - padH / 2.0f;
        score1 = 0; score2 = 0;
        updateScoreStrings();
        countdownValue = 3;
        updateCountdownString();

        pong_p1_ready = false; pong_p2_ready = false;
        pong_p1_dir = 0; pong_p2_dir = 0;
        pong_start_trigger = false;
        pong_end_trigger = false;
        serveToP1 = true;
        
        state = WAIT_PLAYERS;
        lastUpdate = now;
        lastBlinkOn = ((now / 500UL) % 2UL) == 0UL;
        needsRedraw = true;

        if (!qrMatrix) {
            qrMatrix = (uint8_t*)heap_caps_malloc(QR_MAX_SIZE * QR_MAX_SIZE, MALLOC_CAP_SPIRAM);
        }

        if (qrMatrix) {
            char hostLower[36];
            const char* rawHost = configManager.network.hostname.c_str();
            size_t len = strlen(rawHost);
            if (len >= sizeof(hostLower)) len = sizeof(hostLower) - 1;
            for (size_t i = 0; i < len; i++) {
                hostLower[i] = (char)tolower((unsigned char)rawHost[i]);
            }
            hostLower[len] = '\0';

            char urlBuf[64];
            snprintf(urlBuf, sizeof(urlBuf), "http://%s.local/pong", (len > 0) ? hostLower : "matrixos");

            esp_qrcode_config_t cfg = ESP_QRCODE_CONFIG_DEFAULT();
            cfg.display_func = qrCallback;
            esp_qrcode_generate(&cfg, urlBuf);
        }
    }

    bool isReadyToSwitch(float durationMultiplier = 1.0) override {
        return false; 
    }

    bool draw(DisplayManager& display, bool force) override {
        unsigned long now = millis();
        float dt = (lastUpdate == 0) ? 0.01f : (now - lastUpdate) / 1000.0f;
        if (dt > 0.03f) dt = 0.03f; // Schutz vor großen Sprüngen nach kurzen Netzwerk-Pausen
        lastUpdate = now;

        GameState oldState = state;

        // ==========================================
        // 1. SPIEL-LOGIK & TIMER 
        // ==========================================
        
        // NEU: END GAME Logik (Punkte nullen, zurück auf READY)
        if (pong_end_trigger) {
            pong_end_trigger = false;
            score1 = 0; 
            score2 = 0;
            updateScoreStrings();
            if (state != WAIT_PLAYERS) state = READY;
            needsRedraw = true;
        }

        if (state == WAIT_PLAYERS && (pong_p1_ready || pong_p2_ready)) {
            state = READY;
        }
        if (state > WAIT_PLAYERS && !pong_p1_ready && !pong_p2_ready) {
            state = WAIT_PLAYERS;
        }

        if (state == READY && pong_start_trigger) {
            pong_start_trigger = false; 
            score1 = 0; score2 = 0;
            updateScoreStrings();
            state = COUNTDOWN; 
            countdownValue = 3;
            updateCountdownString();
            stateTimer = now;
            needsRedraw = true;
        } 
        else if (state == COUNTDOWN) {
            if (now - stateTimer >= 1000UL) {
                stateTimer = now;
                countdownValue--;
                if (countdownValue <= 0) {
                    state = PLAYING;
                    resetBall(serveToP1);
                } else {
                    updateCountdownString();
                }
                needsRedraw = true;
            }
        }
        else if (state == SCORED) {
            // --- NEU: Goal Meldung auf 2 Sekunden (2000ms) verkürzt ---
            if (now - stateTimer > 2000UL) {
                state = COUNTDOWN; 
                countdownValue = 3;
                updateCountdownString();
                stateTimer = now;
                needsRedraw = true;
            }
        }
        else if (state == GAME_OVER) {
            if (now - stateTimer > 5000UL) { 
                state = READY; 
                needsRedraw = true;
            }
        }

        // Schlägerbewegung (nur rechnen & zeichnen wenn tatsächlich bewegt)
        if (state >= READY && (pong_p1_dir != 0 || pong_p2_dir != 0)) {
            float old_p1 = p1_y;
            float old_p2 = p2_y;
            p1_y = constrain(p1_y + (pong_p1_dir * PADDLE_SPEED * dt), 0.0f, (float)(M_HEIGHT - padH));
            p2_y = constrain(p2_y + (pong_p2_dir * PADDLE_SPEED * dt), 0.0f, (float)(M_HEIGHT - padH));
            if (old_p1 != p1_y || old_p2 != p2_y) needsRedraw = true;
        }

        // Ballphysik (1:1 pro gerendertem Frame mit dt -> absolut flüssig ohne Ruckler)
        if (state == PLAYING) {
            float prevBx = bx;
            bx += bvx * dt; 
            by += bvy * dt;
            
            if (by - 1.0f <= 0.0f) {
                by = 1.0f; bvy = fabsf(bvy);
                if (b_spin != 0.0f) {
                    bvy += b_spin * 12.0f; 
                    bvx += (bvx > 0.0f ? 1.0f : -1.0f) * fabsf(b_spin) * 8.0f; 
                    b_spin = 0.0f; 
                }
            } 
            else if (by + 1.0f >= M_HEIGHT - 1.0f) {
                by = M_HEIGHT - 2.0f; bvy = -fabsf(bvy);
                if (b_spin != 0.0f) {
                    bvy -= b_spin * 12.0f; 
                    bvx += (bvx > 0.0f ? 1.0f : -1.0f) * fabsf(b_spin) * 8.0f; 
                    b_spin = 0.0f; 
                }
            }
            
            // Schläger 1 (Links) inkl. Anti-Tunneling über prevBx
            if (bvx < 0.0f && bx - 1.0f <= 2.0f && prevBx >= 2.0f && by >= p1_y - 1.0f && by <= p1_y + padH + 1.0f) { 
                bvx = -bvx * 1.05f; 
                if (bvx > BALL_MAX_VX) bvx = BALL_MAX_VX; 
                bx = 4.0f; 
                
                float hitPoint = by - p1_y; 
                if (hitPoint <= 2.0f) bvy -= 30.0f; 
                else if (hitPoint >= padH - 2.0f) bvy += 30.0f; 
                
                if (pong_p1_dir != 0) {
                    b_spin = pong_p1_dir * 0.5f; 
                    bvy += pong_p1_dir * 12.0f;   
                } else b_spin = 0.0f;
            }
            
            // Schläger 2 (Rechts) inkl. Anti-Tunneling über prevBx
            if (bvx > 0.0f && bx + 1.0f >= M_WIDTH - 3.0f && prevBx <= M_WIDTH - 3.0f && by >= p2_y - 1.0f && by <= p2_y + padH + 1.0f) { 
                bvx = -bvx * 1.05f; 
                if (bvx < -BALL_MAX_VX) bvx = -BALL_MAX_VX;
                bx = M_WIDTH - 5.0f; 
                
                float hitPoint = by - p2_y;
                if (hitPoint <= 2.0f) bvy -= 30.0f;
                else if (hitPoint >= padH - 2.0f) bvy += 30.0f;
                
                if (pong_p2_dir != 0) {
                    b_spin = pong_p2_dir * 0.5f; 
                    bvy += pong_p2_dir * 12.0f;
                } else b_spin = 0.0f;
            }
            
            if (bvy > BALL_MAX_VY) bvy = BALL_MAX_VY;
            if (bvy < -BALL_MAX_VY) bvy = -BALL_MAX_VY;
            
            if (bx < 0.0f) { 
                score2++;
                updateScoreStrings();
                serveToP1 = true; stateTimer = now;
                if (score2 >= 10) state = GAME_OVER; else state = SCORED;
            }
            else if (bx > M_WIDTH) { 
                score1++;
                updateScoreStrings();
                serveToP1 = false; stateTimer = now;
                if (score1 >= 10) state = GAME_OVER; else state = SCORED;
            }
            needsRedraw = true;
        }

        // Blink-Takt im READY-Zustand nur bei tatsächlichem Wechsel neu zeichnen (2 FPS statt 100 FPS)
        bool blinkOn = ((now / 500UL) % 2UL) == 0UL;
        if (state == READY && blinkOn != lastBlinkOn) {
            lastBlinkOn = blinkOn;
            needsRedraw = true;
        }

        if (state != oldState) {
            lastBlinkOn = blinkOn;
            needsRedraw = true;
        }

        // ==========================================
        // 2. EARLY EXIT (0 FPS im Leerlauf, voller Loop-Takt beim Spielen)
        // ==========================================
        if (!needsRedraw && !force) return false;
        needsRedraw = false;

        // ==========================================
        // 3. RENDERING
        // ==========================================
        display.clear();

        if (state == WAIT_PLAYERS) {
            if (qrSize > 0 && qrMatrix) {
                int offsetX = 8;
                int offsetY = (M_HEIGHT - qrSize) / 2;

                display.fillRect(offsetX - 2, offsetY - 2, qrSize + 4, qrSize + 4, 0xFFFF);

                for (int y = 0; y < qrSize; y++) {
                    for (int x = 0; x < qrSize; x++) {
                        if (qrMatrix[y * QR_MAX_SIZE + x]) display.drawPixel(x + offsetX, y + offsetY, 0x0000);
                    }
                }

                int tx = offsetX + qrSize + (M_WIDTH - (offsetX + qrSize)) / 2;
                
                int lineH = richText.getLineHeight(fontSmall);
                int totalH = (lineH * 3) + 4; 
                int startY = (M_HEIGHT - totalH) / 2 + richText.getBaselineOffset(fontSmall);
                
                int w1 = richText.getTextWidth(display, txtScan, fontSmall);
                richText.drawString(display, tx - w1/2, startY, txtScan, fontSmall);

                int w2 = richText.getTextWidth(display, txtTo, fontSmall);
                richText.drawString(display, tx - w2/2, startY + lineH + 2, txtTo, fontSmall);

                int w3 = richText.getTextWidth(display, txtJoin, fontSmall);
                richText.drawString(display, tx - w3/2, startY + (lineH + 2) * 2, txtJoin, fontSmall);
            }
        } else {
            if (state >= READY) {
                uint16_t darkCyan = display.color565(0, 110, 110);    
                uint16_t darkMagenta = display.color565(110, 0, 110); 
                
                int baseOffset = richText.getBaselineOffset(fontMedium);
                int yCenter = (M_HEIGHT / 2) + (baseOffset / 2); 
                
                int w1 = richText.getTextWidth(display, score1Str, fontMedium);
                richText.drawString(display, M_WIDTH/2 - 12 - w1, yCenter, score1Str, fontMedium, darkCyan);
                richText.drawString(display, M_WIDTH/2 + 12, yCenter, score2Str, fontMedium, darkMagenta);
            }

            for(int i=0; i<M_HEIGHT; i+=4) display.drawFastVLine(M_WIDTH/2, i, 2, display.color565(70, 70, 70)); 
            
            if (pong_p1_ready) {
                int ip1 = (int)roundf(p1_y);
                display.fillRect(1, ip1 + 1, 2, padH - 2, 0x07FF);
                display.drawPixel(1, ip1, display.color565(0, 150, 150));
                display.drawPixel(1, ip1 + padH - 1, display.color565(0, 150, 150));
            }
            if (pong_p2_ready) {
                int ip2 = (int)roundf(p2_y);
                display.fillRect(M_WIDTH-3, ip2 + 1, 2, padH - 2, 0xF81F);
                display.drawPixel(M_WIDTH-2, ip2, display.color565(150, 0, 150));
                display.drawPixel(M_WIDTH-2, ip2 + padH - 1, display.color565(150, 0, 150));
            }
            
            if (state == PLAYING) {
                int ix = (int)roundf(bx); 
                int iy = (int)roundf(by);
                uint16_t cWhite = 0xFFFF;
                uint16_t cGray = display.color565(180, 180, 180);
                uint16_t cDark = display.color565(70, 70, 70);
                
                display.drawPixel(ix, iy, cWhite);
                display.drawPixel(ix - 1, iy, cGray); 
                display.drawPixel(ix + 1, iy, cGray);
                display.drawPixel(ix, iy - 1, cGray); 
                display.drawPixel(ix, iy + 1, cGray);
                
                display.drawPixel(ix - 1, iy - 1, cDark); 
                display.drawPixel(ix + 1, iy - 1, cDark);
                display.drawPixel(ix - 1, iy + 1, cDark); 
                display.drawPixel(ix + 1, iy + 1, cDark);
            }
            
            if (state == READY) {
                richText.drawCentered(display, 18, txtPress, fontSmall);
                if (blinkOn) {
                    richText.drawCentered(display, 32, txtStart, fontSmall);
                }
                richText.drawCentered(display, 46, txtGame, fontSmall);
            }
            else if (state == COUNTDOWN) {
                richText.drawCentered(display, 35, countdownStr, fontMedium);
            }
            else if (state == SCORED) {
                richText.drawCentered(display, 35, txtGoal, fontMedium); 
            }
            else if (state == GAME_OVER) {
                if (score1 >= 10) richText.drawCentered(display, 35, txtP1Wins, fontSmall);
                else richText.drawCentered(display, 35, txtP2Wins, fontSmall);
            }
        }
        return true;
    }
    int getPriority() override { return 10; }
};

uint8_t* PongApp::qrMatrix = nullptr;
int PongApp::qrSize = 0;