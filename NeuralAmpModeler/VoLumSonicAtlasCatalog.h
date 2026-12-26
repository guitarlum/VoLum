#pragma once

// VoLumSonicAtlasCatalog.h — Sonic Atlas metadata for the 15 bundled factory
// amps: family labels, sonic voice, concise tagline, gain rating (1..5),
// gain-ordered navigation table, and non-overlapping 2D Atlas coordinates
// (X: Clean -> High-Gain, Y: Tight/Modern -> Vintage/Loose).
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
  float atlasY = 0.5f; // [0..1] Tight/Modern -> Vintage/Loose
};

// Order matches volum::kAmps[0..14] 1:1.
inline constexpr std::array<AmpAtlasMeta, volum::kAmpCount> kAmpMeta = {{
  {0, "Ampete One", "Do-It-All", "US / UK Dual Voice", "Pairs American clarity & British punch in one head", 3, 0.43f,
   0.38f},
  {1, "Bad Cat Mini", "Clean & Blues", "Class-A Boutique", "Touch-sensitive Class-A chime to gritty breakup", 2, 0.28f,
   0.22f},
  {2, "Brunetti XL 2", "Modern High-Gain", "Italian Liquid Lead", "Smooth compressed lead sustain with singing mids", 4,
   0.63f, 0.12f},
  {3, "Diezel Herbert", "Modern High-Gain", "German High-Gain", "Massive sub-tight modern metal wall & mid-cut", 5,
   0.90f, 0.14f},
  {4, "Fryette Deliv.", "Modern High-Gain", "Dry Percussive Gain", "Articulate, bone-dry KT88 punch for fast riffing",
   5, 0.74f, 0.60f},
  {5, "H&K TriAmp", "Modern High-Gain", "Hi-Fi 6-Channel", "Six studio channels from glassy clean to German heavy", 4,
   0.63f, 0.37f},
  {6, "Lichtlaerm Prom.", "Modern High-Gain", "Aggressive Modern", "Razor-edged modern rhythm & harmonic saturation", 5,
   0.92f, 0.76f},
  {7, "Marshall 2204", "Vintage Crunch", "80s British Crunch", "1982 JCM800 50W bark with lively upper-mid bite", 3,
   0.55f, 0.69f},
  {8, "Marshall 2203", "Vintage Crunch", "70s Classic Rock", "1976 100W arena roar with raw open midrange", 3, 0.40f,
   0.91f},
  {9, "Marshall JVM", "Modern High-Gain", "Modern British", "Hot-rodded British OD1 gain with tight low end", 4, 0.70f,
   0.88f},
  {10, "Orange OD120", "Vintage Crunch", "75 Stoner Crunch", "Thick wooly 1975 sludge & warm low-mid bloom", 3, 0.35f,
   0.63f},
  {11, "Orange ORS100", "Vintage Crunch", "72 Vintage Warmth", "Big vintage headroom breaking into syrupy grit", 2,
   0.16f, 0.80f},
  {12, "Sebago Texas", "Clean & Blues", "Dumble Platform", "Steel String Singer ultra-clean headroom & sparkle", 1,
   0.08f, 0.12f},
  {13, "Soldano SLO100", "Modern High-Gain", "Iconic Boutique Lead", "Searing harmonic crunch & benchmark lead tone", 5,
   0.88f, 0.38f},
  {14, "THC Sunset", "Clean & Blues", "Boutique Edge-Crunch", "German boutique warmth from glassy clean to blues", 2,
   0.14f, 0.48f},
}};

// Factory amps ordered from cleanest (left) to heaviest high-gain (right) for
// the Gain Compass strip at the bottom of the Amp Monolith.
inline constexpr std::array<int, volum::kAmpCount> kGainOrder = {12, 14, 1, 11, 10, 7, 8, 0, 5, 2, 9, 13, 4, 6, 3};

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
