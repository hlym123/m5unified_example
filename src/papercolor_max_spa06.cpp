// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 SPA06-003 气压和海拔读取
 *
 * 断电接好 JP6 传感器小板，使用 pio run -e papercolor-max-spa06 编译。
 * 打开 115200 波特率串口。程序通过 SDA G1、SCL G2 识别芯片，每秒打印气压（hPa）和估算海拔（m）。
 * 海拔默认以 1013.25 hPa 为海平面气压。需要按当地海平面气压校准时，修改 seaLevelPressureHpa。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <cmath>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
constexpr uint32_t busHz = 100000;
constexpr double seaLevelPressureHpa = 1013.25;
constexpr double scaleOsr8 = 7864320.0;
constexpr uint8_t measConfig = 0x08;
constexpr uint8_t pressureAndTemperatureReady = 0x30;
constexpr uint8_t backgroundPressureAndTemperature = 0x07;

struct PressureCoefficients {
  int32_t c00, c10, c01, c11, c20, c21, c30, c31, c40;
};

uint8_t sensorAddress;
PressureCoefficients coefficients;

int32_t signedValue(uint32_t value, unsigned bits) {
  const uint32_t sign = 1u << (bits - 1);
  return static_cast<int32_t>(value ^ sign) - static_cast<int32_t>(sign);
}

int32_t signed16(const uint8_t* data) {
  return signedValue((uint32_t(data[0]) << 8) | data[1], 16);
}

int32_t signed24(const uint8_t* data) {
  return signedValue((uint32_t(data[0]) << 16) | (uint32_t(data[1]) << 8) | data[2], 24);
}

PressureCoefficients decodeCoefficients(const uint8_t* data) {
  // SPA06-003 还包含 c31 和 c40，气压补偿使用温度原始值。
  return {
      signedValue((uint32_t(data[3]) << 12) | (uint32_t(data[4]) << 4) | (data[5] >> 4), 20),
      signedValue((uint32_t(data[5] & 0x0F) << 16) | (uint32_t(data[6]) << 8) | data[7], 20),
      signed16(data + 8), signed16(data + 10), signed16(data + 12),
      signed16(data + 14), signed16(data + 16),
      signedValue((uint32_t(data[18]) << 4) | (data[19] >> 4), 12),
      signedValue((uint32_t(data[19] & 0x0F) << 8) | data[20], 12),
  };
}

double compensatedPressurePa(const PressureCoefficients& c, const uint8_t* data) {
  const double p = signed24(data) / scaleOsr8;
  const double t = signed24(data + 3) / scaleOsr8;
  return c.c00 + p * (c.c10 + p * (c.c20 + p * (c.c30 + p * c.c40)))
               + t * (c.c01 + p * (c.c11 + p * (c.c21 + p * c.c31)));
}

double altitudeMeters(double pressureHpa) {
  return 44330.0 * (1.0 - std::pow(pressureHpa / seaLevelPressureHpa, 1.0 / 5.255));
}

uint8_t findSpa06() {
  for (uint8_t address : { 0x76, 0x77 }) {
    uint8_t id;
    if (M5.In_I2C.readRegister(address, 0x0D, &id, sizeof id, busHz) && id == 0x11) {
      return address;
    }
  }
  return 0;
}

bool waitForFlags(uint8_t address, uint8_t mask) {
  const uint32_t start = millis();
  do {
    uint8_t flags;
    if (!M5.In_I2C.readRegister(address, measConfig, &flags, sizeof flags, busHz)) return false;
    if ((flags & mask) == mask) return true;
    delay(5);
  } while (millis() - start < 1000);
  return false;
}

bool initializeSensor(uint8_t address) {
  auto& bus = M5.In_I2C;
  if (!bus.writeRegister8(address, 0x0C, 0x09, busHz)) return false;  // 软件复位
  delay(40);

  uint8_t calibration[21];
  if (!waitForFlags(address, 0xC0) ||
      !bus.readRegister(address, 0x10, calibration, sizeof calibration, busHz)) return false;

  // 气压和温度都以 8 Hz、8 倍过采样连续测量。
  if (!bus.writeRegister8(address, 0x06, 0x33, busHz) ||
      !bus.writeRegister8(address, 0x07, 0x33, busHz) ||
      !bus.writeRegister8(address, 0x09, 0x00, busHz) ||
      !bus.writeRegister8(address, measConfig, backgroundPressureAndTemperature, busHz) ||
      !waitForFlags(address, pressureAndTemperatureReady)) return false;

  coefficients = decodeCoefficients(calibration);
  return true;
}

void reportPressure() {
  uint8_t status;
  uint8_t raw[6];
  auto& bus = M5.In_I2C;
  if (!bus.readRegister(sensorAddress, measConfig, &status, sizeof status, busHz) ||
      (status & 0x07) != backgroundPressureAndTemperature ||
      !bus.readRegister(sensorAddress, 0x00, raw, sizeof raw, busHz)) {
    Serial.println("SPA06-003 measurement failed, retrying initialization");
    sensorAddress = 0;
    return;
  }

  const double pressureHpa = compensatedPressurePa(coefficients, raw) / 100.0;
  if (!(pressureHpa >= 300.0 && pressureHpa <= 1100.0)) {
    Serial.printf("SPA06-003 pressure outside sensor range: %.2f hPa\n", pressureHpa);
    return;
  }
  Serial.printf("[%lu ms] SPA06-003 addr7=0x%02X pressure=%.2f hPa altitude=%.2f m\n",
                millis(), unsigned(sensorAddress), pressureHpa, altitudeMeters(pressureHpa));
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
  Serial.printf("PaperColor Max board=%u | JP6 SDA=G%d SCL=G%d | sea-level reference %.2f hPa\n",
                unsigned(board), int(M5.In_I2C.getSDA()), int(M5.In_I2C.getSCL()), seaLevelPressureHpa);
  delay(40);
}

void loop() {
  static TickType_t lastRead = xTaskGetTickCount();
  if (sensorAddress == 0) {
    const uint8_t address = findSpa06();
    if (address == 0) {
      Serial.println("SPA06-003 not found at 0x76 or 0x77 (check JP6)");
    } else if (initializeSensor(address)) {
      sensorAddress = address;
      Serial.printf("SPA06-003 detected at 7-bit address 0x%02X, chip ID 0x11\n", unsigned(address));
    } else {
      Serial.printf("SPA06-003 initialization failed at 0x%02X\n", unsigned(address));
    }
    lastRead = xTaskGetTickCount();
  }
  if (sensorAddress != 0) reportPressure();
  vTaskDelayUntil(&lastRead, pdMS_TO_TICKS(1000));
}
