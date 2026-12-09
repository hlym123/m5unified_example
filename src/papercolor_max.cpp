/**
 * PaperColor Max V0.4 板号识别与外设自检
 *
 * 用 pio run -e papercolor-max-detect 编译。打开 115200 波特率串口，启动后应看到 board=36 和命令菜单。
 * 发送 d 查看六色色带、四角和中缝，e 测试切换 EXT 后刷新，s 在 TF 卡上写入并校验 4 MiB 临时文件。
 * 接好扬声器，短按 A（G9）或发送 b 可听到两个音调。短按 B（G3）或发送 a，提示音后录音 2 秒并回放。
 * 发送 r 测 RTC 定时唤醒，m 测晃动唤醒，k 测按键唤醒。唤醒后可在串口查看唤醒来源。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <cmath>
#include <SD_MMC.h>
#include <esp_sleep.h>
#include <utility/imu/BMI270_Class.hpp>
#include <lgfx/v1/panel/Panel_PV61522.hpp>

namespace {
constexpr int sample_rate = 16000;
constexpr size_t sample_count = 2 * sample_rate;
int16_t sample[sample_count];
lgfx::Panel_PV61522* panel;

bool displayTest()
{
  M5.Display.setRotation(0);
  M5.Display.setAutoDisplay(false);
  const uint16_t colors[] = {TFT_BLACK, TFT_WHITE, TFT_RED, TFT_YELLOW, TFT_BLUE, TFT_GREEN};
  for (int i = 0; i < 6; ++i) M5.Display.fillRect(200 * i, 0, 200, 1600, colors[i]);
  M5.Display.drawFastVLine(599, 0, 1600, TFT_WHITE);
  M5.Display.drawFastVLine(600, 0, 1600, TFT_BLACK);
  M5.Display.setTextColor(TFT_RED, TFT_WHITE);
  M5.Display.setTextSize(4);
  M5.Display.drawString("TL", 0, 0);
  M5.Display.drawRightString("TR", 1200, 0);
  M5.Display.drawString("BL", 0, 1560);
  M5.Display.drawRightString("BR", 1200, 1560);
  return panel->refresh();
}

bool externalTest()
{
  const bool old_power = M5.Power.getExtOutput();
  if (!M5.Power.setExtOutput(true)) return false;
  bool ok = false;
  if (panel->beginExternal()) {
    const bool blocked = digitalRead(46) && !panel->refresh();
    uint8_t reply;
    const bool transferred = panel->externalTransfer(nullptr, 0, &reply, 1);
    const bool released = panel->endExternal();
    ok = transferred && released && blocked && !digitalRead(46) && displayTest();
  }
  return M5.Power.setExtOutput(old_power) && ok;
}

bool cardTest()
{
  if (digitalRead(17) || !SD_MMC.setPins(7, 15, 16) || !SD_MMC.begin("/sdcard", true)) return false;
  const char* path = "/papercolor-max-check.tmp";
  if (SD_MMC.exists(path)) { SD_MMC.end(); return false; }
  File f = SD_MMC.open(path, FILE_WRITE);
  bool created = bool(f), ok = created;
  static uint8_t block[4096];
  constexpr int blocks = 1024;
  auto value = [](int i, int j) { return uint8_t(i ^ (i >> 8) ^ j ^ (j >> 8)); };
  for (int i = 0; ok && i < blocks; ++i) {
    for (int j = 0; j < sizeof block; ++j) block[j] = value(i, j);
    ok = f.write(block, sizeof block) == sizeof block;
  }
  f.close();
  if (ok) {
    f = SD_MMC.open(path, FILE_READ);
    ok = f && f.size() == blocks * sizeof block;
  }
  for (int i = 0; ok && i < blocks; ++i) {
    ok = f.read(block, sizeof block) == sizeof block;
    for (int j = 0; ok && j < sizeof block; ++j) ok = block[j] == value(i, j);
  }
  f.close();
  if (created) ok = SD_MMC.remove(path) && ok;
  SD_MMC.end();
  return ok;
}

bool waitForSpeaker(uint32_t timeout_ms)
{
  const uint32_t start = millis();
  while (M5.Speaker.isPlaying()) {
    if (millis() - start >= timeout_ms) return false;
    delay(5);
  }
  return true;
}

bool toneTest()
{
  M5.Mic.end();
  if (!M5.Speaker.begin()) { Serial.println("speaker begin failed"); return false; }
  M5.Speaker.setVolume(128);
  bool ok = M5.Speaker.tone(660, 200) && waitForSpeaker(1000);
  delay(120);
  ok = ok && M5.Speaker.tone(990, 200) && waitForSpeaker(1000);
  M5.Speaker.end();
  Serial.printf("speaker tones 660/990 Hz: %s\n", ok ? "OK" : "FAILED");
  return ok;
}

bool audioTest()
{
  if (!toneTest()) return false;
  if (!M5.Mic.begin()) { Serial.println("microphone begin failed"); return false; }
  Serial.println("Speak now: recording 2 s, 16000 Hz mono");
  const uint32_t start = millis();
  bool recorded = M5.Mic.record(sample, sample_count, sample_rate);
  while (recorded && M5.Mic.isRecording()) {
    if (millis() - start > 3500) { recorded = false; break; }
    delay(5);
  }
  const unsigned long elapsed = millis() - start;
  M5.Mic.end();
  if (!recorded) { Serial.println("microphone record failed"); return false; }
  int16_t lo = sample[0], hi = lo;
  int64_t total = 0, squares = 0;
  unsigned clipped = 0;
  for (int32_t v : sample) {
    if (v < lo) lo = v;
    if (v > hi) hi = v;
    total += v;
    squares += v * v;
    if (v == INT16_MIN || v == INT16_MAX) ++clipped;
  }
  const double mean = static_cast<double>(total) / sample_count;
  const double rms = std::sqrt(static_cast<double>(squares) / sample_count - mean * mean);
  Serial.printf("PCM samples=%u duration=%lu ms min=%d max=%d AC_RMS=%.1f clipped=%u\n",
                unsigned(sample_count), elapsed, lo, hi, rms, clipped);
  if (lo == hi || !M5.Speaker.begin()) return false;
  M5.Speaker.setVolume(128);
  bool played = M5.Speaker.playRaw(sample, sample_count, sample_rate) && waitForSpeaker(3500);
  M5.Speaker.end();
  Serial.printf("recording playback %s\n", played ? "OK" : "FAILED");
  return played;
}

void reportBoot()
{
  Serial.printf("board=%d expected M5PaperColorMax=36, M5PaperColor=28; PSRAM=%u\n",
                int(M5.getBoard()), ESP.getPsramSize());
  // S1 resets the board. M5PM1 latches the reset-button bit in WAKE_SRC.
  Serial.printf("wake cause=%u, EXT1 mask=%llx, PM1 WAKE_SRC=0x%02x (S1 reset bit 0x08)\n",
                esp_sleep_get_wakeup_cause(), esp_sleep_get_ext1_wakeup_status(),
                M5.Power.M5pm1.getWakeSource());
}

bool readGreenLed(bool& on)
{
  uint8_t config = 0;
  if (!M5.In_I2C.readRegister(0x6e, 0x06, &config, 1, 100000)) return false;
  on = (config & 0x10) != 0;
  return true;
}

bool ledTest()
{
  bool initial_green;
  if (!readGreenLed(initial_green)) return false;
  bool ok = true;
  for (int phase = 0; phase < 20 && ok; ++phase) {
    const bool green = phase % 2 == 0;
    M5.Power.setLed(green ? 255 : 0);
    delay(5);
    bool actual_green;
    ok = readGreenLed(actual_green) && actual_green == green;
    if (ok) delay(995);
  }
  M5.Power.setLed(initial_green ? 255 : 0);
  bool restored;
  return readGreenLed(restored) && restored == initial_green && ok;
}
}

void setup()
{
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  M5.begin(cfg);
  reportBoot();
  if (M5.getBoard() == m5::board_t::board_M5PaperColorMax &&
      M5.Display.width() == 1200 && M5.Display.height() == 1600) {
    panel = static_cast<lgfx::Panel_PV61522*>(M5.Display.panel());
  }
  Serial.println("d display | e EXT then display | s 4 MiB TF | a/KEY1 record/play | b/KEY2 tones | t temperature | i status | l green LED | v green power LED test | r RX8130-only wake (8 s) | m motion wake | k key wake");
}

void loop()
{
  M5.update();
  if (!panel) { delay(10); return; }
  static int last_card = -1;
  int card = !digitalRead(17);
  if (card != last_card) { Serial.printf("card present=%d\n", card); last_card = card; }
  int key = Serial.read();
  if (key == 'd') Serial.printf("display=%d\n", displayTest());
  if (key == 'e') Serial.printf("EXT / display=%d\n", externalTest());
  if (key == 's') Serial.printf("TF=%d\n", cardTest());
  if (key == 'b' || M5.BtnA.wasPressed()) toneTest();
  if (key == 'a' || M5.BtnB.wasPressed()) Serial.printf("audio=%d\n", audioTest());
  if (key == 't') {
    float temperature;
    if (panel->readTemperature(temperature)) Serial.printf("TCN75A %.2f C\n", temperature);
    else Serial.println("TCN75A failed");
  }
  if (key == 'v') Serial.printf("green power LED readback=%d\n", ledTest());
  if (key == 'i') {
    reportBoot();
    float x, y, z;
    if (M5.Imu.getAccel(&x, &y, &z)) Serial.printf("accel %.3f %.3f %.3f\n", x,y,z);
    Serial.printf("RTC=%d G18=%d charging=%d battery=%d mV\n", M5.Rtc.isEnabled(),
                  digitalRead(18), M5.Power.isCharging(), int(M5.Power.getBatteryVoltage()));
    for (unsigned addr = 8; addr < 120; ++addr)
      if (M5.In_I2C.scanID(uint8_t(addr))) Serial.printf("I2C 0x%02x\n", addr);
  }
  if (key == 'l') { static bool led; M5.Power.setLed((led = !led) ? 255 : 0); }
  if (key == 'r') {
    uint32_t applied_ms = 0;
    const bool configured = M5.Rtc.isEnabled() && M5.Rtc.disableIRQ() && M5.Rtc.clearIRQ()
                         && M5.Rtc.setTimerIRQ(8000, &applied_ms);
    const int idle = digitalRead(4);
    Serial.printf("RTC configured=%d G4=%d period=%u ms\n", configured, idle, unsigned(applied_ms));
    if (configured && idle
        && esp_sleep_enable_ext1_wakeup(1ULL << 4, ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK) {
      Serial.printf("Sleeping. RX8130 timer %u ms, G4 only.\n", unsigned(applied_ms));
      Serial.flush();
      esp_deep_sleep_start();
    }
    M5.Rtc.disableIRQ();
    M5.Rtc.clearIRQ();
    Serial.println("RTC wake could not be armed");
  }
  if (key == 'm' && M5.Imu.getType() == m5::imu_bmi270) {
    auto bmi = static_cast<m5::BMI270_Class*>(M5.Imu.getImuInstancePtr(0));
    const bool configured = bmi->setMotionInterrupt(true);
    const int idle = digitalRead(8);
    Serial.printf("BMI270 motion configured=%d G8=%d\n", configured, idle);
    if (configured && !idle
        && esp_sleep_enable_ext1_wakeup(1ULL << 8, ESP_EXT1_WAKEUP_ANY_HIGH) == ESP_OK) {
      Serial.println("Sleeping. Move the board to wake.");
      Serial.flush();
      esp_deep_sleep_start();
    } else Serial.println("Motion wake could not be armed");
  }
  if (key == 'k' && digitalRead(3) && digitalRead(9)
      && esp_sleep_enable_ext1_wakeup((1ULL << 3) | (1ULL << 9), ESP_EXT1_WAKEUP_ANY_LOW) == ESP_OK) {
    Serial.println("Sleeping. Press KEY1 or KEY2.");
    Serial.flush();
    esp_deep_sleep_start();
  }
  delay(10);
}
