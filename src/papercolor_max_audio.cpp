// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 随机音调与按键录音回放
 *
 * 用 pio run -e papercolor-max-audio 编译，接好扬声器。短按 A（G9）播放 400 毫秒随机音调，相邻两次频率不同。
 * 短按 B（G3）开始 16 kHz 单声道录音，再按 B 停止并自动回放。录满 60 秒也会自动回放。
 * 录音期间按 A 的音调会在回放结束后播放。在 115200 波特率串口发送 ? 可查看音调频率、录音时长和回放次数。
 */

#include <Arduino.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <esp_system.h>
#include <soc/gpio_struct.h>

#if (defined(BOARD_ID) && BOARD_ID > 0) || defined(M5GFX_BOARD)
#error "This example requires hardware board detection"
#endif

namespace {
constexpr unsigned sampleRate = 16000;
constexpr size_t blockSamples = sampleRate / 50;  // 20 ms, two capture slots
constexpr size_t capacity = 60 * sampleRate;
constexpr unsigned toneMs = 400;
constexpr unsigned notes[] = {262, 330, 392, 494, 587, 698, 880, 1047};
constexpr int noteCount = sizeof(notes) / sizeof(notes[0]);
constexpr int paPin = 45;

enum class Mode { idle, recording, finishing, tone, replay };
Mode mode = Mode::idle;
int16_t* pcm = nullptr;
size_t queued = 0;
uint32_t lastCaptureProgress, outputStart, lastBusy, outputMs, drainMs;
unsigned pendingTones, tones, recordings, replays, lastHz, previousHz, lastClipMs;
int noteIndex = -1, lastSpan = 0;

int paEnableLatch() { return (GPIO.out1.val >> (paPin - 32)) & 1; }

void startOutput(bool replay) {
  if (M5.Mic.isRunning()) M5.Mic.end();  // ES8311 RX and TX share I2S0.
  bool ok = M5.Speaker.begin();
  if (ok && replay) {
    outputMs = lastClipMs;
    ok = M5.Speaker.playRaw(pcm, queued, sampleRate, false, 1, 0);
  } else if (ok) {
    const uint32_t random = esp_random();
    const int next = noteIndex < 0 ? random % noteCount
                                   : (noteIndex + 1 + random % (noteCount - 1)) % noteCount;
    outputMs = toneMs;
    ok = M5.Speaker.tone(notes[next], toneMs, 0);
    if (ok) {
      noteIndex = next;
      previousHz = lastHz;
      lastHz = notes[next];
      ++tones;
    }
  }
  if (!ok) {
    M5.Speaker.end();
    mode = Mode::idle;
    Serial.println("Speaker start failed");
    return;
  }
  outputStart = lastBusy = millis();
  mode = replay ? Mode::replay : Mode::tone;
  if (replay) Serial.printf("replay start %u ms PA_latch=%d\n", lastClipMs, paEnableLatch());
  else Serial.printf("tone %u Hz %u ms PA_latch=%d\n", lastHz, toneMs, paEnableLatch());
}

void startRecording() {
  if (!pcm) { Serial.println("Recording buffer unavailable"); return; }
  if (M5.Speaker.isRunning()) M5.Speaker.end();  // Release TX and the PCM buffer before reusing it.
  mode = Mode::idle;
  if (!M5.Mic.begin()) { Serial.println("Microphone start failed"); return; }
  queued = 0;
  lastCaptureProgress = millis();
  mode = Mode::recording;
  ++recordings;
  Serial.printf("ButtonB record start %u Hz mono PA_latch=%d\n", sampleRate, paEnableLatch());
}

void serviceCapture() {
  if (mode == Mode::recording && M5.Mic.isRecording() < 2) {
    if (!M5.Mic.record(pcm + queued, blockSamples, sampleRate)) {
      M5.Mic.end();
      mode = Mode::idle;
      Serial.println("Microphone read failed");
      return;
    }
    queued += blockSamples;
    lastCaptureProgress = millis();
    if (queued == capacity) {
      mode = Mode::finishing;
      Serial.println("60 s buffer full, stopping recording");
    }
  }
  if (mode == Mode::finishing && !M5.Mic.isRecording()) {
    M5.Mic.end();  // All queued samples now belong to the sketch.
    if (!queued) { mode = Mode::idle; return; }
    int lo = pcm[0], hi = pcm[0];
    for (size_t i = 1; i < queued; ++i) {
      if (pcm[i] < lo) lo = pcm[i];
      if (pcm[i] > hi) hi = pcm[i];
    }
    lastSpan = hi - lo;
    lastClipMs = queued * 1000U / sampleRate;
    Serial.printf("PCM samples=%u duration=%u ms min=%d max=%d\n", unsigned(queued), lastClipMs, lo, hi);
    startOutput(true);
  } else if (millis() - lastCaptureProgress > 2000) {
    M5.Mic.end();
    mode = Mode::idle;
    Serial.println("Microphone timeout");
  }
}

void serviceOutput() {
  const uint32_t now = millis();
  if (M5.Speaker.isPlaying()) {
    lastBusy = now;
    if (now - outputStart <= outputMs + 2000) return;
    Serial.println("Speaker timeout");
  } else {
    // The mixer may release the buffer before its tail has left the I2S DMA ring.
    if (now - lastBusy < drainMs) return;
    if (mode == Mode::replay) ++replays;
    Serial.println(mode == Mode::replay ? "replay complete" : "tone complete");
  }
  M5.Speaker.end();
  mode = Mode::idle;
  if (!pendingTones && pcm) M5.Mic.begin();  // Warm the ADC for the next B press.
}

void report() {
  constexpr const char* names[] = {"idle", "recording", "finishing", "tone", "replay"};
  Serial.printf("board=%u mode=%s tones=%u previousHz=%u lastHz=%u recordings=%u replayDone=%u clipMs=%u peakToPeak=%d PA_latch=%d\n",
                unsigned(M5.getBoard()), names[static_cast<unsigned>(mode)], tones, previousHz, lastHz, recordings, replays, lastClipMs, lastSpan, paEnableLatch());
}
}  // namespace

void setup() {
  Serial.begin(115200);
  auto cfg = M5.config();
  cfg.clear_display = false;
  cfg.output_power = false;
  cfg.internal_mic = true;
  cfg.internal_spk = true;
  M5.begin(cfg);
  if (M5.getBoard() != m5::board_t::board_M5PaperColorMax) {
    Serial.printf("Unsupported board %u\n", unsigned(M5.getBoard()));
    while (true) delay(1000);
  }
  const auto speaker = M5.Speaker.config();
  drainMs = 5 + (1000UL * speaker.dma_buf_len * speaker.dma_buf_count + speaker.sample_rate - 1) / speaker.sample_rate;
  M5.Speaker.setVolume(160);
  M5.Mic.setSampleRate(sampleRate);
  pcm = static_cast<int16_t*>(heap_caps_malloc(capacity * sizeof(*pcm), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (pcm) M5.Mic.begin();
  else Serial.println("PSRAM allocation failed");
  Serial.println("PaperColor Max board=36 | A (G9) random tone, B (G3) record/stop and replay, ? status");
}

void loop() {
  M5.update();
  if (M5.BtnB.wasPressed()) {
    if (mode == Mode::recording) {
      mode = Mode::finishing;
      Serial.println("ButtonB record stop");
    } else if (mode != Mode::finishing) {
      startRecording();
    }
  }
  if (M5.BtnA.wasPressed()) {
    ++pendingTones;
    Serial.println("ButtonA tone requested");
  }
  if (mode == Mode::recording || mode == Mode::finishing) serviceCapture();
  else if (mode == Mode::tone || mode == Mode::replay) serviceOutput();

  if (mode == Mode::idle && pendingTones) {
    --pendingTones;
    startOutput(false);
  }
  if (Serial.read() == '?') report();
  delay(2);
}
