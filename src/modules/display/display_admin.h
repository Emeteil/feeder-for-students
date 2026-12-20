#pragma once

void openAdminMain() {
  currentState = STATE_ADMIN_MAIN;
  renderImage(nastroiki);

  tft.setTextColor(TFT_BLACK, TFT_YELLOW);
  tft.setTextDatum(MC_DATUM);

  String wifiStatus = State.wifiConnected ? ("OK: " + WiFi.SSID()) : "OFFLINE";
  tft.drawString(wifiStatus, 328, 116, 2);

  String ipStr = State.wifiConnected ? WiFi.localIP().toString() : "0.0.0.0";
  tft.drawString(ipStr, 328, 164, 2);

  tft.setTextDatum(TL_DATUM);
}

void redrawStockValue(int row, int val) {
  int yCenters[3] = {118, 191, 265};
  int yc = yCenters[row];

  tft.fillRect(255, yc - 14, 145, 28, TFT_YELLOW);
  tft.setTextColor(TFT_BLACK, TFT_YELLOW);
  tft.setTextDatum(MC_DATUM);
  tft.drawString(String(val), 328, yc, 4);
  tft.setTextDatum(TL_DATUM);
}

void openAdminStock() {
  currentState = STATE_ADMIN_STOCK;
  renderImage(kolichestvo);
  redrawStockValue(0, stockEasy);
  redrawStockValue(1, stockMed);
  redrawStockValue(2, stockHard);
}

void openAdminTest() {
  showingTestMsg = false;
  currentState = STATE_ADMIN_TEST;
  renderImage(test);
}

void runDispenseTest(int level) {
  int yCenters[3] = {118, 191, 265};
  int yc = yCenters[level - 1];

  tft.fillRect(208, yc - 16, 240, 32, TFT_YELLOW);
  tft.setTextColor(TFT_RED, TFT_YELLOW);
  tft.setTextDatum(MC_DATUM);
  tft.drawString("TEST SLOT #" + String(level) + "...", 328, yc, 2);
  tft.setTextDatum(TL_DATUM);

  showingTestMsg = true;
  testMsgTimer = millis();

  // отправляем событие на тестовую выдачу
  EventBus::Event ev = {EventBus::EventType::DispenseRequested, level};
  EventBus::Publish(ev);
}

void handleAdminTouch(int tx, int ty) {
  if (currentState == STATE_ADMIN_MAIN) {
    if (tx >= 355 && ty <= 35) startNewGame();
    else if (tx >= 15 && tx <= 460 && ty >= 35 && ty <= 82) openAdminStock();
    else if (tx >= 15 && tx <= 460 && ty >= 195 && ty <= 242) openAdminTest();
    else if (tx >= 15 && tx <= 460 && ty >= 252 && ty <= 300) {
      mistakesCount = 0;
      chosenLevel = 0;
      inputCode = "";
      tft.fillRect(205, 98, 245, 36, TFT_YELLOW);
      tft.setTextColor(TFT_DARKGREEN, TFT_YELLOW);
      tft.setTextDatum(MC_DATUM);
      tft.drawString("Session Reset!", 328, 116, 2);
      tft.setTextDatum(TL_DATUM);
    }
  }
  else if (currentState == STATE_ADMIN_STOCK) {
    if (tx <= 125 && ty <= 35) openAdminMain();
    else if (tx >= 355 && ty <= 35) startNewGame();
    else if (ty >= 98 && ty <= 138) {
      if (tx >= 200 && tx <= 250 && stockEasy > 0) { stockEasy--; redrawStockValue(0, stockEasy); }
      else if (tx >= 405 && tx <= 455 && stockEasy < 9) { stockEasy++; redrawStockValue(0, stockEasy); }
    }
    else if (ty >= 171 && ty <= 211) {
      if (tx >= 200 && tx <= 250 && stockMed > 0) { stockMed--; redrawStockValue(1, stockMed); }
      else if (tx >= 405 && tx <= 455 && stockMed < 9) { stockMed++; redrawStockValue(1, stockMed); }
    }
    else if (ty >= 245 && ty <= 285) {
      if (tx >= 200 && tx <= 250 && stockHard > 0) { stockHard--; redrawStockValue(2, stockHard); }
      else if (tx >= 405 && tx <= 455 && stockHard < 9) { stockHard++; redrawStockValue(2, stockHard); }
    }
  }
  else if (currentState == STATE_ADMIN_TEST) {
    if (tx <= 125 && ty <= 35) openAdminMain();
    else if (tx >= 355 && ty <= 35) startNewGame();
    else if (tx >= 200 && tx <= 455 && ty >= 98 && ty <= 138) runDispenseTest(1);
    else if (tx >= 200 && tx <= 455 && ty >= 171 && ty <= 211) runDispenseTest(2);
    else if (tx >= 200 && tx <= 455 && ty >= 245 && ty <= 285) runDispenseTest(3);
  }
}
