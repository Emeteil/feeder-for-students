#include "display.h"

#include <Arduino.h>
#include <pgmspace.h>
#include <WiFi.h>
#include <SPI.h>
#include <Wire.h>
#include <TFT_eSPI.h>
#include <TJpg_Decoder.h>
#include <Adafruit_FT6206.h>

#include "../../core/app_state.h"
#include "../../core/event_bus.h"
#include "../../core/pins.h"

#include "slide1.h"
#include "slide2.h"
#include "vibor_urovna.h"
#include "ojidanie.h"
#include "one_oshibka.h"
#include "two_oshibka.h"
#include "three_oshibka.h"
#include "null_popitok.h"
#include "good_legkoe.h"
#include "good_sred.h"
#include "good_hard.h"
#include "prizi_1.h"
#include "prizi_2.h"
#include "prizi_3.h"
#include "prizi_4.h"
#include "prizi_5.h"
#include "prizi_6.h"
#include "parol.h"
#include "oshibka.h"
#include "nastroiki.h"
#include "kolichestvo.h"
#include "test.h"
#include "isteklo.h"
#include "RusFont.h"

namespace Display {
  namespace {
    const String adminPin = "7777";

    enum GameState {
      STATE_OFFLINE,
      STATE_START,
      STATE_QR,
      STATE_LEVEL_SELECT,
      STATE_WAIT_BOT,
      STATE_NO_PRIZE,
      STATE_KEYPAD,
      STATE_WIN,
      STATE_LOSE,
      STATE_ERROR,
      STATE_TIMEOUT,
      STATE_ADMIN_MAIN,
      STATE_ADMIN_STOCK,
      STATE_ADMIN_TEST
    };

    TFT_eSPI tft = TFT_eSPI();
    Adafruit_FT6206 ctp = Adafruit_FT6206();
    TFT_eSprite clockSprite = TFT_eSprite(&tft);

    GameState currentState = STATE_OFFLINE;

    int stockEasy = 3;
    int stockMed  = 3;
    int stockHard = 3;

    int chosenLevel = 0;
    int mistakesCount = 0;
    int pinAttempts = 0;
    String inputCode = "";

    unsigned long myTimer = 0;
    unsigned long activityTimer = 0;
    unsigned long animTimer = 0;
    unsigned long lastTouchTime = 0;
    int clockAngle = 0;

    bool showingPinMsg = false;
    bool pinMsgFatal = false;
    unsigned long pinMsgTimer = 0;

    bool showingTestMsg = false;
    unsigned long testMsgTimer = 0;

    int secretTaps = 0;
    unsigned long lastTapTime = 0;
    bool isAdminLogin = false;

    bool drawJpgBlock(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
      if (y >= tft.height()) return false;
      tft.pushImage(x, y, w, h, bitmap);
      return true;
    }

    void renderImage(const uint8_t* imgData) {
      TJpgDec.drawJpg(0, 0, imgData, 150000);
    }

    void showOfflineScreen() {
      currentState = STATE_OFFLINE;
      renderImage(oshibka);
      tft.setTextColor(TFT_WHITE, TFT_BLACK);
      tft.setTextDatum(MC_DATUM);
      tft.drawString("Waiting for Wi-Fi...", 240, 300, 2);
      tft.setTextDatum(TL_DATUM);
    }

    void startNewGame() {
      chosenLevel = 0;
      mistakesCount = 0;
      pinAttempts = 0;
      inputCode = "";
      isAdminLogin = false;
      secretTaps = 0;
      showingPinMsg = false;
      showingTestMsg = false;
      currentState = STATE_START;
      renderImage(slide1);
    }

    void openLevelMenu() {
      currentState = STATE_LEVEL_SELECT;
      if (mistakesCount == 0) renderImage(vibor_urovna);
      else if (mistakesCount == 1) renderImage(one_oshibka);
      else if (mistakesCount == 2) renderImage(two_oshibka);
      else renderImage(three_oshibka);
    }

    void openNoPrizeAlert() {
      currentState = STATE_NO_PRIZE;
      if (stockEasy == 0 && stockMed == 0 && stockHard == 0) renderImage(oshibka);
      else if (stockEasy == 0 && stockMed == 0) renderImage(prizi_4);
      else if (stockMed == 0 && stockHard == 0) renderImage(prizi_5);
      else if (stockEasy == 0 && stockHard == 0) renderImage(prizi_6);
      else if (stockEasy == 0) renderImage(prizi_1);
      else if (stockMed == 0) renderImage(prizi_2);
      else renderImage(prizi_3);
    }

    void redrawPinBox() {
      tft.fillRect(45, 80, 365, 90, TFT_YELLOW);
      tft.setTextColor(TFT_BLACK, TFT_YELLOW);
      tft.setTextDatum(MC_DATUM);
      tft.drawString(inputCode, 228, 125, 7);
      tft.setTextDatum(TL_DATUM);
    }

    void drawPixelLine(int cx, int cy, float rad, int steps) {
      int pxSize = 5;
      for (int i = 0; i <= steps; i++) {
        int dx = round((cos(rad) * (i * pxSize)) / pxSize) * pxSize;
        int dy = round((sin(rad) * (i * pxSize)) / pxSize) * pxSize;
        clockSprite.fillRect(cx + dx - 2, cy + dy - 2, pxSize, pxSize, TFT_BLACK);
      }
    }

    void drawClockFrame(int angleDeg) {
      int r = 25;
      int size = r * 2 + 2;

      clockSprite.createSprite(size, size);
      clockSprite.fillSprite(TFT_WHITE);

      int cx = size / 2;
      int cy = size / 2;

      float minRad  = (angleDeg - 90) * 0.0174533f;
      float hourRad = (angleDeg / 12.0f - 90) * 0.0174533f;

      drawPixelLine(cx, cy, hourRad, 2);
      drawPixelLine(cx, cy, minRad, 4);

      clockSprite.pushSprite(355 - cx, 236 - cy);
      clockSprite.deleteSprite();
    }

    #include "display_admin.h"

    void onWifiConnected(const EventBus::Event& event) {
      (void)event;
      if (currentState == STATE_OFFLINE) startNewGame();
    }

    void onWifiDisconnected(const EventBus::Event& event) {
      (void)event;
      showOfflineScreen();
    }

    void handleTouch(int tx, int ty) {
      if (currentState == STATE_START) {
        if (tx <= 85 && ty <= 85) {
          if (millis() - lastTapTime > 1500) secretTaps = 0;
          secretTaps++;
          lastTapTime = millis();

          if (secretTaps >= 5) {
            secretTaps = 0;
            isAdminLogin = true;
            inputCode = "";
            showingPinMsg = false;
            currentState = STATE_KEYPAD;
            renderImage(parol);
          }
        }
        else if (tx >= 255 && tx <= 455 && ty >= 195 && ty <= 260) {
          secretTaps = 0;
          currentState = STATE_QR;
          renderImage(slide2);
        }
      }
      else if (currentState == STATE_QR) {
        openLevelMenu();
      }
      else if (currentState == STATE_LEVEL_SELECT) {
        int selected = 0;
        if (tx >= 15 && tx <= 180 && ty >= 255 && ty <= 300) selected = 1;
        else if (tx >= 150 && tx <= 320 && ty >= 190 && ty <= 235 && mistakesCount < 2) selected = 2;
        else if (tx >= 290 && tx <= 455 && ty >= 125 && ty <= 170 && mistakesCount == 0) selected = 3;

        if (selected > 0) {
          bool isOut = (selected == 1 && stockEasy <= 0) ||
                       (selected == 2 && stockMed  <= 0) ||
                       (selected == 3 && stockHard <= 0);

          if (isOut) openNoPrizeAlert();
          else {
            chosenLevel = selected;
            currentState = STATE_WAIT_BOT;
            myTimer = millis();
            animTimer = millis();
            clockAngle = 0;
            renderImage(ojidanie);
            drawClockFrame(clockAngle);
          }
        }
      }
      else if (currentState == STATE_NO_PRIZE) {
        if (tx >= 150 && tx <= 325 && ty >= 250 && ty <= 300) openLevelMenu();
      }
      else if (currentState == STATE_TIMEOUT) {
        if (tx >= 355 && ty <= 35) startNewGame();
      }
      else if (currentState == STATE_KEYPAD) {
        if (showingPinMsg) return;

        if (ty >= 195 && ty <= 245 && tx >= 20 && tx <= 460) {
          int num = constrain((tx - 20) / 44, 0, 9);
          if (inputCode.length() < 6) {
            inputCode += String(num);
            redrawPinBox();
          }
        }
        else if (tx >= 30 && tx <= 175 && ty >= 255 && ty <= 305) {
          if (isAdminLogin) {
            if (inputCode == adminPin) {
              isAdminLogin = false;
              inputCode = "";
              openAdminMain();
            }
            else startNewGame();
            return;
          }

          if (inputCode == "1234") {
            currentState = STATE_WIN;
            myTimer = millis();
            if (chosenLevel == 1) { stockEasy--; renderImage(good_legkoe); }
            else if (chosenLevel == 2) { stockMed--; renderImage(good_sred); }
            else if (chosenLevel == 3) { stockHard--; renderImage(good_hard); }

            // отправляем событие на выдачу приза
            EventBus::Event ev = {EventBus::EventType::DispenseRequested, chosenLevel};
            EventBus::Publish(ev);
          }
          else if (inputCode == "0000") {
            mistakesCount++;
            inputCode = "";
            if (mistakesCount >= 4) {
              currentState = STATE_LOSE;
              myTimer = millis();
              renderImage(null_popitok);
            }
            else openLevelMenu();
          }
          else {
            pinAttempts++;
            tft.fillRect(45, 80, 365, 90, TFT_YELLOW);
            tft.loadFont(RusFont);
            tft.setTextColor(TFT_RED, TFT_YELLOW);
            tft.setTextDatum(MC_DATUM);

            if (pinAttempts < 3) {
              tft.drawString("НЕВЕРНЫЙ КОД (" + String(pinAttempts) + "/3)", 228, 125);
              pinMsgFatal = false;
            }
            else {
              tft.drawString("ПОПЫТКИ ИСЧЕРПАНЫ!", 228, 125);
              pinMsgFatal = true;
            }
            tft.unloadFont();
            tft.setTextDatum(TL_DATUM);

            showingPinMsg = true;
            pinMsgTimer = millis();
          }
        }
        else if (tx >= 300 && tx <= 445 && ty >= 255 && ty <= 305) {
          if (inputCode.length() > 0) {
            inputCode.remove(inputCode.length() - 1);
            redrawPinBox();
          }
          else if (isAdminLogin) startNewGame();
        }
      }
      else if (currentState >= STATE_ADMIN_MAIN) {
        handleAdminTouch(tx, ty);
      }
    }
  }

  void Init() {
    pinMode(PIN_DISPLAY_RST, OUTPUT);
    digitalWrite(PIN_DISPLAY_RST, LOW);
    delay(20);
    digitalWrite(PIN_DISPLAY_RST, HIGH);
    delay(50);

    tft.init();
    tft.setRotation(1);
    tft.setSwapBytes(true);
    tft.invertDisplay(true);

    TJpgDec.setJpgScale(1);
    TJpgDec.setCallback(drawJpgBlock);

    Wire.begin(PIN_TOUCH_SDA, PIN_TOUCH_SCL);
    ctp.begin(40);

    EventBus::Subscribe(EventBus::EventType::NetworkConnected, onWifiConnected);
    EventBus::Subscribe(EventBus::EventType::NetworkDisconnected, onWifiDisconnected);

    if (State.wifiConnected) startNewGame();
    else showOfflineScreen();

    Serial.println("Display | Модуль инициализирован");
  }

  void Update() {
    unsigned long now = millis();

    // сброс надписи теста в админке без delay
    if (showingTestMsg && now - testMsgTimer >= 1000) {
      showingTestMsg = false;
      if (currentState == STATE_ADMIN_TEST) renderImage(test);
    }

    // сброс надписи ошибки пароля без delay
    if (showingPinMsg) {
      unsigned long waitTime = pinMsgFatal ? 1500 : 1000;
      if (now - pinMsgTimer >= waitTime) {
        showingPinMsg = false;
        if (pinMsgFatal) startNewGame();
        else {
          inputCode = "";
          redrawPinBox();
        }
      }
    }

    if (currentState == STATE_WAIT_BOT) {
      if (now - animTimer >= 40) {
        animTimer = now;
        clockAngle = (clockAngle + 12) % 360;
        drawClockFrame(clockAngle);
      }

      if (now - myTimer >= 2500) {
        inputCode = "";
        pinAttempts = 0;
        showingPinMsg = false;
        activityTimer = now;
        currentState = STATE_KEYPAD;
        renderImage(parol);
      }
    }
    else if (currentState == STATE_WIN || currentState == STATE_LOSE || currentState == STATE_ERROR) {
      if (now - myTimer >= 4500) startNewGame();
    }
    else if (currentState == STATE_TIMEOUT) {
      if (now - myTimer >= 4000) startNewGame();
    }
    else if ((currentState == STATE_QR || currentState == STATE_LEVEL_SELECT ||
              currentState == STATE_NO_PRIZE || currentState == STATE_KEYPAD) && !isAdminLogin) {
      if (now - activityTimer >= 60000) {
        currentState = STATE_TIMEOUT;
        myTimer = now;
        renderImage(isteklo);
      }
    }

    // опрос тачскрина без delay
    if (now - lastTouchTime < 250) return;
    if (!ctp.touched()) return;

    lastTouchTime = now;
    activityTimer = now;

    TS_Point touch = ctp.getPoint();
    int tx = constrain(touch.y, 0, 480);
    int ty = constrain(320 - touch.x, 0, 320);

    handleTouch(tx, ty);
  }
}
