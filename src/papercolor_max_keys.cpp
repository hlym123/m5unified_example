// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 按键切换六色纯色画面
 *
 * 用 pio run -e papercolor-max-keys 编译。上电自动识别板号 36，首先全屏显示红色。
 * 短按 A（KEY2，G9）切到下一色，短按 B（KEY1，G3）切到上一色。红屏按 A 应变黄，再按 B 应回到红色。
 * 在 115200 波特率串口发送 n 或 p 也可切色，发送 ? 可查看板号、分辨率和 PSRAM 容量。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <lgfx/v1/panel/Panel_PV61522.hpp>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example must use hardware board detection"
#endif

namespace {
struct Color {
  const char* name;
  uint16_t value;
};
constexpr Color colors[] = {
  {"white", TFT_WHITE}, {"black", TFT_BLACK}, {"red", TFT_RED},
  {"yellow", TFT_YELLOW}, {"blue", TFT_BLUE}, {"green", TFT_GREEN},
};
constexpr int color_count = sizeof colors / sizeof colors[0];
int selected = 2;
QueueHandle_t requests;

void reportBoard() {
  Serial.printf("board=%u display_board=%u fixed_board=%u size=%dx%d psram=%u bytes\n",
                unsigned(M5.getBoard()), unsigned(M5.Display.getBoard()),
                unsigned(M5.Display.getFixedBoard()), M5.Display.width(), M5.Display.height(),
                unsigned(ESP.getPsramSize()));
}

void refreshTask(void*) {
  auto panel = static_cast<lgfx::Panel_PV61522*>(M5.Display.panel());
  int index;
  while (xQueueReceive(requests, &index, portMAX_DELAY) == pdTRUE) {
    const uint32_t start = millis();
    Serial.printf("refresh %s start\n", colors[index].name);
    M5.Display.fillScreen(colors[index].value);
    const bool ok = panel->refresh();
    Serial.printf("refresh %s %s %lu ms\n", colors[index].name, ok ? "OK" : "FAILED",
                  static_cast<unsigned long>(millis() - start));
  }
}

void changeColor(int step, const char* source) {
  selected = (selected + step + color_count) % color_count;
  Serial.printf("%s -> %s\n", source, colors[selected].name);
  xQueueOverwrite(requests, &selected);
}
}

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_spk = false;
  cfg.internal_mic = false;
  M5.begin(cfg);
  reportBoard();
  if (M5.getBoard() != m5::board_t::board_M5PaperColorMax ||
      M5.Display.getBoard() != m5::board_t::board_M5PaperColorMax ||
      M5.Display.getFixedBoard() != m5::board_t::board_unknown ||
      M5.Display.width() != 1200 || M5.Display.height() != 1600) {
    Serial.println("PaperColor Max was not detected");
    return;
  }
  M5.Display.setAutoDisplay(false);
  requests = xQueueCreate(1, sizeof selected);
  if (!requests || xTaskCreate(refreshTask, "color refresh", 4096, nullptr, 1, nullptr) != pdPASS) {
    if (requests) vQueueDelete(requests);
    requests = nullptr;
    Serial.println("Cannot start refresh task");
    return;
  }
  Serial.println("KEY1/p previous, KEY2/n next, ? board info");
  xQueueOverwrite(requests, &selected);
}

void loop() {
  M5.update();
  const int c = Serial.read();
  if (c == '?') reportBoard();
  if (requests) {
    if (M5.BtnB.wasPressed()) changeColor(-1, "KEY1");
    if (M5.BtnA.wasPressed()) changeColor(1, "KEY2");
    if (c == 'p') changeColor(-1, "serial");
    if (c == 'n') changeColor(1, "serial");
  }
  delay(5);
}
