// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 六色算法绘图
 *
 * 用 pio run -e papercolor-max-patterns 编译。ESP32 上电后逐行计算并显示曼德勃罗分形。
 * 短按 A（G9）依次切换到万花筒、地形等高线，再回到分形。短按 B（G3）反向翻页。
 * 115200 波特率串口分别打印绘图和全刷耗时，发送 ? 可查看当前页和每幅图成功刷新的次数。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <lgfx/v1/panel/Panel_PV61522.hpp>
#include "papercolor_max_patterns.hpp"

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
using namespace papercolor_patterns;
constexpr uint16_t colors[] = {TFT_BLACK, TFT_WHITE, TFT_RED, TFT_YELLOW, TFT_BLUE, TFT_GREEN};
QueueHandle_t requests = nullptr;
int shown = -1;
unsigned int frames[count] = {};

// Poll keys while the panel is busy. The last requested page is drawn next.
void readButtons(void*) {
  int selected = 0;
  for (;;) {
    M5.update();
    int step = 0;
    if (M5.BtnA.wasPressed()) step = 1;
    else if (M5.BtnB.wasPressed()) step = -1;
    if (step) {
      selected = (selected + step + count) % count;
      Serial.printf("Button%c -> %d/%d %s\n", step > 0 ? 'A' : 'B', selected + 1, count,
                    drawings[selected].name);
      xQueueOverwrite(requests, &selected);
    }
    delay(5);
  }
}

void drawPage(int index) {
  const Drawing& drawing = drawings[index];
  Serial.printf("page %d/%d %s start\n", index + 1, count, drawing.name);
  const unsigned long start = millis();
  M5.Display.startWrite();
  for (int y = 0; y < height; y += cell) {
    renderRow(drawing, y, [y](int x, int w, Ink ink) {
      M5.Display.writeFillRect(x, y, w, cell, colors[ink]);
    });
    if (y % 64 == 0) delay(1);
  }
  M5.Display.endWrite();
  const unsigned long ready = millis();
  const bool ok = static_cast<lgfx::Panel_PV61522*>(M5.Display.panel())->refresh();
  shown = ok ? index : -1;
  if (ok) ++frames[index];
  Serial.printf("page %d/%d %s %s draw=%lu ms refresh=%lu ms\n", index + 1, count,
                drawing.name, ok ? "OK" : "FAILED", ready - start, millis() - ready);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_spk = false;
  cfg.internal_mic = false;
  M5.begin(cfg);
  Serial.printf("board=%u size=%dx%d\n", unsigned(M5.getBoard()), M5.Display.width(), M5.Display.height());
  if (M5.getBoard() != m5::board_t::board_M5PaperColorMax ||
      M5.Display.width() != width || M5.Display.height() != height) {
    Serial.println("PaperColor Max portrait display required");
    return;
  }
  M5.Display.setAutoDisplay(false);
  requests = xQueueCreate(1, sizeof(int));
  if (!requests) {
    Serial.println("Cannot create page queue");
    return;
  }
  int first = 0;
  xQueueOverwrite(requests, &first);
  if (xTaskCreate(readButtons, "pattern keys", 4096, nullptr, 1, nullptr) != pdPASS) {
    vQueueDelete(requests);
    requests = nullptr;
    Serial.println("Cannot start button task");
    return;
  }
  Serial.println("ButtonA (G9) next, ButtonB (G3) previous, ? for completed frames");
}

void loop() {
  if (!requests) { delay(100); return; }
  int index;
  if (xQueueReceive(requests, &index, pdMS_TO_TICKS(20)) == pdTRUE && index != shown) drawPage(index);
  if (Serial.read() == '?') {
    Serial.printf("status board=%u shown=%d", unsigned(M5.getBoard()), shown + 1);
    for (int i = 0; i < count; ++i) Serial.printf(" %s=%u", drawings[i].name, frames[i]);
    Serial.println();
  }
}
