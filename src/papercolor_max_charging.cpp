// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 充电控制与实际充电状态
 *
 * 用 pio run -e papercolor-max-charging 编译。接入 USB 电源和有充电余量的电池。
 * 短按 A（G9）开启充电，短按 B（G3）关闭充电。
 * 115200 波特率串口每 2 秒打印开关回读值 enable、实际状态 actual 和 G18 电平。G18 为 0 表示正在充电，为 1 表示未充电。
 */

#include <Arduino.h>
#include <M5Unified.h>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
constexpr uint8_t chargeStatusPin = 18;  // IP2312U D1 via Q5, active low
constexpr uint32_t reportIntervalMs = 2000;
uint32_t lastReportMs;

void setCharging(bool enable) {
  const bool ok = M5.Power.setBatteryCharge(enable);
  Serial.printf("[%lu ms] %s request=%s write=%s\n", millis(),
                enable ? "ButtonA" : "ButtonB", enable ? "ON" : "OFF",
                ok ? "OK" : "FAILED");
}

const char* stateName(m5::charge_state_t state) {
  switch (state) {
    case m5::charge_state_t::charging:     return "charging";
    case m5::charge_state_t::not_charging: return "not_charging";
    case m5::charge_state_t::io_error:     return "read_error";
    default:                               return "unknown";
  }
}

void reportCharge(uint32_t now) {
  const auto actual = M5.Power.getChargeState();
  const int level = digitalRead(chargeStatusPin);
  bool enabled;
  const bool readOk = M5.Power.M5pm1.getBatteryCharge(&enabled);
  const char* enableText = readOk ? (enabled ? "ON" : "OFF") : "read_error";
  Serial.printf("[%lu ms] actual=%s enable=%s G18=%d\n",
                static_cast<unsigned long>(now), stateName(actual), enableText, level);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_spk = false;
  cfg.internal_mic = false;
  cfg.internal_rtc = false;
  cfg.internal_imu = false;
  M5.begin(cfg);

  const auto board = M5.getBoard();
  if (board != m5::board_t::board_M5PaperColorMax) {
    Serial.printf("Unsupported board ID %u\n", unsigned(board));
    while (true) delay(1000);
  }
  pinMode(chargeStatusPin, INPUT_PULLUP);
  Serial.printf("PaperColor Max board=%u | ButtonA (G9) enables, ButtonB (G3) disables\n", unsigned(board));
  lastReportMs = millis();
  reportCharge(lastReportMs);
}

void loop() {
  M5.update();
  if (M5.BtnB.wasPressed()) {
    setCharging(false);
  } else if (M5.BtnA.wasPressed()) {
    setCharging(true);
  }

  const uint32_t now = millis();
  if (now - lastReportMs >= reportIntervalMs) {
    lastReportMs = now;
    reportCharge(now);
  }
  delay(1);
}
