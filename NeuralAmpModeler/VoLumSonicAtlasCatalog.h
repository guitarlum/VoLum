#pragma once

// VoLumSonicAtlasCatalog.h -- Sonic Atlas metadata for the 15 bundled factory
// amps: family labels, sonic voice, concise tagline, gain rating (1..5),
// gain-ordered navigation table, and non-overlapping 2D Atlas coordinates
// (X: Clean -> High-Gain, Y: Tight/Modern -> Vintage/Warm).
//
// Pure C++20, zero iPlug2 dependency so unit tests can include it directly.

#include "VoLumAmpeteCatalog.h"

#include <algorithm>
#include <array>

namespace volum::atlas
{

struct AmpAtlasMeta
{
  int ampIdx = 0;
  const char* shortName = "";
  const char* familyLabel = "";
  const char* voice = "";
  const char* tagline = "";
  int gainRating = 3; // 1 (Clean) .. 5 (High-Gain)
  float atlasX = 0.5f; // [0..1] Clean -> High-Gain
  float atlasY = 0.5f; // [0..1] Tight/Modern -> Vintage/Warm
};

// Order matches volum::kAmps[0..14] 1:1.
// Coordinates preserve clean-to-high-gain horizontal ordering (atlasX) and
// tight/modern-to-vintage/warm vertical voicing (atlasY), with all 7 Modern
// High-Gain amps strictly in the upper-right TIGHT & MODERN HI-GAIN quadrant
// (atlasX >= 0.52, atlasY <= 0.50), while guaranteeing zero jewel/nameplate
// overlap on the always-live 508x268 Sonic Atlas stage.
inline constexpr std::array<AmpAtlasMeta, volum::kAmpCount> kAmpMeta = {{
  {0, "Ampete One", "Do-It-All", "US / UK Dual Voice", "Pairs American clarity & British punch in one head", 3, 0.33f,
   0.43f},
  {1, "Bad Cat Mini", "Clean & Blues", "Class-A Boutique", "Touch-sensitive Class-A chime to gritty breakup", 2, 0.26f,
   0.16f},
  {2, "Brunetti XL 2", "Modern High-Gain", "Italian Liquid Lead", "Smooth compressed lead sustain with singing mids", 4,
   0.56f, 0.28f},
  {3, "Diezel Herbert", "Modern High-Gain", "German High-Gain", "Massive sub-tight modern metal wall & mid-cut", 5,
   0.96f, 0.12f},
  {4, "Fryette Deliv.", "Modern High-Gain", "Dry Percussive Gain", "Articulate, bone-dry KT88 punch for fast riffing",
   5, 0.76f, 0.26f},
  {5, "H&K TriAmp", "Modern High-Gain", "Hi-Fi 6-Channel", "Six studio channels from glassy clean to German heavy", 4,
   0.53f, 0.04f},
  {6, "Lichtlaerm Prom.", "Modern High-Gain", "Aggressive Modern", "Razor-edged modern rhythm & harmonic saturation", 5,
   0.98f, 0.40f},
  {7, "Marshall 2204", "Vintage Crunch", "80s British Crunch", "1982 JCM800 50W bark with lively upper-mid bite", 3,
   0.51f, 0.66f},
  {8, "Marshall 2203", "Vintage Crunch", "70s Classic Rock", "1976 100W arena roar with raw open midrange", 3, 0.45f,
   0.92f},
  {9, "Marshall JVM", "Modern High-Gain", "Modern British", "Hot-rodded British OD1 gain with tight low end", 4, 0.74f,
   0.04f},
  {10, "Orange OD120", "Vintage Crunch", "75 Stoner Crunch", "Thick wooly 1975 sludge & warm low-mid bloom", 3, 0.30f,
   0.68f},
  {11, "Orange ORS100", "Vintage Crunch", "72 Vintage Warmth", "Big vintage headroom breaking into syrupy grit", 2,
   0.10f, 0.86f},
  {12, "Sebago Texas", "Clean & Blues", "Dumble Platform", "Steel String Singer ultra-clean headroom & sparkle", 1,
   0.04f, 0.06f},
  {13, "Soldano SLO100", "Modern High-Gain", "Iconic Boutique Lead", "Searing harmonic crunch & benchmark lead tone", 5,
   0.78f, 0.49f},
  {14, "THC Sunset", "Clean & Blues", "Boutique Edge-Crunch", "German boutique warmth from glassy clean to blues", 2,
   0.07f, 0.39f},
}};

// Factory amps ordered strictly from cleanest (left) to heaviest high-gain
// (right), derived directly from kAmpMeta::atlasX so every view shares one
// unified gain axis.
constexpr std::array<int, volum::kAmpCount> MakeGainOrder()
{
  std::array<int, volum::kAmpCount> order{};
  for (int i = 0; i < volum::kAmpCount; ++i)
    order[static_cast<size_t>(i)] = i;
  for (int i = 1; i < volum::kAmpCount; ++i)
  {
    const int key = order[static_cast<size_t>(i)];
    const float keyX = kAmpMeta[static_cast<size_t>(key)].atlasX;
    int j = i - 1;
    while (j >= 0 && kAmpMeta[static_cast<size_t>(order[static_cast<size_t>(j)])].atlasX > keyX)
    {
      order[static_cast<size_t>(j + 1)] = order[static_cast<size_t>(j)];
      --j;
    }
    order[static_cast<size_t>(j + 1)] = key;
  }
  return order;
}

inline constexpr std::array<int, volum::kAmpCount> kGainOrder = MakeGainOrder();

inline const AmpAtlasMeta& MetaForAmp(int ampIdx)
{
  const int clamped = std::clamp(ampIdx, 0, volum::kAmpCount - 1);
  return kAmpMeta[static_cast<size_t>(clamped)];
}

inline int GainOrderPosForAmp(int ampIdx)
{
  for (int i = 0; i < volum::kAmpCount; ++i)
    if (kGainOrder[static_cast<size_t>(i)] == ampIdx)
      return i;
  return -1;
}

inline bool IsHighGainAmp(int ampIdx)
{
  return MetaForAmp(ampIdx).gainRating >= 4;
}

} // namespace volum::atlas
