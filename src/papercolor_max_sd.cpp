// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 TF 卡读写与校验
 *
 * 用 pio run -e papercolor-max-sd 编译，打开 115200 波特率串口。开机时已插卡或运行中插卡都会自动测试。
 * 串口发送 s 可重测。测试通过 1-bit SDMMC 写入 4 MiB 临时文件，读回校验并打印读写耗时。
 * 测试结束会删除临时文件并卸载 TF 卡，看到 TF PASS 后即可拔卡。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <SD_MMC.h>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
constexpr int clkPin = 7;
constexpr int cmdPin = 15;
constexpr int dataPin = 16;
constexpr int detectPin = 17;
constexpr size_t testBytes = 4 * 1024 * 1024;
constexpr uint32_t debounceMs = 50;
uint32_t block[1024];

uint32_t testWord(size_t index) {
  return (static_cast<uint32_t>(index) * 0x9e3779b1u) ^ 0xa5c36e17u;
}

bool writeTestFile(int file) {
  for (size_t offset = 0; offset < testBytes; offset += sizeof block) {
    for (size_t i = 0; i < sizeof block / sizeof block[0]; ++i) {
      block[i] = testWord(offset / sizeof block[0] + i);
    }
    if (write(file, block, sizeof block) != sizeof block) {
      Serial.printf("TF write failed at byte %u\n", unsigned(offset));
      return false;
    }
  }
  return true;
}

bool verifyTestFile(int file) {
  for (size_t offset = 0; offset < testBytes; offset += sizeof block) {
    if (read(file, block, sizeof block) != sizeof block) {
      Serial.printf("TF read failed at byte %u\n", unsigned(offset));
      return false;
    }
    for (size_t i = 0; i < sizeof block / sizeof block[0]; ++i) {
      if (block[i] != testWord(offset / sizeof block[0] + i)) {
        Serial.printf("TF data mismatch at word starting at byte %u\n",
                      unsigned(offset + i * sizeof block[0]));
        return false;
      }
    }
  }
  uint8_t extra;
  if (read(file, &extra, 1) != 0) {
    Serial.println("TF end-of-file check failed");
    return false;
  }
  return true;
}

void testCard() {
  if (digitalRead(detectPin) != LOW) {
    Serial.println("TF SKIP: no card (G17=1)");
    return;
  }
  if (!SD_MMC.begin("/sdcard", true, false)) {
    Serial.println("TF FAIL: mount");
    return;
  }

  char path[] = "/sdcard/PCXXXXXX";
  const int writer = mkstemp(path);  // 独占创建临时文件，避免覆盖卡上的文件。
  if (writer < 0) {
    Serial.printf("TF FAIL: create temporary file (errno=%d)\n", errno);
    SD_MMC.end();
    return;
  }
  Serial.printf("TF mounted (1-bit SDMMC), testing %s\n", path);

  const unsigned long writeStart = millis();
  bool written = writeTestFile(writer);
  if (close(writer) != 0) {
    Serial.println("TF close after write failed");
    written = false;
  }
  const unsigned long writeMs = millis() - writeStart;

  const unsigned long readStart = millis();
  bool verified = false;
  if (written) {
    const int reader = open(path, O_RDONLY);
    if (reader < 0) {
      Serial.printf("TF reopen failed (errno=%d)\n", errno);
    } else {
      verified = verifyTestFile(reader);
      if (close(reader) != 0) {
        Serial.println("TF close after read failed");
        verified = false;
      }
    }
  }
  const unsigned long readMs = millis() - readStart;

  const bool removed = unlink(path) == 0;
  if (!removed) Serial.printf("TF cleanup failed: %s (errno=%d)\n", path, errno);
  SD_MMC.end();

  if (written && verified && removed) {
    Serial.printf("TF PASS: %u bytes verified, write=%lu ms, read+verify=%lu ms, temporary file removed\n",
                  unsigned(testBytes), writeMs, readMs);
  } else {
    Serial.println("TF FAIL: read/write verification or cleanup");
  }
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
  if (board != m5::board_t::board_M5PaperColorMax) {
    Serial.printf("Unsupported board ID %u\n", unsigned(board));
    while (true) delay(1000);
  }
  pinMode(detectPin, INPUT_PULLUP);
  if (!SD_MMC.setPins(clkPin, cmdPin, dataPin)) {
    Serial.println("TF FAIL: pin configuration");
    while (true) delay(1000);
  }
  Serial.printf("PaperColor Max board=%u | TF card | s: run 4 MiB test\n", unsigned(board));
}

void loop() {
  static int lastLevel = HIGH;
  static int stableLevel = -1;
  static uint32_t changedAt = millis();

  const uint32_t now = millis();
  const int level = digitalRead(detectPin);
  if (level != lastLevel) {
    lastLevel = level;
    changedAt = now;
  }
  bool requested = Serial.read() == 's';
  if (level != stableLevel && now - changedAt >= debounceMs) {
    stableLevel = level;
    const bool inserted = level == LOW;
    Serial.printf("TF %s (G17=%d)\n", inserted ? "card inserted" : "no card", level);
    requested = requested || inserted;
  }
  if (requested) testCard();
  delay(10);
}
