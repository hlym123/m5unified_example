#pragma once
#include <algorithm>
#include <cassert>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <vector>
#include "lgfx/v1/Panel.hpp"

#define ESP_LOGE(...) ((void)0)
static int task = 1;
using SemaphoreHandle_t = int*;
constexpr int pdTRUE = 1;
inline int* xSemaphoreCreateMutex() { return new int(0); }
inline void vSemaphoreDelete(int* m) { delete m; }
inline int xSemaphoreTake(int* m, int) { if (*m) return 0; *m = task; return 1; }
inline int xSemaphoreGetMutexHolder(int* m) { return *m; }
inline int xTaskGetCurrentTaskHandle() { return task; }
inline void xSemaphoreGive(int* m) { assert(*m == task); *m = 0; }

namespace lgfx { inline namespace v1 {
  enum class pin_mode_t { input, output };
  static bool level[49];
  static uint32_t now, busy_until;
  static int omit = -1, stuck = -1;
  static size_t allocated;
  inline void* heap_alloc_psram(size_t n) { allocated = n; return malloc(n); }
  inline void* heap_alloc_dma(size_t n) { return malloc(n); }
  inline void heap_free(void* p) { free(p); }
  inline void gpio_hi(int p) { level[p] = true; }
  inline void gpio_lo(int p) { level[p] = false; }
  inline void pinMode(int, pin_mode_t) {}
  inline uint32_t millis() { return now; }
  inline void delay(int t) { now += t; }
  inline void task_delay(int t) { now += t; }
  inline bool gpio_in(int p) { assert(p == 11); return now >= busy_until; }

  struct HostBus {
    std::vector<int> commands;
    std::vector<uint8_t> halves[2];
    int last = -1;
    uint32_t clock = 20000000;
    uint32_t getClock() const { return clock; }
    void setClock(uint32_t freq) { assert(!active); clock = freq; }
    bool active = false, fail_read = false;
    void beginTransaction() { assert(!active); active = true; }
    void endTransaction() { assert(active); active = false; }
    void wait() {}
    void writeCommand(uint8_t cmd, int bits) {
      assert(active && bits == 8 && !level[46] && (!level[6] || !level[13]));
      last = cmd;
      commands.push_back(cmd);
      if (cmd == 4 || cmd == 0x12 || cmd == 2 || cmd == 0x42 || cmd == 0x43) {
        busy_until = (stuck == cmd) ? UINT32_MAX : now + (omit == cmd ? 0 : 4);
      }
    }
    void writeBytes(const uint8_t* data, size_t len, bool, bool) {
      assert(active);
      if (last == 0x42) {
        assert(clock == 1000000 && !level[13] && level[6]);
        assert(len == 3 && data[0] == 0x40 && data[1] == 0 && data[2] == 0);
      }
      if (!level[46] && last == 0x10) {
        assert(level[6] != level[13] && len == 300);
        auto& stream = halves[level[13]];
        stream.insert(stream.end(), data, data + len);
      }
    }
    void beginRead() { assert(active && !level[13] && level[6]); }
    bool readBytes(uint8_t* rx, size_t n, bool) {
      if (fail_read) return false;
      if (level[46]) { memset(rx, 0x5a, n); return true; }
      assert(clock == 1000000 && last == 0x43 && n == 2); rx[0] = 0xfc; rx[1] = 0x80; return true;
    }
    void endRead() {}
  };

  struct Panel_Device : IPanel {
    struct { int panel_width=1200, panel_height=1600, offset_rotation=0, pin_cs=13, pin_rst=10, pin_busy=11; } _cfg;
    uint8_t _internal_rotation = 0;
    HostBus* _bus;
    virtual bool init(bool) { return true; }
    void rst_control(bool high) { level[10] = high; if (!high) busy_until = now; }
    void writeCommand(uint32_t, uint_fast8_t) override {}
    void writeData(uint32_t, uint_fast8_t) override {}
    void initDMA() override {}
    void waitDMA() override {}
    bool dmaBusy() override { return false; }
    bool isReadable() const override { return true; }
    bool isBusShared() const override { return true; }
    void writeImageARGB(uint_fast16_t,uint_fast16_t,uint_fast16_t,uint_fast16_t,pixelcopy_t*) override {}
    void copyRect(uint_fast16_t,uint_fast16_t,uint_fast16_t,uint_fast16_t,uint_fast16_t,uint_fast16_t) override {}
    void cs_control(bool) {}
  };
} }
