// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 六色图片翻页
 *
 * 用 pio run -e papercolor-max-gallery 编译，生成的固件内置三张 1200 × 1600 的 PNG 图片。
 * 上电显示灯塔。短按 A（G9）依次显示树蛙、电车，再回到灯塔。短按 B（G3）反向翻页。
 * 全刷期间连续按键，当前刷新完成后显示最后选中的图片。115200 波特率串口打印图名、刷新结果和耗时。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <lgfx/v1/panel/Panel_PV61522.hpp>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
extern const uint8_t lighthouseStart[] asm("_binary_assets_papercolor_max_lighthouse_png_start");
extern const uint8_t lighthouseEnd[]   asm("_binary_assets_papercolor_max_lighthouse_png_end");
extern const uint8_t frogStart[]       asm("_binary_assets_papercolor_max_tree_frog_png_start");
extern const uint8_t frogEnd[]         asm("_binary_assets_papercolor_max_tree_frog_png_end");
extern const uint8_t tramStart[]       asm("_binary_assets_papercolor_max_night_tram_png_start");
extern const uint8_t tramEnd[]         asm("_binary_assets_papercolor_max_night_tram_png_end");

struct Page {
  const char* name;
  const uint8_t* begin;
  const uint8_t* end;
};
const Page pages[] = {
  {"lighthouse", lighthouseStart, lighthouseEnd},
  {"tree_frog", frogStart, frogEnd},
  {"night_tram", tramStart, tramEnd},
};
constexpr int pageCount = sizeof(pages) / sizeof(pages[0]);
int selected = 0;
QueueHandle_t requests = nullptr;

void refreshTask(void*) {
  auto* panel = static_cast<lgfx::Panel_PV61522*>(M5.Display.panel());
  int shown = -1;
  int index;
  while (xQueueReceive(requests, &index, portMAX_DELAY) == pdTRUE) {
    if (index == shown) continue;
    const Page& page = pages[index];
    const unsigned long start = millis();
    Serial.printf("page %d/%d %s start\n", index + 1, pageCount, page.name);
    if (!M5.Display.drawPng(page.begin, page.end - page.begin, 0, 0)) {
      Serial.printf("page %d/%d %s PNG decode failed\n", index + 1, pageCount, page.name);
      shown = -1;
      continue;
    }
    const bool ok = panel->refresh();
    shown = ok ? index : -1;
    Serial.printf("page %d/%d %s %s %lu ms\n", index + 1, pageCount, page.name,
                  ok ? "OK" : "refresh failed", millis() - start);
  }
}

void turnPage(int step, const char* key) {
  selected = (selected + step + pageCount) % pageCount;
  Serial.printf("%s -> %d/%d %s\n", key, selected + 1, pageCount, pages[selected].name);
  // Keep the last selection if several presses arrive during one full refresh.
  xQueueOverwrite(requests, &selected);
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
      M5.Display.width() != 1200 || M5.Display.height() != 1600) {
    Serial.println("PaperColor Max portrait display required");
    return;
  }
  M5.Display.setAutoDisplay(false);
  requests = xQueueCreate(1, sizeof(selected));
  if (!requests || xTaskCreate(refreshTask, "gallery", 8192, nullptr, 1, nullptr) != pdPASS) {
    if (requests) vQueueDelete(requests);
    requests = nullptr;
    Serial.println("Cannot start gallery task");
    return;
  }
  Serial.println("ButtonA (G9) next, ButtonB (G3) previous");
  xQueueOverwrite(requests, &selected);
}

void loop() {
  M5.update();
  if (requests) {
    if (M5.BtnA.wasPressed()) turnPage(1, "ButtonA");
    else if (M5.BtnB.wasPressed()) turnPage(-1, "ButtonB");
  }
  delay(5);
}
