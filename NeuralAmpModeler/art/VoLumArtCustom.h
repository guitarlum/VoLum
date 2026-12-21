#pragma once

// Custom-amp art drawing and PLAY animators.
//
// Dispatches the 13 selectable custom-amp faces:
//   0..4  Nodal Rose, Spiral Crown, Harmonic Bridge, Signal Labyrinth, Harmonic Weave
//   5..12 Octave, Volute, Carillon, Black Opal, Fanfare, Switchback, Portico, Pyrite
//
// Each face owns a dedicated header and bespoke audio-reactive PLAY animator
// that returns to its exact rest still on silence. The Maple pair (Apollonian
// Orbit and Penrose Prism in VoLumArtCustomMaple.h) is reserved for the Mesa
// and Pearce amp profiles and is intentionally excluded from custom-amp dispatch.

#include "../VoLumCustomModel.h"
#include "VoLumArtAnimator.h"
#include "VoLumArtCommon.h"
#include "VoLumArtCustomBlackOpal.h"
#include "VoLumArtCustomCarillon.h"
#include "VoLumArtCustomFanfare.h"
#include "VoLumArtCustomHarmonicBridge.h"
#include "VoLumArtCustomHarmonicWeave.h"
#include "VoLumArtCustomNodalRose.h"
#include "VoLumArtCustomOctave.h"
#include "VoLumArtCustomPortico.h"
#include "VoLumArtCustomPyrite.h"
#include "VoLumArtCustomSignalLabyrinth.h"
#include "VoLumArtCustomSpiralCrown.h"
#include "VoLumArtCustomSwitchback.h"
#include "VoLumArtCustomVolute.h"

#include <functional>
#include <memory>

namespace volumart::art
{
using CustomArtPaint = std::function<void(IGraphics&, const IRECT&)>;

inline int NormalizeCustomArtStyle(int style)
{
  const int n = volum::custom::kNumCustomArts;
  return ((style % n) + n) % n;
}

inline bool DrawCustomFractalStyle(IGraphics& g, const IRECT& rect, int style)
{
  switch (NormalizeCustomArtStyle(style))
  {
    case 0: DrawCustomNodalRose(g, rect); return true;
    case 1: DrawCustomSpiralCrown(g, rect); return true;
    case 2: DrawCustomHarmonicBridge(g, rect); return true;
    case 3: DrawCustomSignalLabyrinth(g, rect); return true;
    case 4: DrawCustomHarmonicWeave(g, rect); return true;
    case 5: DrawCustomOctave(g, rect); return true;
    case 6: DrawCustomVolute(g, rect); return true;
    case 7: DrawCustomCarillon(g, rect); return true;
    case 8: DrawCustomBlackOpal(g, rect); return true;
    case 9: DrawCustomFanfare(g, rect); return true;
    case 10: DrawCustomSwitchback(g, rect); return true;
    case 11: DrawCustomPortico(g, rect); return true;
    case 12: DrawCustomPyrite(g, rect); return true;
    default: return false;
  }
}

inline std::unique_ptr<ArtAnimator> MakeBespokeCustomAnimator(int style)
{
  switch (NormalizeCustomArtStyle(style))
  {
    case 0: return MakeCustomNodalRoseAnimator();
    case 1: return MakeCustomSpiralCrownAnimator();
    case 2: return MakeCustomHarmonicBridgeAnimator();
    case 3: return MakeCustomSignalLabyrinthAnimator();
    case 4: return MakeCustomHarmonicWeaveAnimator();
    case 5: return MakeCustomOctaveAnimator();
    case 6: return MakeCustomVoluteAnimator();
    case 7: return MakeCustomCarillonAnimator();
    case 8: return MakeCustomBlackOpalAnimator();
    case 9: return MakeCustomFanfareAnimator();
    case 10: return MakeCustomSwitchbackAnimator();
    case 11: return MakeCustomPorticoAnimator();
    case 12: return MakeCustomPyriteAnimator();
    default: return nullptr;
  }
}
} // namespace volumart::art
