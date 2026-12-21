#pragma once

// Which PLAY arts move. Pure (no IGraphics), doctested in test_volum_art_anim.cpp.
//
// One row per factory fractal case, index == case. `animate` is the only switch
// an art needs: false and PLAY never creates that art's animator, so it draws
// the static cached art exactly as before. Turning one art on or off (or
// reverting it) is this one line plus that art's own file.

#include "../VoLumCustomModel.h"
#include <cstdint>

namespace volumart
{
enum class ArtClass : uint8_t
{
  Additive, // full art cached, extras added on top
  Split, // art cut into cached passes, the moving element drawn live in between
  Transform // cached layer(s) drawn under an affine transform
};

struct ArtSpec
{
  int fractalCase;
  int ampIdx; // volum::kAmps index
  const char* amp; // volum::kAmps[ampIdx].displayName
  const char* motif;
  const char* file; // under NeuralAmpModeler/art/
  ArtClass kind;
  bool animate;
};

inline constexpr int kFactoryArtCount = 15;

// clang-format off
inline constexpr ArtSpec kArtSpecs[kFactoryArtCount] = {
  {0,  0,  "Ampete One",         "Dragon Nebula",    "VoLumArtAmpeteOne.h",     ArtClass::Additive,  true},
  {1,  1,  "Bad Cat Mini Cat",   "Eyes in the Dark", "VoLumArtBadCat.h",        ArtClass::Split,     true},
  {2,  2,  "Brunetti XL 2",      "Verdant Fern",     "VoLumArtBrunetti.h",      ArtClass::Transform, true},
  {3,  4,  "Fryette Deliv. 120", "Spiral Galaxy",    "VoLumArtFryette.h",       ArtClass::Split,     true},
  {4,  5,  "H&K TriAmp Mk2",     "Lissajous Nebula", "VoLumArtHkTriamp.h",      ArtClass::Additive,  true},
  {5,  6,  "Lichtlaerm Prom.",   "Koch Deep",        "VoLumArtLichtlaerm.h",    ArtClass::Additive,  true},
  {6,  7,  "Marshall 2204",      "Windswept Glow",   "VoLumArtMarshall2204.h",  ArtClass::Split,     true},
  {7,  8,  "Marshall JMP 2203",  "Depth Triforce",   "VoLumArtJmp2203.h",       ArtClass::Split,     true},
  {8,  9,  "Marshall JVM",       "Levy Nebula",      "VoLumArtJvm210.h",        ArtClass::Additive,  true},
  {9,  10, "Orange OD120",       "Ember Bulb",       "VoLumArtOrangeOd120.h",   ArtClass::Additive,  true},
  {10, 11, "Orange ORS100",      "Julia Nebula",     "VoLumArtOrangeOrs100.h",  ArtClass::Additive,  true},
  {11, 12, "Sebago Texas Fl.",   "Clifford Nebula",  "VoLumArtSebago.h",        ArtClass::Additive,  true},
  {12, 13, "Soldano SLO100",     "Beacon Sweep",     "VoLumArtSoldano.h",       ArtClass::Split,     true},
  {13, 14, "THC Sunset",         "Dark Sun",         "VoLumArtThcSunset.h",     ArtClass::Split,     true},
  {14, 3,  "Diezel Herbert Mk1", "Lichtenberg Glow", "VoLumArtDiezelHerbert.h", ArtClass::Split,     true},
};
// clang-format on

// Custom-amp art catalog: 13 selectable faces (5 flat 2D harmonic fractals +
// 8 recursive fractals), each owning a dedicated header and bespoke PLAY
// animator that returns to its exact rest still on silence.
struct CustomArtSpec
{
  int style;
  const char* name;
  const char* tooltip;
  const char* file;
  bool bespokeAnimator;
};

inline constexpr int kCustomArtCount = volum::custom::kNumCustomArts;

// clang-format off
inline constexpr CustomArtSpec kCustomArtSpecs[kCustomArtCount] = {
  {0,  "Nodal Rose",       "Use Nodal Rose for the amp",       "VoLumArtCustomNodalRose.h",       true},
  {1,  "Spiral Crown",     "Use Spiral Crown for the amp",     "VoLumArtCustomSpiralCrown.h",     true},
  {2,  "Harmonic Bridge",  "Use Harmonic Bridge for the amp",  "VoLumArtCustomHarmonicBridge.h",  true},
  {3,  "Signal Labyrinth", "Use Signal Labyrinth for the amp", "VoLumArtCustomSignalLabyrinth.h", true},
  {4,  "Harmonic Weave",   "Use Harmonic Weave for the amp",   "VoLumArtCustomHarmonicWeave.h",   true},
  {5,  "Octave",           "Use Octave for the amp",           "VoLumArtCustomOctave.h",          true},
  {6,  "Volute",           "Use Volute for the amp",           "VoLumArtCustomVolute.h",          true},
  {7,  "Carillon",         "Use Carillon for the amp",         "VoLumArtCustomCarillon.h",        true},
  {8,  "Black Opal",       "Use Black Opal for the amp",       "VoLumArtCustomBlackOpal.h",       true},
  {9,  "Fanfare",          "Use Fanfare for the amp",          "VoLumArtCustomFanfare.h",         true},
  {10, "Switchback",       "Use Switchback for the amp",       "VoLumArtCustomSwitchback.h",      true},
  {11, "Portico",          "Use Portico for the amp",          "VoLumArtCustomPortico.h",         true},
  {12, "Pyrite",           "Use Pyrite for the amp",           "VoLumArtCustomPyrite.h",          true},
};
// clang-format on

// Reserved amp art: the Maple pair stays compiled and ready in the app for the
// upcoming 1993 Mesa Trem-O-Verb Rectifier and 80s Pearce G2r profiles (split
// intentionally unassigned until the amps are profiled), and is excluded from
// the ordinary custom-amp art picker.
enum class ReservedAmpArt : uint8_t
{
  ApollonianOrbit = 0,
  PenrosePrism = 1,
};

struct ReservedAmpArtSpec
{
  ReservedAmpArt id;
  const char* name;
  const char* file;
  const char* reservedFor;
};

inline constexpr int kReservedAmpArtCount = 2;

// clang-format off
inline constexpr ReservedAmpArtSpec kReservedAmpArtSpecs[kReservedAmpArtCount] = {
  {ReservedAmpArt::ApollonianOrbit, "Apollonian Orbit", "VoLumArtCustomMaple.h",
   "1993 Mesa Trem-O-Verb Rectifier / 80s Pearce G2r (split TBD)"},
  {ReservedAmpArt::PenrosePrism,    "Penrose Prism",    "VoLumArtCustomMaple.h",
   "1993 Mesa Trem-O-Verb Rectifier / 80s Pearce G2r (split TBD)"},
};
// clang-format on

inline constexpr bool kCustomArtAnimate = true;

constexpr bool CustomArtValid(int style)
{
  return style >= 0 && style < kCustomArtCount;
}

constexpr bool ReservedAmpArtValid(int idx)
{
  return idx >= 0 && idx < kReservedAmpArtCount;
}

constexpr bool ArtAnimates(int fractalCase)
{
  return fractalCase >= 0 && fractalCase < kFactoryArtCount && kArtSpecs[fractalCase].animate;
}
} // namespace volumart
