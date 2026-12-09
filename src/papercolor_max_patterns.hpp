// SPDX-License-Identifier: MIT

/**
 * PaperColor Max V0.4 算法绘图示例使用的三种取色函数
 *
 * mandelbrot 按迭代逃逸次数取色，kaleidoscope 镜像复制扇区图案，contours 按地形高度着色并绘制等高线。
 * renderRow 以 2 × 2 像素为单位采样，把相邻同色区域合并为水平色段，交给调用方绘制。
 */

#pragma once

#include <cmath>
#include <cstdint>

namespace papercolor_patterns {
constexpr int width = 1200, height = 1600;
enum Ink : std::uint8_t { black, white, red, yellow, blue, green };

inline Ink mandelbrot(float x, float y) {
  // Turn the real axis vertically to fit the portrait panel.
  const float cr = -0.60f - 1.14f * y;
  const float ci = 1.14f * x;
  const float q = (cr - 0.25f) * (cr - 0.25f) + ci * ci;
  if (q * (q + cr - 0.25f) <= 0.25f * ci * ci ||
      (cr + 1.0f) * (cr + 1.0f) + ci * ci <= 0.0625f) return black;

  float r = 0, i = 0;
  for (int n = 0; n < 72; ++n) {
    const float rr = r * r, ii = i * i;
    if (rr + ii > 4.0f) {
      constexpr Ink bands[] = {white, white, blue, green, white, yellow, red, blue};
      return bands[(n < 7 ? n : 7 + (n - 7) / 3) % 8];
    }
    i = 2.0f * r * i + ci;
    r = rr - ii + cr;
  }
  return black;
}

inline Ink kaleidoscope(float x, float y) {
  // Fold the eight sectors into a single mirrored wedge.
  const float ax = std::fabs(x), ay = std::fabs(y);
  float p = std::fmax(ax, ay), q = std::fmin(ax, ay);
  if (q > 0.414214f * p) {
    const float sum = (p + q) * 0.707107f;
    q = (p - q) * 0.707107f;
    p = sum;
  }
  const float radial = p * p + q * q;
  if (radial < 0.007f) return yellow;
  if (radial < 0.011f) return black;

  const float inner = std::fabs(p - 0.39f) / 0.30f + q / 0.121f;
  if (inner < 0.38f) return yellow;
  if (inner < 0.47f) return white;
  if (inner < 0.92f) return red;
  if (inner < 1.04f) return black;

  const float along = 0.923880f * p + 0.382683f * q;
  const float across = std::fabs(0.382683f * p - 0.923880f * q);
  const float outer = std::fabs(along - 0.72f) / 0.40f + across / 0.135f;
  if (outer < 0.42f) return blue;
  if (outer < 0.56f) return white;
  if (outer < 0.91f) return green;
  if (outer < 1.01f) return black;

  const float tip = std::fabs(p - 0.94f) / 0.205f + q / 0.083f;
  if (tip < 0.42f) return yellow;
  if (tip < 0.90f) return blue;
  if (tip < 1.00f) return black;
  if (radial > 1.44f && radial < 1.47f) return blue;
  return white;
}

inline Ink contours(float x, float y) {
  // Elevation of a curved ridge with smaller folds; each band is one ink.
  const float ridge = x - 0.32f * std::sin(2.7f * y);
  const float h = 0.73f - 1.18f * ridge * ridge - 0.32f * y * y
                + 0.21f * std::sin(5.0f * x + 2.3f * y)
                + 0.16f * std::cos(5.0f * y - 1.7f * x)
                + 0.075f * std::cos(8.2f * x + 5.2f * y);
  if (h < -0.035f) return blue;
  if (h < 0.028f) return white;
  const float level = h * 10.0f;
  if (level - std::floor(level) < 0.075f) return black;
  if (h < 0.37f) return green;
  if (h < 0.66f) return yellow;
  if (h < 0.89f) return red;
  return white;
}

struct Drawing {
  const char* name;
  Ink (*inkAt)(float, float);
};
constexpr Drawing drawings[] = {
  {"mandelbrot", mandelbrot}, {"kaleidoscope", kaleidoscope}, {"contours", contours}
};
constexpr int count = sizeof(drawings) / sizeof(drawings[0]);

// Sample in 2 x 2 pixel cells and combine equal neighbors into horizontal spans.
constexpr int cell = 2;
template<typename EmitSpan>
void renderRow(const Drawing& drawing, int y, EmitSpan emit) {
  const float v = (y + 1 - height / 2) / float(width / 2);
  int start = 0;
  Ink ink = drawing.inkAt((1 - width / 2) / float(width / 2), v);
  for (int x = cell; x < width; x += cell) {
    const Ink next = drawing.inkAt((x + 1 - width / 2) / float(width / 2), v);
    if (next != ink) {
      emit(start, x - start, ink);
      start = x;
      ink = next;
    }
  }
  emit(start, width - start, ink);
}
}  // namespace papercolor_patterns
