#pragma once

#include "VoLumArtMotion.h"

#include <array>
#include <cmath>
#include <string_view>

namespace volumart::study
{
enum class Face
{
  Bough,
  Harlequin,
  Strings,
  Rose,
  Reeds,
  Moon,
  Dust,
  Lace
};
struct Print
{
  Face face;
  const char* file;
  const char* title;
};

inline constexpr std::array<Print, 8> prints{{
  {Face::Bough, "01-Gilded-Bough.png", "Gilded Bough"},
  {Face::Harlequin, "02-Harlequin.png", "Harlequin"},
  {Face::Strings, "03-Silk-Strings.png", "Silk Strings"},
  {Face::Rose, "04-Rose-Glass.png", "Rose Glass"},
  {Face::Reeds, "05-Reed-Bank.png", "Reed Bank"},
  {Face::Moon, "06-Moon-Dial.png", "Moon Dial"},
  {Face::Dust, "07-Gold-Dust.png", "Gold Dust"},
  {Face::Lace, "08-Echo-Lace.png", "Echo Lace"},
}};

inline const Print* Select(std::string_view path)
{
  const auto file = path.substr(path.find_last_of("/\\") + 1);
  for (const auto& p : prints)
    if (file == p.file)
      return &p;
  return nullptr;
}

inline constexpr float DialRadius(Face face)
{
  // Moon's rotating crescent ends with a 1.6-wide stroke at radius 113.
  // Keep its stationary horizontal ties and the bezel at 121 outside.
  return face == Face::Rose ? 159.f : 113.8f;
}

// A flat displacement field sampled across the print, in fractions of its
// height (radians for the two dials). The clock may stop at any phase.
inline float Offset(Face face, float u, const ArtMotion& m)
{
  const float t = static_cast<float>(m.clock);
  const float e = m.energy;
  const float p = m.pick;
  const float x = 2.f * u - 1.f;
  switch (face)
  {
    case Face::Bough: // Wind in the canopy, anchored at the base.
      return (1.f - u) * (e * (0.065f * std::sin(3.6f * t - 3.f * u) + 0.018f) + 0.043f * p);
    case Face::Harlequin: // Opposing diamond folds.
      return (0.035f * e * std::cos(4.f * t) + 0.021f * p) * std::cos(13.f * x);
    case Face::Strings: return (0.043f * e + 0.028f * p) * std::sin(10.f * t - 13.f * x) * (1.f - x * x);
    case Face::Rose: return 0.34f * e * std::sin(2.2f * t) + 0.084f * p;
    case Face::Reeds: return -e * (0.032f + 0.03f * std::sin(25.f * x - 6.f * t)) - 0.028f * p;
    case Face::Moon: return -0.82f * e * std::sin(2.7f * t) - 0.19f * p;
    case Face::Dust: return Smoothstep(0.15f, 0.9f, u) * (0.048f * e * std::sin(37.f * u - 7.f * t) - 0.024f * p);
    case Face::Lace: return (0.028f * e + 0.017f * p) * std::cos(9.4f * x - 3.8f * t);
  }
  return 0.f;
}
} // namespace volumart::study
