// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 RTC 编译时间与串口读数
 *
 * 用 pio run -e papercolor-max-rtc 编译。每次启动都会把编译电脑当时的日期和时间写入板载 RX8130CE。
 * 打开 115200 波特率串口，每秒可看到一行从 RTC 读出的时间，格式为 YYYY-MM-DD HH:MM:SS。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <time.h>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
constexpr char buildTime[] = __DATE__ " " __TIME__;

bool setRtcFromBuildTime() {
  tm compiled{};
  if (!strptime(buildTime, "%b %d %Y %H:%M:%S", &compiled)) return false;
  m5::rtc_datetime_t value{compiled};
  value.date.weekDay = -1;  // __DATE__ 不含星期，由 M5Unified 根据日期计算。
  return M5.Rtc.setDateTime(value);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_mic = false;
  cfg.internal_spk = false;
  cfg.internal_imu = false;
  cfg.internal_rtc = true;
  M5.begin(cfg);

  const auto board = M5.getBoard();
  if (board != m5::board_t::board_M5PaperColorMax) {
    Serial.printf("Unsupported board ID %u\n", unsigned(board));
    while (true) delay(1000);
  }
  if (!M5.Rtc.isEnabled() || !setRtcFromBuildTime()) {
    Serial.println("RX8130CE setup failed");
    while (true) delay(1000);
  }
  Serial.printf("PaperColor Max board=%u | RTC set to build time %s\n", unsigned(board), buildTime);
}

void loop() {
  static TickType_t lastRead = xTaskGetTickCount();
  m5::rtc_datetime_t now;
  if (M5.Rtc.getDateTime(&now)) {
    Serial.printf("RTC %04d-%02d-%02d %02d:%02d:%02d\n",
                  now.date.year, now.date.month, now.date.date,
                  now.time.hours, now.time.minutes, now.time.seconds);
  } else {
    Serial.println("RX8130CE read failed");
  }
  vTaskDelayUntil(&lastRead, pdMS_TO_TICKS(1000));
}
