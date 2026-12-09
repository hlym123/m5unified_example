// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 AHT20 温湿度读取
 *
 * 断电接好 JP6 传感器小板，使用 pio run -e papercolor-max-aht20 编译。
 * 打开 115200 波特率串口。程序每秒通过板载 I²C（SDA G1，SCL G2）读取一次 AHT20。
 * 正常时输出 7 位地址 0x38、温度（°C）和相对湿度（%RH）。通信失败或 CRC 校验失败时会提示并继续重试。
 */

#include <Arduino.h>
#include <M5Unified.h>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
constexpr uint8_t address = 0x38;
constexpr uint32_t busHz = 100000;
constexpr uint8_t busyBit = 0x80;
constexpr uint8_t calibratedBit = 0x08;

bool readSensor(uint8_t* buffer, size_t size) {
  auto& bus = M5.In_I2C;
  if (!bus.start(address, true, busHz)) return false;
  const bool read = bus.read(buffer, size, true);
  return bus.stop() && read;
}

bool sendCommand(uint8_t command, uint8_t parameter) {
  auto& bus = M5.In_I2C;
  if (!bus.start(address, false, busHz)) return false;
  const uint8_t bytes[] = { command, parameter, 0x00 };
  const bool written = bus.write(bytes, sizeof bytes);
  return bus.stop() && written;
}

uint8_t crc8(const uint8_t* data, size_t size) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < size; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc << 1) ^ ((crc & 0x80) ? 0x31 : 0);
    }
  }
  return crc;
}

void reportMeasurement() {
  uint8_t status;
  if (!readSensor(&status, sizeof status)) {
    Serial.println("AHT20 0x38: status read failed (check JP6)");
    return;
  }
  if (!(status & calibratedBit)) {
    if (!sendCommand(0xBE, 0x08)) {
      Serial.println("AHT20 0x38: initialization failed");
      return;
    }
    delay(10);
  }
  if (!sendCommand(0xAC, 0x33)) {
    Serial.println("AHT20 0x38: measurement trigger failed");
    return;
  }

  delay(80);
  const uint32_t waitStarted = millis();
  do {
    if (!readSensor(&status, sizeof status)) {
      Serial.println("AHT20 0x38: measurement status read failed");
      return;
    }
    if (!(status & busyBit)) break;
    delay(5);
  } while (millis() - waitStarted < 200);
  if (status & busyBit) {
    Serial.println("AHT20 0x38: measurement timeout");
    return;
  }

  uint8_t data[7];
  if (!readSensor(data, sizeof data)) {
    Serial.println("AHT20 0x38: measurement read failed");
    return;
  }
  if (crc8(data, sizeof data - 1) != data[6]) {
    Serial.println("AHT20 0x38: CRC mismatch");
    return;
  }
  if ((data[0] & (busyBit | calibratedBit)) != calibratedBit) {
    Serial.println("AHT20 0x38: invalid measurement status");
    return;
  }

  // 湿度和温度各占 20 位，共用 data[3] 的高、低半字节。
  const uint32_t humidityRaw = (uint32_t(data[1]) << 12) | (uint32_t(data[2]) << 4) | (data[3] >> 4);
  const uint32_t temperatureRaw = (uint32_t(data[3] & 0x0F) << 16) | (uint32_t(data[4]) << 8) | data[5];
  const float humidity = humidityRaw * (100.0f / 1048576.0f);
  const float temperature = temperatureRaw * (200.0f / 1048576.0f) - 50.0f;
  Serial.printf("[%lu ms] AHT20 addr7=0x%02X temperature=%.2f C humidity=%.2f %%RH\n",
                millis(), unsigned(address), temperature, humidity);
}
}  // namespace

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_mic = false;
  cfg.internal_spk = false;
  cfg.internal_rtc = false;
  cfg.internal_imu = false;
  M5.begin(cfg);

  const auto board = M5.getBoard();
  if (board != m5::board_t::board_M5PaperColorMax || !M5.In_I2C.isEnabled()) {
    Serial.printf("Unsupported board or internal I2C unavailable (board=%u)\n", unsigned(board));
    while (true) delay(1000);
  }
  Serial.printf("PaperColor Max board=%u | JP6 SDA=G%d SCL=G%d | AHT20 1 Hz\n",
                unsigned(board), int(M5.In_I2C.getSDA()), int(M5.In_I2C.getSCL()));
  delay(100);
}

void loop() {
  static TickType_t lastRead = xTaskGetTickCount();
  reportMeasurement();
  vTaskDelayUntil(&lastRead, pdMS_TO_TICKS(1000));
}
