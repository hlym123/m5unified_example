// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 BMI270 六轴数据输出
 *
 * 用 pio run -e papercolor-max-imu 编译。打开 115200 波特率串口，每 100 毫秒（10 Hz）输出一行。
 * 每行按 X、Y、Z 顺序打印三轴加速度（g）和三轴角速度（°/s），前面的毫秒数可用于核对间隔。
 * 两组数据都使用板级坐标系。板 X = −传感器 Y，板 Y = −传感器 X，板 Z = −传感器 Z。
 * 静置时合加速度约为 1 g，角速度接近 0。缓慢翻转样机时，重力在各轴的分量和转动时的角速度都会变化。
 */

#include <Arduino.h>
#include <M5Unified.h>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_mic = false;
  cfg.internal_spk = false;
  cfg.internal_rtc = false;
  cfg.internal_imu = true;
  M5.begin(cfg);

  const auto board = M5.getBoard();
  if (board != m5::board_t::board_M5PaperColorMax) {
    Serial.printf("Unsupported board ID %u\n", unsigned(board));
    while (true) delay(1000);
  }
  if (M5.Imu.getType() != m5::imu_bmi270) {
    Serial.println("BMI270 not found");
    while (true) delay(1000);
  }
  Serial.printf("PaperColor Max board=%u | BMI270 | 10 Hz\n", unsigned(board));
}

void loop() {
  static TickType_t lastSample = xTaskGetTickCount();
  vTaskDelayUntil(&lastSample, pdMS_TO_TICKS(100));

  constexpr auto required = m5::IMU_Class::sensor_mask_accel | m5::IMU_Class::sensor_mask_gyro;
  const auto updated = M5.Imu.update();
  if ((updated & required) != required) {
    Serial.println("BMI270: no fresh six-axis sample");
    return;
  }

  const auto& data = M5.Imu.getImuData();
  Serial.printf("[%lu ms] accel[g] X=%.3f Y=%.3f Z=%.3f  gyro[deg/s] X=%.2f Y=%.2f Z=%.2f\n",
                millis(), data.accel.x, data.accel.y, data.accel.z,
                data.gyro.x, data.gyro.y, data.gyro.z);
}
