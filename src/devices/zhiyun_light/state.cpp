#include "devices/zhiyun_light/state.h"

#include "devices/zhiyun_light/protocol.h"

#include <algorithm>
#include <cmath>

namespace zhiyun_light {

bool validCctCommand(int kelvin, int brightness, int tintPermille) {
  return kelvin >= kMinKelvin && kelvin <= kMaxKelvin && brightness >= 0 &&
         brightness <= 100 && tintPermille == 0;
}

bool validRgbCommand(int rgb, int brightness) {
  return rgb >= 0 && rgb <= 0xffffff && brightness >= 0 && brightness <= 100;
}

void rgbToHsv(uint32_t rgb, uint16_t& hue, uint8_t& saturation) {
  const float red = static_cast<float>((rgb >> 16) & 0xff) / 255.0f;
  const float green = static_cast<float>((rgb >> 8) & 0xff) / 255.0f;
  const float blue = static_cast<float>(rgb & 0xff) / 255.0f;
  const float maximum = std::max(red, std::max(green, blue));
  const float minimum = std::min(red, std::min(green, blue));
  const float delta = maximum - minimum;
  float degrees = 0.0f;
  if (delta > 0.0f) {
    if (maximum == red) {
      degrees = 60.0f * ((green - blue) / delta);
      if (degrees < 0.0f) degrees += 360.0f;
    } else if (maximum == green) {
      degrees = 60.0f * (((blue - red) / delta) + 2.0f);
    } else {
      degrees = 60.0f * (((red - green) / delta) + 4.0f);
    }
  }
  hue = static_cast<uint16_t>(degrees + 0.5f);
  if (hue >= 360) hue = 0;
  saturation = maximum <= 0.0f
                   ? 0
                   : static_cast<uint8_t>((delta / maximum) * 100.0f + 0.5f);
}

uint32_t hsvToRgb(uint16_t hue, uint8_t saturation) {
  const float h = static_cast<float>(hue % 360u) / 60.0f;
  const float s = static_cast<float>(saturation > 100u ? 100u : saturation) / 100.0f;
  const float c = s;
  const float x = c * (1.0f - std::fabs(std::fmod(h, 2.0f) - 1.0f));
  const float m = 1.0f - c;
  float r = 0.0f;
  float g = 0.0f;
  float b = 0.0f;
  if (h < 1.0f) {
    r = c; g = x; b = 0.0f;
  } else if (h < 2.0f) {
    r = x; g = c; b = 0.0f;
  } else if (h < 3.0f) {
    r = 0.0f; g = c; b = x;
  } else if (h < 4.0f) {
    r = 0.0f; g = x; b = c;
  } else if (h < 5.0f) {
    r = x; g = 0.0f; b = c;
  } else {
    r = c; g = 0.0f; b = x;
  }
  const uint32_t ri = static_cast<uint32_t>((r + m) * 255.0f + 0.5f);
  const uint32_t gi = static_cast<uint32_t>((g + m) * 255.0f + 0.5f);
  const uint32_t bi = static_cast<uint32_t>((b + m) * 255.0f + 0.5f);
  return ((ri & 0xffu) << 16) | ((gi & 0xffu) << 8) | (bi & 0xffu);
}

bool detectBrightnessLimit(float requested, float actual,
                           float& previousReadback, bool& limited,
                           uint8_t& maxBrightness) {
  // The fixture silently clamps brightness to its supply ceiling and then
  // reports that clamped level. Two identical readbacks below the request
  // separate a real ceiling from ordinary setter latency.
  if (actual + 0.05f >= requested) {
    previousReadback = actual;
    return false;
  }
  bool clamped = false;
  if (previousReadback >= 0.0f &&
      std::fabs(previousReadback - actual) <= 0.05f) {
    limited = true;
    maxBrightness = static_cast<uint8_t>(actual + 0.5f);
    clamped = true;
  }
  previousReadback = actual;
  return clamped;
}

}  // namespace zhiyun_light
