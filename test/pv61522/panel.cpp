#define LGFX_V1_IMPLEMENTATION
#define CONFIG_IDF_TARGET_ESP32S3 1
#include "lgfx/v1/misc/pixelcopy.inl"
#include "panel/Panel_HasBuffer.inl"
#include "panel/Panel_PV61522.inl"
#include <cstdio>

int main() {
  using namespace lgfx;
  HostBus bus;
  Panel_PV61522 panel(6, 46);
  panel._bus = &bus;
  assert(panel.init(true) && allocated == 960000);
  constexpr swap565_t colors[] = {{0,0,0},{255,255,255},{255,255,0},{255,0,0},{0,0,255},{0,255,0}};
  constexpr uint8_t codes[] = {0,1,2,3,5,6};
  for (unsigned i = 0; i < 6; ++i) panel.writeFillRectPreclipped(200*i, 0, 200, 1600, colors[i].raw);
  panel.writeFillRectPreclipped(599, 0, 1, 1600, colors[5].raw);
  panel.writeFillRectPreclipped(600, 0, 1, 1600, colors[4].raw);
  panel.setRotation(1);
  assert(panel.width() == 1600 && panel.height() == 1200);
  panel.drawPixelPreclipped(0, 0, colors[3].raw);       // native top right
  panel.drawPixelPreclipped(1599, 1199, colors[2].raw); // native bottom left
  panel.setRotation(0);
  assert(panel.refresh());
  assert(bus.halves[0].size() == 480000 && bus.halves[1].size() == 480000);
  for (int y = 0; y < 1600; ++y) for (int x = 0; x < 1200; ++x) {
    auto pair = bus.halves[x/600][300*y + (x%600)/2];
    int expected = codes[x/200];
    if (x == 599) expected = 6;
    if (x == 600) expected = 5;
    if (x == 1199 && y == 0) expected = 3;
    if (x == 0 && y == 1599) expected = 2;
    assert(((x & 1) ? pair & 15 : pair >> 4) == expected);
  }
  swap565_t image[80], output[80];
  for (int i = 0; i < 80; ++i) image[i] = colors[i%6];
  pixelcopy_t write_pc(image, swap565_t::depth, swap565_t::depth);
  write_pc.src_bitwidth = 40;
  panel.writeImage(580, 30, 40, 2, &write_pc, false);
  pixelcopy_t read_pc(nullptr, swap565_t::depth, swap565_t::depth);
  panel.readRect(580, 30, 40, 2, output, &read_pc);
  for (int i = 0; i < 80; ++i) assert(output[i].raw == image[i].raw);
  pixelcopy_t transparent(image, swap565_t::depth, swap565_t::depth, false, nullptr, colors[1].raw);
  transparent.src_bitwidth = 40;
  panel.writeFillRectPreclipped(580, 30, 40, 2, colors[4].raw);
  panel.writeImage(580, 30, 40, 2, &transparent, false);
  panel.readRect(580, 30, 40, 2, output, &read_pc);
  for (int i = 0; i < 80; ++i) assert(output[i].raw == (i%6 == 1 ? colors[4] : image[i]).raw);
  panel.setWindow(580, 30, 619, 31);
  write_pc.src_x32 = write_pc.src_y32 = 0;
  panel.writePixels(&write_pc, 80, false);
  panel.readRect(580, 30, 40, 2, output, &read_pc);
  for (int i = 0; i < 80; ++i) assert(output[i].raw == image[i].raw);
  const std::vector<int> init = {0x74,0xf0,0x00,0x50,0x60,0x86,0xe3,0xe0,0x61,0x01,0xb6,0x06,0xb7,0x05,0xb0,0xb1,
                                 0x10,0x10,0x04,0x12,0x02};
  assert(bus.commands == init);
  assert(panel.beginExternal() && !panel.refresh());
  uint8_t rx = 0;
  assert(panel.externalTransfer(nullptr, 0, &rx, 1) && rx == 0x5a);
  task = 2;
  assert(!panel.endExternal() && !panel.beginExternal() && !panel.externalTransfer(nullptr, 0, &rx, 1));
  task = 1;
  assert(panel.endExternal() && !level[46]);
  for (int cmd : {4, 0x12, 2}) for (bool stuck_low : {false,true}) {
    omit = stuck_low ? -1 : cmd;
    stuck = stuck_low ? cmd : -1;
    bus.commands.clear();
    assert(!panel.refresh() && bus.commands.back() == cmd);
    assert(level[13] && level[6] && !bus.active && !panel.displayBusy());
    assert(panel.beginExternal() && panel.endExternal());
  }
  omit = stuck = -1;
  assert(panel.refresh());
  float temperature = 123;
  assert(panel.readTemperature(temperature) && temperature == -3.5f);
  assert(bus.clock == 20000000);
  for (int reg : {0x42, 0x43}) {
    stuck = reg;
    assert(!panel.readTemperature(temperature) && level[13] && !bus.active);
    assert(bus.clock == 20000000);
    busy_until = now;
  }
  stuck = -1;
  bus.fail_read = true;
  assert(!panel.readTemperature(temperature) && level[13] && !bus.active);
  puts("PASS: six colors, 1,920,000 pixels, rotation, seam, independent CS, EXT, BUSY timeouts, recovery, TCN75A");
}
