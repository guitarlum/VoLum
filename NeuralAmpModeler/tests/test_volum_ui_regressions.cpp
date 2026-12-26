#include "third_party/doctest.h"
#include "../config.h"
#include "../VoLumArtPickerGrid.h"
#include "../VoLumAtlasPick.h"
#include "../VoLumCustomModel.h"
#include "../VoLumDualAmpInput.h"
#include "../VoLumHostKnobMarks.h"
#include "../VoLumModeTransition.h"
#include "../VoLumSecondPress.h"
#include "../VoLumSignalLineLayout.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace
{
std::filesystem::path RepoRoot()
{
  return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
}

std::string ReadText(const std::filesystem::path& path)
{
  std::ifstream in(path, std::ios::binary);
  REQUIRE(in.good());
  std::ostringstream ss;
  ss << in.rdbuf();
  // A Windows checkout has CRLF, and a search across a line break must find the same place.
  std::string text = ss.str();
  text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
  return text;
}

// The star map's class and the headers that hold its pointer code and its drawing.
std::string ReadStarMapSource()
{
  const auto root = RepoRoot() / "NeuralAmpModeler";
  return ReadText(root / "VoLumAtlasMap.h") + "\n" + ReadText(root / "VoLumAtlasMapInput.h") + "\n"
         + ReadText(root / "VoLumAtlasMapDraw.h");
}

// Read NeuralAmpModeler.cpp plus its tail-included siblings. They are
// all part of the same plugin translation unit; we treat them as one
// logical source blob for source-string regression locks so a hygiene
// extract of a function into a *.inc.cpp file does not require updating
// every test that pinned a string in that function.
std::string ReadPluginSource()
{
  const auto root = RepoRoot() / "NeuralAmpModeler";
  std::string blob;
  blob += ReadText(root / "NeuralAmpModeler.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumLayoutBuild.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumNightAtlasMap.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumNightAtlasLine.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumNightAtlasDeck.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumSettingTips.h");
  blob += "\n";
  blob += ReadText(root / "VoLumSignalLineModel.h");
  blob += "\n";
  blob += ReadText(root / "VoLumKeyboard.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumLayoutRuntime.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumSceneRig.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumRigRepair.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumAmpMenus.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumProcessBlock.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumLoader.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumSettings.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumSettingsLocks.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumSettingsScene.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "VoLumSettingsPresets.inc.cpp");
  blob += "\n";
  blob += ReadText(root / "Unserialization.cpp");
  return blob;
}

// Comments and literals blanked out, so only names the compiler sees are left.
std::string CodeOnly(const std::string& src)
{
  std::string out;
  out.reserve(src.size());
  for (size_t i = 0; i < src.size(); ++i)
  {
    // 1'000 is a digit separator, not the start of a character.
    const bool charStart = src[i] == '\'' && (i == 0 || !std::isalnum(static_cast<unsigned char>(src[i - 1])));
    if (src.compare(i, 2, "//") == 0)
      i = std::min(src.find('\n', i), src.size());
    else if (src.compare(i, 2, "/*") == 0)
      i = std::min(src.find("*/", i + 2), src.size() - 1) + 1;
    else if (src[i] == '"' || charStart)
    {
      const char quote = src[i++];
      while (i < src.size() && src[i] != quote && src[i] != '\n')
        i += src[i] == '\\' ? 2 : 1;
    }
    else
    {
      out += src[i];
      continue;
    }
    out += ' ';
  }
  return out;
}

void RequireContains(const std::string& haystack, const char* needle)
{
  INFO(std::string(needle));
  REQUIRE(haystack.find(needle) != std::string::npos);
}

void RequireDoesNotContain(const std::string& haystack, const char* needle)
{
  INFO(std::string(needle));
  REQUIRE(haystack.find(needle) == std::string::npos);
}

std::string MemberFnUntilNext(const std::string& src, const char* signature)
{
  const auto start = src.find(signature);
  REQUIRE(start != std::string::npos);
  const auto sigEnd = src.find(')', start);
  REQUIRE(sigEnd != std::string::npos);
  const auto end = src.find(" NeuralAmpModeler::", sigEnd);
  REQUIRE(end != std::string::npos);
  return src.substr(start, end - start);
}

// The same for a member written inside its class.
std::string InlineMember(const std::string& src, const std::string& signature)
{
  const auto start = src.find(signature);
  REQUIRE(start != std::string::npos);
  const auto end = src.find("\n  }", start);
  REQUIRE(end != std::string::npos);
  return src.substr(start, end - start);
}

struct ModeSnapshotHarness
{
  volum::PendingModeSnapshotChanges pending;
  int currentMode = 0;
  int trackedMode = 0;
  int liveKnob = 13;
  int slots[2]{10, 20};
  int saveCalls = 0;
  int restoreCalls = 0;

  void AudioThreadChange(int mode)
  {
    currentMode = mode;
    pending.Request(volum::ModeSnapshotTarget::Chorus);
  }

  void ApplyPendingOnMainThread()
  {
    const unsigned mask = pending.Take();
    volum::ApplyPendingModeSnapshotChange((mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Chorus)) != 0,
                                          currentMode, 2, volum::PendingModeAction::Apply, trackedMode,
                                          [this](int mode) {
                                            ++saveCalls;
                                            slots[mode] = liveKnob;
                                          },
                                          [this](int mode) {
                                            ++restoreCalls;
                                            liveKnob = slots[mode];
                                          });
  }

  void SaveCurrentToTrackedMode() { slots[trackedMode] = liveKnob; }

  void IdleTick()
  {
    ApplyPendingOnMainThread();
    SaveCurrentToTrackedMode();
  }

  void Serialize()
  {
    ApplyPendingOnMainThread();
    SaveCurrentToTrackedMode();
  }
};

struct OktaverbSnapshotHarness
{
  volum::PendingModeSnapshotChanges pending;
  bool oktaverbSelected = true;
  int currentSubMode = 0;
  int rememberedSubMode = 0;
  int liveKnob = 13;
  int slots[2]{10, 20};

  void AudioThreadSubModeChange(int mode)
  {
    currentSubMode = mode;
    pending.Request(volum::ModeSnapshotTarget::Oktaverb);
  }

  void AudioThreadReverbKnobChange(int value)
  {
    liveKnob = value;
    volum::SaveTrackedModeSnapshot(2, rememberedSubMode, [this](int slot) { slots[slot] = liveKnob; });
  }

  void AudioThreadReverbAndSubModeChange(int mode)
  {
    oktaverbSelected = true;
    currentSubMode = mode;
    pending.Request(volum::ModeSnapshotTarget::Reverb);
    pending.Request(volum::ModeSnapshotTarget::Oktaverb);
  }

  volum::PendingModeResult ApplyPendingOnMainThread()
  {
    const unsigned mask = pending.Take();
    const int requestedSubMode = currentSubMode;
    if ((mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Reverb)) != 0)
    {
      // _VolumRestoreReverbModeSnapshot(Oktaverb) restores the remembered
      // sub-mode and its knobs before the pending nested transition runs.
      currentSubMode = rememberedSubMode;
      liveKnob = slots[rememberedSubMode];
    }
    const auto action = volum::OktaverbPendingModeAction(oktaverbSelected, false);
    return volum::ApplyPendingNestedModeSnapshotChange(
      (mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Oktaverb)) != 0, requestedSubMode, 2, action,
      rememberedSubMode, [this](int slot) { slots[slot] = liveKnob; }, [this](int slot) { liveKnob = slots[slot]; },
      [this](int mode) { currentSubMode = mode; });
  }
};
} // namespace

TEST_CASE("The signal line shows every effect's live state, whoever changed it")
{
  // The sections used to be pushed on focus changes, so a DELAY switched by the host or
  // MIDI kept its old picture. They now read the parameters once per tick.
  const std::string source = ReadPluginSource();
  RequireContains(source, "e.on = GetParam(switches.active)->Bool();");
  for (const char* file : {"VoLumPedalColumn.h", "VoLumAmpStrip.h", "VoLumStarRow.h"})
  {
    INFO(file);
    const std::string control = ReadText(RepoRoot() / "NeuralAmpModeler" / file);
    RequireContains(InlineMember(control, "  bool IsDirty() override\n"), "Poll();");
  }
  const std::string column = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPedalColumn.h");
  RequireContains(column, "const auto next = mView->Effect(mSection);");
  CHECK(volum::line::SwitchesFor(volum::line::Delay).active == kDelayActive);
  CHECK(volum::line::SwitchesFor(volum::line::Reverb).active == kReverbActive);
}

TEST_CASE("Chorus leads the POST half in BUILD and keeps its Throat motif in PLAY")
{
  using namespace volum::line;
  const std::string motifs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumTriptychMotifs.h");

  CHECK(static_cast<int>(Chorus) == static_cast<int>(Amp) + 1);
  CHECK(FocusForSection(Chorus) == EVoLumEffectFocus::CHORUS);
  CHECK(SwitchesFor(Chorus).active == kChorusActive);
  CHECK(SwitchesFor(Chorus).mode == kChorusMode);
  CHECK(ModeNames(Chorus).size() == 4);
  // Throat motif: wormhole mouths + straight generators, not another LFO curve.
  RequireContains(motifs, "DrawChorusThroatMotif");
  RequireContains(motifs, "effect == EVoLumEffectFocus::CHORUS");
}

TEST_CASE("Linux GL2 loads the same heavier Josefin weights as Windows")
{
  const std::string build = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  RequireContains(build, "#if defined(OS_WIN) || defined(OS_LINUX)");
  RequireContains(build, "pGraphics->LoadFont(\"Josefin-Bold\", JOSEFINSANS_BOLD_HEAVY_FN);");
  // macOS stays on the lighter pair.
  RequireContains(build, "pGraphics->LoadFont(\"Josefin-Sans\", JOSEFINSANS_FN);");
}

TEST_CASE("NAM fusion art draws the new figure and keeps the legacy one behind VOLUM_NAM_ART_LEGACY")
{
  const std::string motifs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumTriptychMotifs.h");

  // Both NAM cards route through the one switch, mirrored so the fingers meet at the seam.
  RequireContains(motifs, "DrawNamFusionMotif(g, r, +1, dimmed);");
  RequireContains(motifs, "DrawNamFusionMotif(g, r, -1, dimmed);");
  RequireDoesNotContain(motifs, "DrawFusionFigure(g, r, +1, dimmed);");
  RequireDoesNotContain(motifs, "DrawFusionFigure(g, r, -1, dimmed);");

  // Unset draws the new figure; only exactly "1" brings the old one back.
  RequireContains(motifs, "inline void DrawFusionFigure(IGraphics& g, const IRECT& r, int dir, bool dimmed)");
  RequireContains(motifs, "inline void DrawFusionFigureLegacy(IGraphics& g, const IRECT& r, int dir, bool dimmed)");
  RequireContains(motifs, "ParseNamArtLegacy(std::getenv(\"VOLUM_NAM_ART_LEGACY\"))");
  RequireContains(motifs, "return value && value[0] == '1' && value[1] == '\\0';");
  const auto sw = motifs.find("inline void DrawNamFusionMotif(");
  REQUIRE(sw != std::string::npos);
  const std::string body = motifs.substr(sw, motifs.find("\n}", sw) - sw);
  const auto legacyAt = body.find("DrawFusionFigureLegacy(g, r, dir, dimmed);");
  const auto newAt = body.find("DrawFusionFigure(g, r, dir, dimmed);");
  REQUIRE(body.find("if (legacy)") != std::string::npos);
  REQUIRE(legacyAt != std::string::npos);
  REQUIRE(newAt != std::string::npos);
  REQUIRE(body.find("else", legacyAt) < newAt);
}

TEST_CASE("NAM fusion figure is drawn from one joint table that holds the fusion pose")
{
  // The owner rejected the v2 figure (upright, ballet kick, heart arms) as "dancing".
  // Read the traced table back and check the stance, not just that it exists.
  const std::string motifs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumTriptychMotifs.h");
  const auto tableAt = motifs.find("constexpr float kFusionPose[kFjCount][2] = {");
  REQUIRE(tableAt != std::string::npos);
  RequireContains(motifs, "Pt{seam - fd * (1.f - kFusionPose[j][0]) * bw, top + kFusionPose[j][1] * bh}");
  std::smatch m;
  REQUIRE(std::regex_search(motifs, m, std::regex(R"(kFusionAspect = ([0-9.]+)f)")));
  const float aspect = std::stof(m[1].str());
  REQUIRE(std::regex_search(motifs, m, std::regex(R"(kFusionHeadR = ([0-9.]+)f)")));
  const float headR = std::stof(m[1].str());

  const std::string table = motifs.substr(tableAt, motifs.find("};", tableAt) - tableAt);
  std::map<std::string, std::pair<float, float>> joint;
  const std::regex row(R"(\{([0-9.]+)f, ([0-9.]+)f\}, // (\w+))");
  for (std::sregex_iterator it(table.begin(), table.end(), row), end; it != end; ++it)
    joint[(*it)[3].str()] = {std::stof((*it)[1].str()), std::stof((*it)[2].str())};
  REQUIRE(joint.size() == 22);
  auto u = [&](const char* n) { return joint.at(n).first; };
  auto v = [&](const char* n) { return joint.at(n).second; };
  // A real reference, not a structured binding: doctest CAPTURE puts the name in a
  // lambda, and archive clang-15 rejects capturing a binding.
  for (const auto& entry : joint)
  {
    const std::string& name = entry.first;
    const auto& uv = entry.second;
    CAPTURE(name);
    CHECK(uv.first >= 0.f);
    CHECK(uv.first <= 1.f);
    CHECK(uv.second >= 0.f);
    CHECK(uv.second <= 1.f);
  }

  // Two index-finger contacts on the seam: one over the head, one at chest height.
  CHECK(u("tipTop") == 1.f);
  CHECK(u("tipLow") == 1.f);
  CHECK(v("tipTop") < v("head") - headR);
  CHECK(v("tipLow") > v("head"));
  CHECK(v("tipLow") < v("pelvis"));
  // Outer arm arcs over the head; the inner elbow drops below the finger it points.
  CHECK(v("elbowTop") < v("head") - headR);
  CHECK(v("elbowLow") > v("tipLow"));
  // Deep wide crouch: every heel and toe on the floor, hips low, the outer toe out
  // at the far edge and the inner knee bent forward of its ankle.
  for (const char* foot : {"heelOut", "toeOut", "heelIn", "toeIn"})
  {
    CAPTURE(foot);
    CHECK(v(foot) > 0.95f);
  }
  CHECK(v("pelvis") > 0.55f);
  CHECK(v("pelvis") < 0.7f);
  CHECK(u("toeOut") < 0.05f);
  CHECK(u("kneeIn") > u("ankleIn"));
  CHECK(v("kneeOut") > v("pelvis"));
  // Torso leans 35-50 degrees from vertical toward the partner, head dropped in past the neck.
  const float lean = std::atan2((u("neck") - u("pelvis")) * aspect, v("pelvis") - v("neck")) * 57.2958f;
  CHECK(lean > 35.f);
  CHECK(lean < 50.f);
  CHECK(u("head") > u("neck"));
}

TEST_CASE("Clear and close affordances stroke a cross instead of drawing U+00D7")
{
  // Josefin ships no U+00D7, so "Ã—" renders as a tofu box. Every clear/close
  // affordance must go through DrawCrossGlyph.
  const std::string helpers = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumColorHelpers.h");
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string settings = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");

  RequireContains(helpers, "inline void DrawCrossGlyph(");
  RequireContains(play, "DrawCrossGlyph(g, clear,");
  RequireContains(play, "DrawCrossGlyph(g, PickerCloseRect()");
  // The glyph itself must never come back as text in these two surfaces.
  RequireDoesNotContain(play, "\xC3\x97\"");
  RequireDoesNotContain(settings, "\xC3\x97\"");
}

TEST_CASE("PLAY rail rows restore the list clip so none escape over the pinned Add")
{
  // IGraphics has no clip stack: an inner PathClipRegion() with no argument
  // clears the rail-list scissor entirely, and an inverted intersection is
  // treated as "no clip". Either one let the last row paint over Add.
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");

  RequireContains(play, "void DrawSlot(IGraphics& g, const IRECT& row, int index, const IRECT& clip)");
  RequireContains(play, "const IRECT c = r.Intersect(clip);");
  RequireContains(play, "if (c.W() <= 0.f || c.H() <= 0.f)");
  RequireContains(play, "g.PathClipRegion(clip);");
  RequireContains(play, "if (row.B > list.T + 0.5f && row.T < list.B - 0.5f)");
}

TEST_CASE("PLAY hero art maps through FractalCaseForAmp like BUILD's stars")
{
  // Passing the raw amp index drew a different fractal in PLAY than in BUILD for
  // the same amp.
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string map = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAtlasArt.h");

  RequireContains(map, "DrawHeroFractalArt(g, r, FractalCaseForAmp(amp));");
  RequireContains(play, "DrawHeroFractalArt(g, paint, FractalCaseForAmp(art));");
}

TEST_CASE("Settings update notice self-gates so opening Settings cannot resurrect it")
{
  // NAMSettingsPageControl::HideAnimated calls IContainerBase::Hide(false), which
  // un-hides every descendant. A Hide()-based update button therefore reappeared
  // with no update pending; the notice must decide inside Draw instead.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");

  RequireContains(overlay, "class VoLumUpdateNoticeControl");
  RequireContains(overlay, "if (!mAvailable)");
  RequireContains(overlay, "return mAvailable && IControl::IsHit(x, y);");
  // An empty version must not render "Update available:  - What's new".
  RequireContains(overlay, "version.empty() ? \"Update available");
  RequireContains(controls, "mUpdateNotice->SetUpdate(available, version, notes, checkError);");
  RequireDoesNotContain(controls, "mUpdateButton->Hide(!available);");
  // Auto-check state must be visible; IVToggleControl drew neither frame nor value here.
  RequireContains(overlay, "class VoLumSettingsCheckboxControl");
  RequireContains(controls, "mAutoCheck->SetChecked(autoCheck);");
  RequireDoesNotContain(controls, "new IVToggleControl");
  // One left-aligned stack: a right-floating, vertically-centred pill drew the
  // release notes through the checkbox and off the card.
  RequireContains(controls, "volum::LayoutAboutCard(body.W(), body.H())");
  RequireContains(
    controls, "new VoLumUpdateNoticeControl(IRECT(body.L, body.T + l.noticeT, body.R, body.T + l.noticeB)");
  RequireDoesNotContain(controls, "left.ReduceFromRight((GetRECT().W() - colGap) * 0.44f)");
  RequireContains(overlay, "return IRECT(mRECT.L, mRECT.T, mRECT.L + w, mRECT.T + h);");
  RequireDoesNotContain(overlay, "return IRECT(mRECT.R - w, mRECT.MH() - h * 0.5f, mRECT.R, mRECT.MH() + h * 0.5f);");
  RequireContains(overlay, "g.PathClipRegion(notes);");
}

TEST_CASE("Shortcut info columns are weighted and clipped so Navigate cannot bleed")
{
  // "PRE / AMP / POST" is ~95 px of the ~142 px Navigate needs; at an equal third
  // it overflowed the divider onto the Edit column's keys.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");

  RequireContains(overlay, "const float navW = colBand * 0.47f;");
  RequireContains(overlay, "g.PathClipRegion(descR);");
  RequireDoesNotContain(overlay, "const float colW = (body.W() - 2.f * gap) / 3.f;");
}

TEST_CASE("Settings is exactly three tabs and every locked capability still has a home")
{
  // The one-page overlay could not hold calibration, output mode, performance,
  // MIDI, shortcuts, model info, about and update at 900x600 without clipping its
  // own footer onto the panel's corner accents. MIDI is a tab of its own since
  // 1.3.0: it carries the Program Change assignment list, which does not fit on a
  // card beside three other cards.
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsTabs.h");

  RequireContains(tabs, "class VoLumSettingsTabStripControl");
  RequireContains(controls, "kTabNames[kTabCount] = {\"SIGNAL\", \"MIDI\", \"SYSTEM\"}");
  RequireContains(controls, "static constexpr int kTabCount = 3;");
  RequireContains(controls, "void _BuildSignalTab(const IRECT& body)");
  RequireContains(controls, "void _BuildMidiTab(const IRECT& body)");
  RequireContains(controls, "void _BuildSystemTab(const IRECT& body)");

  // SIGNAL owns the audio path.
  RequireContains(controls, "\"Input calibration\", mControlNames.inputGroupFrame");
  RequireContains(controls, "\"Output mode\", mControlNames.outputGroupFrame");
  RequireContains(controls, "\"Performance\", mControlNames.perfGroupFrame");
  RequireContains(controls, "audioHintStr");
  // MIDI owns the channel and the assignments.
  RequireContains(controls, "\"What this VoLum listens to\", mControlNames.midiGroupFrame");
  RequireContains(controls, "\"What each program number plays\"");
  RequireContains(controls, "mControlNames.midiMapGroupFrame");
  // SYSTEM owns this install.
  RequireContains(controls, "\"Keyboard shortcuts\"");
  RequireContains(controls, "\"Model information\"");
  RequireContains(controls, "\"Back up your library\"");
  RequireContains(controls, "mControlNames.aboutGroupFrame");

  // Both tabs live in one container, so every show path that un-hides all
  // descendants has to re-assert which tab owns the body.
  RequireContains(controls, "void _ApplyTabVisibility()");
  // Twice: once for HideAnimated's immediate un-hide, once for the fade's final
  // IContainerBase::Hide(false).
  size_t applied = 0;
  for (size_t pos = controls.find("_ApplyTabVisibility();"); pos != std::string::npos;
       pos = controls.find("_ApplyTabVisibility();", pos + 1))
    ++applied;
  CHECK(applied >= 3); // OnAttached + HideAnimated + animation end
  RequireContains(controls, "if (!mWillHide)");
}

TEST_CASE("The Settings MIDI tab and PLAY are two views of one Sound map")
{
  // Owner override to .scratch/midi-control/spec.md: the assignment list lives on
  // both surfaces. What must never happen is a second store - both have to read
  // registry.midiSoundMap through BuildPlaySlots and write it through the plugin's
  // assign/clear pair, or the two lists drift apart the moment one is edited.
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsTabs.h");
  const std::string view = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitch.h");
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const std::string presets = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsPresets.inc.cpp");

  RequireContains(tabs, "class VoLumMidiChannelControl");
  RequireContains(tabs, "class VoLumMidiRecallCcControl");
  RequireContains(tabs, "\"Recall CC\"");
  RequireContains(tabs, "Value is the program number.");
  RequireContains(tabs, "\"All channels\"");
  RequireContains(tabs, "MIDI calls this Omni.");
  RequireContains(view, "class VoLumMidiFootswitchControl");
  RequireContains(controls, "void SetMidiChannel(int channel)");
  RequireContains(controls, "void SetMidiRecallCc(int cc)");
  RequireContains(controls, "void SetMidiSoundMap(");
  RequireContains(layout, "settingsPage->SetMidiCallbacks([pPlugin](int channel)");
  RequireContains(layout, "pPlugin->_VolumSetMidiRecallCc(cc)");

  // Both surfaces derive their rows from the same pure model helper. PLAY's rows
  // are built once per refresh in the runtime and handed to SetData.
  const std::string playRuntime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  RequireContains(view, "volum::BuildPlaySlots(factory, registry)");
  RequireContains(playRuntime, "volum::BuildPlaySlots(mVolumFactoryPresets, registry)");
  RequireContains(view, "volum::BuildSoundChoices(factory, registry)");
  RequireContains(playRuntime, "volum::BuildSoundChoices(mVolumFactoryPresets, registry)");
  RequireContains(play, "void SetData(std::vector<volum::PlaySlot> slots, std::vector<volum::SoundChoice> choices,");

  // Both write through the same plugin methods; the Settings tab keeps no copy
  // of its own, and the panel is refilled from the live registry. The
  // footswitch view has no insert: a switch's position is its program number.
  RequireContains(layout, "settingsPage->SetMidiSoundMapCallbacks(");
  RequireContains(layout, "settingsPage->SetMidiSoundMapSwap(");
  RequireDoesNotContain(layout, "settingsPage->SetMidiSoundMapInsert(");
  RequireContains(layout, "pPlugin->_VolumSwapPlaySounds(a, b)");
  RequireContains(layout, "pPlugin->_VolumAssignPlaySound(slot, sound)");
  RequireContains(layout, "pPlugin->_VolumClearPlaySound(slot)");
  RequireContains(presets, "page->SetMidiSoundMap(mVolumFactoryPresets, volum::content::GlobalContentStore().reg(),");
  RequireDoesNotContain(tabs, "midiSoundMap =");
  RequireDoesNotContain(view, "midiSoundMap =");

  // The pre-1.3.0 duplicate-list control is still gone; this is a new one.
  RequireDoesNotContain(overlay, "VoLumMidiSettingsControl");
}

TEST_CASE("The Settings MIDI tab says program numbers, and never calls a Sound row a channel")
{
  // Two unrelated MIDI numbers meet on this tab. Before 1.3.0 the copy let them
  // share vocabulary - a card captioned CHANNEL over a column headed PC - so a
  // guitarist reasonably read the rows as sixteen more channels. The listen
  // filter now leads with what it does, and the rows are program numbers
  // everywhere they are named.
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsTabs.h");

  RequireContains(controls, "\"What this VoLum listens to\", mControlNames.midiGroupFrame");
  RequireContains(tabs, "\"All channels\"");
  RequireContains(tabs, "\"One channel\"");
  // Omni survives exactly once, as the parenthetical for players who know it.
  RequireContains(tabs, "MIDI calls this Omni.");
  // The two situations that actually decide the answer, in the player's terms.
  RequireContains(tabs, "One guitarist, one board: leave this on All channels.");
  RequireContains(tabs, "Two VoLums on one MIDI cable");
  // The old stepper legend is gone: a default install only ever showed "Omni",
  // and "Ch 7" made the filter look like one of the numbered rows below it.
  RequireDoesNotContain(tabs, "\"CHANNEL\"");
  RequireDoesNotContain(tabs, "\"Ch \"");

  const auto midiClass = tabs.find("class VoLumMidiChannelControl");
  const auto midiEnd = tabs.find("class VoLumMidiRecallCcControl");
  REQUIRE(midiClass != std::string::npos);
  REQUIRE(midiEnd != std::string::npos);
  const std::string midiBody = tabs.substr(midiClass, midiEnd - midiClass);
  RequireContains(midiBody, "DrawVoLumSegmentSwitch(");
  RequireDoesNotContain(midiBody, "AmberPicker");
  RequireContains(controls, "DrawVoLumSegmentSwitch(");
  RequireContains(controls, "ReduceFromTop(134.f)");

  // The footswitch view names its numbers the same way: program numbers on
  // banks of switches, never "PC" and never a channel.
  const std::string view = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitch.h")
                           + ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitchDraw.h");
  RequireContains(controls, "\"What each program number plays\"");
  RequireContains(view, "\"Program numbers \"");
  RequireContains(view, "\"BANK\"");
  RequireContains(view, "Sound for program number ");
  RequireContains(view, "Click a switch to give its program number a Sound.");
  RequireDoesNotContain(view, "\"PC\"");
  RequireDoesNotContain(view, "\"PC ");
  RequireDoesNotContain(view, "hannel");
  RequireDoesNotContain(view, "Sound for Program Change ");
}

TEST_CASE("Settings moves a Sound between program numbers only through swap, so no edit can drop a Sound")
{
  // The footswitch view replaced the retype-the-number field: a switch's
  // position is its program number, so moving a Sound is dragging its switch.
  // Every drop routes through SwapMidiSoundSlots: onto a free number it is a
  // move, onto an occupied one an exchange. Clicking a switch opens the Sound
  // picker for that number directly; there is no separate number step.
  const std::string view = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitch.h");
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");

  RequireContains(view, "OpenPicker(from);");
  RequireContains(view, "void SetSwapCallback(SwapCallback swap)");
  RequireContains(view, "volum::footswitch::DecideDrop(from, to, SlotAt(from) != nullptr, SlotAt(to) != nullptr)");
  RequireContains(view, "if (action != volum::footswitch::DropAction::None && mSwap)");
  RequireContains(view, "mSwap(from, to);");
  RequireContains(view, "void DrawDragGhost(IGraphics& g)");
  RequireContains(layout, "pPlugin->_VolumSwapPlaySounds(a, b)");
  RequireDoesNotContain(view, "InsertCallback");
  RequireDoesNotContain(view, "ParseNumericEntry");

  // A drag can page: arrows once per entry, pips straight to their bank.
  RequireContains(view, "if (mDragPageKind != hit.kind)");
  const auto track = view.find("void UpdateDragTarget(float x, float y)");
  REQUIRE(track != std::string::npos);
  const auto pip = view.find("if (hit.kind == volum::footswitch::HitKind::Pip)", track);
  REQUIRE(pip != std::string::npos);
  CHECK(view.find("SetBank(hit.index);", pip) - pip < 80);
  // The picker a switch opens is the shared, scrollable Sound list.
  const std::string picker = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiSoundPicker.h");
  RequireContains(view, "VoLumSoundPickerPanel mPicker;");
  RequireContains(picker, "volum::scroll::Interaction");
}

TEST_CASE("The SYSTEM tab's Content library row opens the live Pack modal")
{
  // .scratch/pack/spec.md puts Export/Import Pack in Gear -> Settings. Pack IO is
  // merged now, so the row must be the wired one: the inert placeholder that once
  // reserved the slot in VoLumSettingsTabs.h has to be gone, or the two classes
  // shadow each other and the dead one can win the overload.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsTabs.h");
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");

  RequireContains(overlay, "class VoLumSettingsPackRowControl");
  RequireContains(overlay, "\"Export Pack...\"");
  RequireContains(overlay, "\"Import Pack...\"");
  RequireDoesNotContain(tabs, "class VoLumSettingsPackRowControl");
  RequireDoesNotContain(overlay, "Not enabled in this build.");

  // Wired end to end: the row takes both callbacks, the page exposes the setter,
  // and the layout hands the plugin's Pack entry points down.
  RequireContains(controls, "new VoLumSettingsPackRowControl(");
  RequireContains(controls, "mOnExportPack();");
  RequireContains(controls, "mOnImportPack();");
  RequireContains(controls, "void SetPackCallbacks(");
  RequireContains(layout, "SetPackCallbacks(");
}

TEST_CASE("Every full-canvas overlay is attached above the PLAY/BUILD mode pair")
{
  // Attach order is z-order, and the 1.3.0 bug was attaching the mode pair last:
  // it then painted and hit-tested on top of Settings, Pack, Manage, the confirm
  // modal, the tuner and the metronome. It only has to outrank the PLAY surface,
  // which owns the whole main panel while visible; every real overlay comes after.
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");

  const auto toggle = layout.find("AttachControl(modeToggle, kCtrlTagVoLumModeToggle)");
  const auto playSurface = layout.find("kCtrlTagVoLumPlaySurface);");
  REQUIRE(toggle != std::string::npos);
  REQUIRE(playSurface != std::string::npos);
  INFO("the mode pair must stay clickable over the PLAY surface");
  CHECK(playSurface < toggle);

  for (const char* overlay :
       {"AttachControl(settingsPage, kCtrlTagSettingsBox)", "AttachControl(pack, kCtrlTagVoLumPackOverlay)",
        "AttachControl(overlay, kCtrlTagVoLumCustomOverlay)",
        "AttachControl(new VoLumConfirmDialogControl(b), kCtrlTagVoLumConfirm)",
        "AttachControl(tunerCtrl, kCtrlTagVoLumTuner)", "AttachControl(metCtrl, kCtrlTagVoLumMetronome)"})
  {
    INFO(overlay);
    const auto at = layout.find(overlay);
    REQUIRE(at != std::string::npos);
    CHECK(toggle < at);
  }

  // Destination glyph, brass family, hover names the other mode.
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const auto ctrl = play.find("class VoLumModeToggleControl");
  const auto ctrlEnd = play.find("class VoLumPlaySurfaceControl");
  REQUIRE(ctrl != std::string::npos);
  REQUIRE(ctrlEnd != std::string::npos);
  const std::string body = play.substr(ctrl, ctrlEnd - ctrl);
  RequireContains(body, "DrawVoLumSelection(g, mRECT, false, mMouseIsOver, VoLumSelectionStyle::Brass, 3.f, 1.5f);");
  RequireContains(body, "SelectionInkColor(VoLumSelectionStyle::Brass");
  RequireDoesNotContain(body, "AmberPicker");
  RequireDoesNotContain(body, "static constexpr float kCellW = 30.f;");
  RequireDoesNotContain(body, "mSplitX");
  RequireContains(body, "volum::UiMode Destination() const");
  RequireContains(body, "mCallback(Destination());");
  RequireContains(body, "static void DrawPlayGlyph(IGraphics& g, const IRECT& r, const IColor& ink)");
  RequireContains(body, "static void DrawBuildGlyph(IGraphics& g, const IRECT& r, const IColor& ink)");
  RequireContains(body, "SetTooltip(tip);");
  RequireContains(body, "Destination() == volum::UiMode::Play ? \"Switch to PLAY\" : \"Switch to BUILD\"");
  RequireContains(layout, "LayoutHeaderChrome(mainL, mainR, b.T)");
  RequireContains(layout, "IRECT(header.toggleL, header.inkT, header.toggleR, header.inkB)");
  RequireContains(layout, "presetBarArea(header.presetL, header.inkT, header.presetR, header.inkB)");
  RequireDoesNotContain(layout, "IRECT(mainR - 218.f, b.T + 12.f, mainR - 128.f, b.T + 42.f)");
  RequireDoesNotContain(layout, "IRECT(mainR - 202.f, b.T + 14.f, mainR - 134.f, b.T + 40.f)");
  RequireDoesNotContain(play, "const IRECT chip(h.MW() - 66.f, h.T + 14.f, h.MW() + 66.f, h.T + 40.f);");
  RequireDoesNotContain(play, "\"MIDI IN\"");
  RequireDoesNotContain(play, "h.R - 344.f");
}

TEST_CASE("PLAY assignment drag swaps or inserts among existing program numbers")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");

  RequireContains(play, "using SwapCallback = std::function<void(int, int)>;");
  RequireContains(play, "CommitRailDrop(");
  RequireContains(play, "DrawRailDrop(");
  RequireContains(layout, "_VolumSwapPlaySounds(a, b)");
  RequireContains(layout, "_VolumInsertPlaySound(from, before)");
  RequireContains(runtime, "volum::content::SwapMidiSoundSlots(store.reg(), slotA, slotB)");
  RequireContains(runtime, "InsertMidiSoundAmongAssigned");
  RequireContains(runtime, "FollowLiveSlotAfterReorder");
  RequireContains(runtime, "_VolumSyncLivePlaySlotFromActivePair");
  RequireContains(play, "mRecall(slot.slot, slot.sound);");
  RequireContains(play, "mAddHeard()");
  RequireContains(play, "mod.R");
  RequireContains(play, "mEditInBuild(static_cast<int>(kStompFocus[static_cast<size_t>(i)]))");

  RequireContains(play, "IRECT AssignRectForRow(int index) const");
  RequireContains(play, "DrawPenGlyph(g, assign, VoLumColors::TEXT_BRIGHT);");
  RequireContains(play, "if (AssignRectForRow(row).Contains(x, y))");

  RequireContains(play, "OpenPicker(volum::AddPickerStartSlot(FirstFreeSlot()), true);");
  RequireContains(play, "SetEditSlot(mEditSlot - 1);");
  RequireContains(play, "volum::ParseNumericEntry(str, parsed)");
  RequireContains(play, "if (number >= 0 && number < volum::kMidiSoundSlotCount)");
  RequireContains(play, "if (mod.R)");
  RequireContains(play, "kNoValIdx");
  RequireContains(play, "\"replaces \"");
}

TEST_CASE("PLAY row art is a layer-cached mini fractal, and the rail scrolls like the sidebar")
{
  // The rail used to call DrawHeroFractalArt per row per frame into a 48x64
  // portrait strip: that is the hero renderer, and a hero composition cropped to a
  // strip reads as a smear rather than as art. Row art is now the same mini
  // fractal the sidebar draws, cached per art id and blitted with DrawFittedLayer
  // so it survives a window resize (regression B3).
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");

  RequireContains(play, "if (!g.CheckLayer(mFactoryArtLayers[(size_t)amp]))");
  RequireContains(play, "DrawSidebarMiniFractal(");
  RequireContains(play, "FractalCaseForAmp(amp)");
  RequireContains(play, "g.DrawFittedLayer(art, thumb, nullptr);");
  RequireContains(play, "void OnRescale() override");
  RequireContains(play, "for (auto& layer : mFactoryArtLayers)");
  RequireDoesNotContain(play, "|| g.CheckLayer(");
  RequireDoesNotContain(play, "DrawHeroFractalArt(g, thumb");
  // Layers are built before the rail list clip: StartLayer mutates the clip region.
  const auto build = play.find("BuildRowArtLayers(g);");
  const auto clipList = play.find("g.PathClipRegion(list);");
  REQUIRE(build != std::string::npos);
  REQUIRE(clipList != std::string::npos);
  CHECK(build < clipList);

  // Precision vs detent, and an eased target - the sidebar's exact split. Jumping a
  // whole kRowPitch per event with no animation made a trackpad flick teleport.
  RequireContains(play, "if (std::abs(d) < 1.f)");
  RequireContains(play, "mRailScroll = mRailScrollTarget;");
  RequireContains(play, "void StartRailScrollAnim()");
  RequireContains(play, "mRailScroll += (mRailScrollTarget - mRailScroll) * 0.45f;");
}

TEST_CASE("PLAY speaks BUILD's palette: brass chrome, teal only for SUPPORT and amp names")
{
  // Switching modes must not change the colour of the instrument. PLAY shipped on a
  // blue-green canvas with teal frames on the board, the rail rows, the header chip
  // and the OUT meter, so BUILD and PLAY read as two different products. Teal is
  // VoLum's SUPPORT-lane identity; on this surface only the secondary amp name and
  // the SUPPORT panel may use it.
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string core = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCoreControls.h");

  // The same dark canvas BUILD paints.
  RequireContains(core, "g.FillRect(IColor(255, 12, 12, 18), mRECT);");
  RequireContains(play, "FillVGradient(g, mRECT, IColor(255, 21, 21, 29), IColor(255, 12, 12, 18));");
  RequireContains(play, "DrawVignette(g, mRECT, 72);");
  RequireDoesNotContain(play, "IColor(255, 20, 26, 36)");

  // A lit stomp is the motif at full brightness, same as BUILD's PRE/POST tiles.
  // Brass selection, a gold LED, and gold captions were the yellow brick that
  // replaced the art the moment more than two pedals were on.
  RequireContains(play, "DrawEffectMotif(g, motif, kStompFocus[i], !on);");
  RequireDoesNotContain(play, "DrawVoLumSelection(g, r, true, false, VoLumSelectionStyle::Brass, 2.f, 0.f);");
  RequireDoesNotContain(play, "g.FillCircle(VoLumColors::GOLD, r.R - 12.f, r.T + 11.f, 2.5f);");
  RequireDoesNotContain(play, "IColor(58, 252, 222, 145)");

  // Chrome that explained itself, or labelled a column that is not there.
  RequireDoesNotContain(play, "stomp to bypass the live rig");
  RequireDoesNotContain(play, "\"PC\"");

  // Teal survives in exactly two places: the SUPPORT amp panel and the secondary
  // amp name under the live title.
  size_t tealUses = 0;
  for (size_t at = play.find("VoLumColors::TEAL"); at != std::string::npos; at = play.find("VoLumColors::TEAL", at + 1))
    ++tealUses;
  INFO("teal uses in VoLumPlaySurface.h: " << tealUses);
  CHECK(tealUses <= 6);
  RequireContains(play, "g.DrawText(VoLumType::Label(10.f, VoLumColors::TEAL_DIM, EAlign::Near), secondary.c_str()");
}

TEST_CASE("PLAY consumes up/down to step Sounds and never falls through to BUILD")
{
  // Before 1.3.0 the PLAY branch returned false for every key, so arrows did
  // nothing at all; returning them unhandled instead would be worse, because the
  // BUILD amp list behind PLAY would silently switch amps.
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  const std::string model = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayModel.h");

  RequireContains(layout, "const int stomp = (key.VK >= '1' && key.VK <= '8')");
  RequireContains(layout, "_VolumTogglePlayBypass(volum::kPlayBypassParamNames");
  RequireContains(layout, "key.VK == kVK_LEFT || key.VK == kVK_RIGHT");
  RequireContains(layout, "_VolumStepPlaySlot((key.VK == kVK_UP || key.VK == kVK_LEFT) ? -1 : 1);");
  RequireContains(layout, "T / M / H / Ctrl+S fall through to the shared handler.");
  RequireDoesNotContain(layout, "_VolumStepPlaySlot(key.VK == kVK_UP ? -1 : 1);");
  // A modal over PLAY owns the keyboard.
  RequireContains(layout, "kCtrlTagVoLumPackOverlay, kCtrlTagVoLumCustomOverlay");

  // The step goes through the same recall a rail click uses, and the decision of
  // which slot is next is a pure helper with its own doctest.
  RequireContains(runtime, "volum::StepAssignedSlot(slots, mVolumLastRecalledPlaySlot, dir)");
  RequireContains(runtime, "VolumRecallSound(slot.sound.ampId, slot.sound.presetId)");
  RequireContains(model, "inline int StepAssignedSlot(");

  // Documented where the keyboard is documented, with the key spelled out: the
  // first attempt used U+2191/2193 arrow glyphs, which Josefin does not have, so
  // the cheat sheet shipped a labelled row with an empty key column.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");
  RequireContains(overlay, "\"Up/Dn\", \"Sound in PLAY\"");
  RequireContains(overlay, "\"1-8\", \"stomps in PLAY\"");
}

TEST_CASE("Pack export offers Sound, whole-amp and Everything, and the closure is not a footnote")
{
  // The tick list shipped as one undifferentiated column of amps and presets with
  // the closure as a grey line under it. A player could not tell "this Sound" from
  // "this whole amp", and the one genuinely surprising fact about a Pack - what
  // gets dragged along - was the quietest thing on the sheet.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackOverlay.h");

  RequireContains(overlay, "enum class Scope");
  RequireContains(overlay, "static constexpr int kScopeCount = 3;");
  RequireContains(overlay, "\"Everything\"");
  RequireContains(overlay, "\"Sounds\"");
  RequireContains(overlay, "\"A whole amp\"");

  // Scopes map onto the existing selection contract; no new Pack fields.
  RequireContains(overlay, "sel.everything = mScope == Scope::Everything;");
  RequireContains(overlay, "(r.isAmp ? sel.ampIds : sel.presetIds).push_back(r.id)");

  // The closure has its own band, drawn on every scope, and locked rows stay
  // locked: a requirement is not a choice.
  RequireContains(overlay, "IRECT _AlsoRect() const");
  RequireContains(overlay, "void _DrawAlso(IGraphics& g)");
  RequireContains(overlay, "ITEMS COME ALONG");
  RequireContains(overlay, "r.required = !r.picked");
  RequireDoesNotContain(overlay, "\"Also including: \"");
}

TEST_CASE("All pedal controls remain editable while their block is bypassed")
{
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutRuntime.inc.cpp");
  const std::string deck = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNightAtlasDeck.inc.cpp");

  // Pin every bypassable PRE/POST block before asserting the shared policy.
  for (const char* group : {"PITCH_TRANSPOSE_KNOBS", "PITCH_OCTAVER_KNOBS", "COMP_KNOBS", "PRE_NAM1_KNOBS",
                            "PRE_NAM2_KNOBS", "DELAY_KNOBS", "REVERB_KNOBS", "TREMOLO_KNOBS", "CHORUS_KNOBS"})
    RequireContains(deck, group);
  // What a mode uses decides, never whether the pedal is on.
  for (const char* active : {"kPrePitchActive", "kPreCompActive", "kPreNam1Active", "kPreNam2Active", "kDelayActive",
                             "kReverbActive", "kTremoloActive", "kChorusActive"})
    RequireDoesNotContain(runtime, active);

  INFO("Bypass must affect DSP only; visible controls must keep accepting mouse-wheel and pointer edits");
  CHECK(runtime.find("disableGroup(") == std::string::npos);
  CHECK(runtime.find("SetDisabled(") == std::string::npos);
}

TEST_CASE("Windows binary version resource matches config.h")
{
  const std::string rc = ReadText(RepoRoot() / "NeuralAmpModeler" / "resources" / "main.rc");
  const std::string version = PLUG_VERSION_STR;
  std::string numeric = version;
  for (char& c : numeric)
    if (c == '.')
      c = ',';
  numeric += ",0";

  RequireContains(rc, ("FILEVERSION " + numeric).c_str());
  RequireContains(rc, ("PRODUCTVERSION " + numeric).c_str());
  RequireContains(rc, ("VALUE \"FileVersion\", \"" + version + "\"").c_str());
  RequireContains(rc, ("VALUE \"ProductVersion\", \"" + version + "\"").c_str());
}

TEST_CASE("A NAM slot shows its pedal's name, and PLAY its short label")
{
  const std::string source = ReadPluginSource();
  const std::string column = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPedalColumn.h");
  RequireContains(column, "mPedal = mView->hooks.capture(mSection);");
  RequireContains(
    source, "return _VolumGetPreCaptureLabel(GetParam(slot == 0 ? kPreNam1Capture : kPreNam2Capture)->Int());");
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  RequireContains(play, "_VolumGetPreCaptureShortLabel(GetParam(kPreNam1Capture)->Int(), \"NAM 1\")");
  RequireContains(play, "_VolumGetPreCaptureShortLabel(GetParam(kPreNam2Capture)->Int(), \"NAM 2\")");
  CHECK(std::string(volum::line::Title(volum::line::Nam1)) == "NAM 1");
  CHECK(std::string(volum::line::Title(volum::line::Nam2)) == "NAM 2");
}

TEST_CASE("Long custom prepedal names are cut to the room they have on the signal line")
{
  const std::string source = ReadPluginSource();
  const std::string column = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPedalColumn.h");
  const std::string view = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLineView.h");

  // Custom prepedal short label is capped (item: long names overflowed the pill).
  RequireContains(source, "volum::custom::ShortCaptureLabel(full);");
  // In its column a name takes two lines, each cut to the button.
  RequireContains(column, "TwoLines(mPedal,");
  RequireContains(column, "DrawFitted(g, 10.f, c, lines.first.c_str(), ink.FracRectVertical(0.5f, true)");
  RequireContains(column, "DrawFitted(g, 10.f, c, lines.second.c_str(), ink.FracRectVertical(0.5f, false)");
  RequireContains(view, "g.DrawText(style, FitTextToWidth(g, style, text, r.W()).c_str(), r);");
}

TEST_CASE("PAN shows with Dual Amp only, and SUPPORT's once that lane has an amp")
{
  const std::string source = ReadPluginSource(); // _VolumApplyDualAmpFocus now in VoLumAmpMenus.inc.cpp

  RequireContains(source, "c->Hide(!dualActive);");
  RequireContains(source, "Where the SUPPORT amp sits between left and right.");
  RequireContains(source, "Where the MAIN amp sits between left and right.");

  // The SUPPORT lane's own overlays additionally need an amp to belong to. An
  // ungated PAN knob covered the empty lane's title strip - the exact 24x24 the
  // "Choose support amp" call to action is drawn in - and swallowed the clicks
  // meant to fill the lane, while dragging pan for an amp that did not exist.
  RequireContains(source, "const bool showSupportLaneControls = dualActive && _VolumHasSupportAmp();");
  const auto supportKnob = source.find("ForControlInGroup(\"SUPPORT_PAN_KNOB\"");
  REQUIRE(supportKnob != std::string::npos);
  const auto supportKnobEnd = source.find("});", supportKnob);
  REQUIRE(supportKnobEnd != std::string::npos);
  RequireContains(source.substr(supportKnob, supportKnobEnd - supportKnob), "c->Hide(!showSupportLaneControls);");
}

TEST_CASE("The name of a NAM slot's pedal opens the list, and an empty slot opens it from anywhere")
{
  // An empty slot once said "Click to change" and its first click changed nothing. It has
  // one action, so all of it is that action; a filled slot gives the list to its name only,
  // so a click on switch or settings cannot replace the pedal.
  const std::string column = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPedalColumn.h");
  const std::string part = InlineMember(column, "  Part PartAt(float x, float y) const\n");
  const auto empty = part.find("if (mEffect.empty)");
  const auto whole = part.find("return mBox.Contains(x, y) ? Part::Pedal : Part::None;");
  const auto head = part.find("if (HeadBox(mBox).Contains(x, y))");
  REQUIRE(empty != std::string::npos);
  REQUIRE(whole != std::string::npos);
  REQUIRE(head != std::string::npos);
  CHECK(empty < whole);
  CHECK(whole < head);
  RequireContains(part, "IsNam(mSection) && ModesBox(mBox).Contains(x, y) ? Part::Pedal");
  const std::string down =
    InlineMember(column, "  void OnMouseDown(float x, float y, const IMouseMod& mod) override\n");
  RequireContains(down, "if (part == Part::Pedal)\n      mView->hooks.chooseCapture(mSection,");
}

TEST_CASE("Keyboard channel navigation routes through the focused lane's stepper callback")
{
  const std::string source = ReadPluginSource(); // layout now in VoLumLayoutBuild.inc.cpp
  const std::string keyboardNav = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboardNav.h");

  // Left/Right pick the focused lane's stepper and drive StepKeyboard, which
  // fires the SAME callback a click would (so keyboard + mouse cannot diverge,
  // and both stage the new channel's .nam). Regression: the old keyboard path
  // only relabelled the stepper and never loaded the custom channel.
  RequireContains(source, "supportFocus ? kCtrlTagVoLumSupportChannelStep : kCtrlTagVoLumChannelStep;");
  RequireContains(source, "stepper->As<VoLumChannelStepControl>()->StepKeyboard(delta);");
  RequireContains(keyboardNav, "void StepKeyboard(int delta)");
  RequireContains(keyboardNav, "if (mCallback)");
  // The custom SUPPORT stepper callback must update the custom support channel
  // (the loader resolves the .nam from mVolumCustomSupportChannel, not the param).
  // Channel-first: the picked row maps to an amp-wide gain stage.
  RequireContains(source, "mVolumCustomSupportChannel = chosen;");
}

TEST_CASE("Keyboard accessibility layer keeps section and target shortcuts")
{
  const std::string source = ReadPluginSource(); // keyboard handlers now in VoLumKeyboard.inc.cpp
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboardModel.h");
  const std::string exactEntry = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumExactEntry.h");
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const std::string settings = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");

  RequireContains(source, "_HandleVoLumKeyboardFocusKey(key)");
  RequireContains(source, "key.VK == '1'");
  RequireContains(source, "key.VK == '2'");
  RequireContains(source, "key.VK == '3'");
  RequireContains(source, "key.VK == 's' || key.VK == 'S'");
  RequireContains(source, "_CycleVoLumKeyboardSpeaker(key.S ? -1 : 1)");
  RequireContains(source, "key.VK == 't' || key.VK == 'T'");
  RequireContains(source, "key.VK == 'm' || key.VK == 'M'");
  RequireContains(source, "key.VK == 'h' || key.VK == 'H'");
  RequireContains(source, "settings->As<NAMSettingsPageControl>()->HideAnimated(false);");
  RequireContains(source, "key.VK == kTabKey");
  // Standalone retains Space; plug-ins use B and leave Space for DAW transport.
  RequireContains(source, "#ifdef APP_API");
  RequireContains(source, "if (key.VK == ' ')");
  RequireContains(source, "if (key.VK == 'b' || key.VK == 'B')");
  RequireContains(source, "constexpr const char* kToggleOnOffHint = \"Space on/off\";");
  RequireContains(source, "constexpr const char* kToggleOnOffHint = \"B on/off\";");
  RequireContains(source, "return _CycleVoLumKeyboardTarget(key.VK == kVK_LEFT ? -1 : 1)");
  // POST Tab/arrow cycling must reach all four cards (Chorus/Delay/Reverb/
  // Tremolo), not just toggle Delay<->Reverb (the "can't arrow to Tremolo in
  // POST" bug). PRE has four too, so both sections use the same wrap count.
  RequireContains(source, "mVolumFocusedEffect = targets[wrap(current + direction, 4)];");
  RequireContains(source, "EVoLumEffectFocus::CHORUS: paramIdx = kChorusActive; break;");
  RequireContains(source, "Left/Right channel  |  S cab  |  Tab target");
  // S runs the cab row's own step, which fires the callback a click fires. Covered
  // properly in test_volum_cab_step.cpp; pinned here so the shortcut layer keeps
  // routing through it rather than growing a second copy of the cab logic again.
  RequireContains(source, "StepKeyboard(direction)");
  RequireContains(source, "Left/Right or Tab target");
  // The cheat-sheet's own title moved to the SYSTEM tab's card cap; the control
  // only draws the columns now.
  RequireContains(controls, "\"Keyboard shortcuts\"");
  RequireContains(settings, "class VoLumSettingsShortcutInfoControl");
  RequireContains(settings, "\"1/2/3\", \"PRE / AMP / POST\"");
  RequireContains(settings, "\"Space\", \"toggle\"");
  RequireContains(settings, "\"B\", \"toggle\"");
  RequireContains(settings, "\"S\", \"cab\"");
  RequireContains(settings, "\"Ctrl+S\", \"save Sound\"");
  RequireContains(settings, "\"T\", \"tuner\"");
  RequireContains(settings, "\"M\", \"metronome\"");
  RequireContains(settings, "\"H\", \"settings\"");
  RequireContains(settings, "\"Esc\", \"close\"");
  RequireContains(header, "constexpr std::array<int, 6> kMainAmpMonoParams");
  RequireContains(header, "constexpr std::array<int, 7> kMainAmpDualParams");
  RequireContains(header, "constexpr std::array<int, 7> kSupportAmpParams");
  RequireContains(header, "kSupportInputLevel, kSupportNoiseGateThreshold, kSupportToneBass");
  RequireDoesNotContain(header, "kSupportAmpIdx, kSupportSpeakerIdx, kSupportChannelIdx");
  RequireContains(source, "SelectAdjacentFromList(this, kMainAmpMonoParams");
  RequireContains(source, "SelectAdjacentFromList(this, kMainAmpDualParams");
  RequireContains(source, "SelectAdjacentFromList(this, kSupportAmpParams");
  RequireContains(source, "RememberedOrFirst(kDelaySyncedParams, remembered)");
  RequireContains(source, "RememberedOrFirst(kTremoloSyncedParams, remembered)");
  RequireContains(source, "volum::keyboard::RouteKey(stack, kind)");
  RequireContains(source, "SelectedKnobConsumesKind(");
  RequireContains(source, "As<VoLumTunerControl>()->Dismiss()");
  RequireContains(source, "As<VoLumMetronomeControl>()->Dismiss()");
  RequireContains(source, "SetActive(mMetronomeDSP.IsActive())");
  RequireContains(source, "DisabledPointerPolicy::kMouseOverWhenDisabled");
  RequireContains(source, "DisabledPointerPolicy::kMouseEventsWhenDisabled");
  RequireDoesNotContain(source, "SetMouseEventsWhenDisabled(true)");
  RequireContains(header, "kMainAmpPan");
  RequireContains(header, "kSupportAmpPan");
  RequireContains(header, "kDelaySyncedParams");
  RequireContains(header, "kTremoloSyncedParams");
  RequireContains(header, "kTremoloHarmonicSyncedParams");
  RequireContains(header, "enum class KeyConsumer");
  RequireContains(header, "inline KeyConsumer RouteKey(");
  RequireContains(controls, "volum::keyboard::StepForParam(GetParamIdx(), fine)");
  RequireContains(controls, "if (!mKeyboardSelected)");
  RequireContains(controls, "return Nudge(false, key.S);");
  RequireContains(controls, "PromptExactValueEntry();");
  RequireContains(source, "_UpdateVoLumKeyboardFocusHint();");
  RequireContains(source, "exact->CancelEntry();");
  RequireContains(exactEntry, "void CancelEntry()");
  RequireContains(exactEntry, "textEntry->DismissEdit();");
}

TEST_CASE("Percent value labels render natural percent text")
{
  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumStarRow.h");
  const std::string source = ReadPluginSource(); // the settings are listed in VoLumSignalLineModel.h

  RequireContains(row, "std::strcmp(suffix, \"%\") == 0");
  RequireContains(row, "const double percent = param->Value() * 100.0;");
  RequireContains(row, "str.SetFormatted(16, \"%.0f%%\", percent);");
  RequireContains(source, "\"FEEDBACK\", kDelayFeedback, \"%\"");
  RequireContains(source, "\"MIX\", kDelayMix, \"%\"");
  RequireContains(source, "\"MIX\", kReverbMix, \"%\"");
  RequireContains(source, "\"INTENSITY\", kReverbShimmer, \"%\"");
}

TEST_CASE("Long amp names never run past their star, their lane or the partner's plate")
{
  const std::string map = ReadStarMapSource();
  const std::string strip = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpStrip.h");

  RequireContains(map, "FitTextToWidth(g, title, name, room)"); // chosen star
  RequireContains(map, "FitTextToWidth(g, text, whole.c_str(), width)"); // every other star
  const std::string buttons = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAtlasButtons.h");
  RequireContains(buttons, "FitTextToWidth(g, text, name, ink.W())"); // chip of an amp out of sight
  RequireContains(buttons, "FitTextToWidth(g, name, previous, rest.W())"); // A/B
  RequireContains(strip, "FitTextToWidth(g, style, mAmp.name.c_str(), r.W())"); // the amp strip
}

TEST_CASE("Amp settings restore refreshes support channel list")
{
  // _VolumRestoreFromSettings now lives in VoLumSettings.inc.cpp (still part of
  // the NeuralAmpModeler.cpp translation unit).
  const std::string source = ReadPluginSource();
  const auto restorePos = source.find("void NeuralAmpModeler::_VolumRestoreFromSettings(int ampIdx)");
  REQUIRE(restorePos != std::string::npos);
  const auto refreshPos = source.find("_VolumRefreshSupportChannels();", restorePos);

  REQUIRE(refreshPos != std::string::npos);
  CHECK(refreshPos > source.find("setParam(kSupportAmpPan, s.supportAmpPan);", restorePos));
  CHECK(refreshPos < source.find("mVolumSupportNeedsLoad.store(true);", restorePos));
}

TEST_CASE("Global VoLum settings writes are standalone-only")
{
  std::string source = ReadPluginSource();
  source += "\n";
  source += ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackActions.inc.cpp");
  const std::string needle = "_VolumSaveSettingsToFile(volum::k";
  size_t count = 0;
  size_t pos = source.find(needle);
  while (pos != std::string::npos)
  {
    const auto appGuardIfdef = source.rfind("#ifdef APP_API", pos);
    const auto appGuardDefined = source.rfind("#if defined(APP_API)", pos);
    size_t appGuard = std::string::npos;
    if (appGuardIfdef == std::string::npos)
      appGuard = appGuardDefined;
    else if (appGuardDefined == std::string::npos)
      appGuard = appGuardIfdef;
    else
      appGuard = std::max(appGuardIfdef, appGuardDefined);
    const auto previousEndif = source.rfind("#endif", pos);
    const auto nextEndif = source.find("#endif", pos);

    INFO("write call at offset " << pos);
    REQUIRE(appGuard != std::string::npos);
    REQUIRE(appGuard > previousEndif);
    REQUIRE(nextEndif != std::string::npos);

    ++count;
    pos = source.find(needle, pos + needle.size());
  }

  // Selection/arrow-key paths defer the write via mVolumSettingsDirty (OnIdle
  // asks WriteDebounce before flushing). Synchronous writers: OnIdle's timed
  // flush, the two teardown paths, and Pack export's pending-settings flush.
  CHECK(count == 4);
}

TEST_CASE("Pack export flushes pending settings before reading disk")
{
  const std::string pack = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackActions.inc.cpp");
  const auto exportPos = pack.find("NeuralAmpModeler::_VolumExportPack");
  REQUIRE(exportPos != std::string::npos);
  const auto savePos = pack.find("_VolumSaveSettingsToFile(volum::kMachineSettingsFinalLockMs);", exportPos);
  REQUIRE(savePos != std::string::npos);
  const auto readPos = pack.find("ReadWholeFile", savePos);
  REQUIRE(readPos != std::string::npos);
  RequireContains(pack, "_VolumSaveCurrentToSettings()");
}

TEST_CASE("OnIdle coalesces the deferred settings write")
{
  const std::string source = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  // Selections defer the two-file disk write by setting mVolumSettingsDirty;
  // OnIdle must ask WriteDebounce (500 ms quiet / 2 s max) before writing so a
  // knob drag does not rewrite volum-settings.json on every idle tick.
  const auto idlePos = source.find("void NeuralAmpModeler::OnIdle()");
  REQUIRE(idlePos != std::string::npos);
  const auto dirtyPos = source.find("mVolumSettingsDirty", idlePos);
  REQUIRE(dirtyPos != std::string::npos);
  const auto shouldWritePos = source.find("shouldWrite", dirtyPos);
  REQUIRE(shouldWritePos != std::string::npos);
  const auto writePos = source.find("_VolumSaveSettingsToFile(volum::kMachineSettingsIdleLockMs)", shouldWritePos);
  REQUIRE(writePos != std::string::npos);
  CHECK(writePos - dirtyPos < 800);
  RequireContains(source, "VoLumWriteDebounce.h");
  RequireContains(source, "WriteDebounce");
}

TEST_CASE("OnUIClose flushes pending calibration defaults")
{
  const std::string source = ReadPluginSource();
  const auto onUIClose = source.find("void NeuralAmpModeler::OnUIClose()");
  REQUIRE(onUIClose != std::string::npos);
  const auto closeEnd = source.find("\n}\n", onUIClose);
  REQUIRE(closeEnd != std::string::npos);
  const auto body = source.substr(onUIClose, closeEnd - onUIClose);
  // Before debouncing, close saved volum-settings.json but left calibration
  // defaults pending until the next OnIdle — which never runs after close.
  CHECK(body.find("_VolumSaveCalibrationDefaults(volum::kMachineSettingsFinalLockMs)") != std::string::npos);
  CHECK(body.find("mVolumCalibrationDefaultsDirty") != std::string::npos);
}

TEST_CASE("Only direct calibration UI edits update machine-global defaults")
{
  const std::string source = ReadPluginSource();
  RequireContains(source, "source == EParamSource::kUI");
  RequireContains(source, "paramIdx == kCalibrateInput || paramIdx == kInputCalibrationLevel");
  RequireContains(source, "mVolumCalibrationDefaultsDirty = true;");
  RequireContains(source, "if (mVolumCalibrationDefaultsDirty)");
  RequireContains(source, "_VolumSaveCalibrationDefaults(volum::kMachineSettingsIdleLockMs);");
  // DAW/project restore sets the EParams directly and must not call the writer.
  const auto loadPos = source.find("void NeuralAmpModeler::_VolumLoadSettingsFromFile()");
  REQUIRE(loadPos != std::string::npos);
  const auto loadEnd = source.find("\n}", loadPos);
  REQUIRE(loadEnd != std::string::npos);
  CHECK(source.substr(loadPos, loadEnd - loadPos).find("_VolumSaveCalibrationDefaults") == std::string::npos);
}

TEST_CASE("Per-amp POST restore is guarded from mode snapshot re-entry")
{
  const std::string source = ReadPluginSource();
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");

  RequireContains(header, "bool mVolumPostRestoreInProgress = false;");
  RequireContains(source, "postGuard(mVolumPostRestoreInProgress);");
  RequireContains(source, "if (!s.postValid)");
  RequireContains(source, "const volum::VoLumAmpSettings defaults;");
  RequireContains(source, "mVolumPendingModeChanges.Discard(");
  RequireContains(source, "mVolumInitComplete && !mVolumPostRestoreInProgress");
  RequireContains(source, "const int restoredDelayMode = std::clamp(s.postDelayMode");
  RequireContains(source, "const int restoredReverbMode = std::clamp(s.postReverbMode");
  RequireContains(source, "_VolumRestoreDelayModeSnapshot(restoredDelayMode);");
  RequireContains(source, "_VolumRestoreReverbModeSnapshot(restoredReverbMode);");
  RequireContains(source, "_UpdateVoLumLayout(pGfx);");

  // No lane's cab selection is pushed from a restore path any more. mVolumSpeakerIdx
  // is a raw persisted index there: for a custom lane the resolver still has to snap
  // it to a slot the channel carries, and when SUPPORT is focused it belongs to the
  // other lane - the row is shared. The pin that was meant to prevent this matched on
  // the receiver name `spkRow->` and so missed the `spkCtrl->` spelling in
  // _VolumApplyAmpSettings; matched on the call instead, it catches either.
  RequireDoesNotContain(source, "SetSelected(mVolumSpeakerIdx);");
}

TEST_CASE("F-08 audio-thread mode request defers the snapshot transaction")
{
  ModeSnapshotHarness h;
  h.AudioThreadChange(1);

  CHECK(h.trackedMode == 0);
  CHECK(h.liveKnob == 13);
  CHECK(h.slots[0] == 10);
  CHECK(h.slots[1] == 20);

  h.ApplyPendingOnMainThread();
  CHECK(h.trackedMode == 1);
  CHECK(h.liveKnob == 20);
  CHECK(h.slots[0] == 13);
  CHECK(h.slots[1] == 20);
}

TEST_CASE("F-08 idle applies a pending mode before saving live settings")
{
  ModeSnapshotHarness h;
  h.AudioThreadChange(1);
  h.IdleTick();

  CHECK(h.trackedMode == 1);
  CHECK(h.slots[0] == 13);
  CHECK(h.slots[1] == 20);
  CHECK(h.liveKnob == 20);
}

TEST_CASE("F-08 serialize applies a pending mode before saving live settings")
{
  ModeSnapshotHarness h;
  h.AudioThreadChange(1);
  h.Serialize();

  CHECK(h.trackedMode == 1);
  CHECK(h.slots[0] == 13);
  CHECK(h.slots[1] == 20);
  CHECK(h.liveKnob == 20);
}

TEST_CASE("F-08 UI click and host echo apply one snapshot transaction")
{
  ModeSnapshotHarness h;
  h.AudioThreadChange(1); // UI-side request
  h.ApplyPendingOnMainThread();
  h.AudioThreadChange(1); // echoed by the host on the processor thread
  h.ApplyPendingOnMainThread();

  CHECK(h.trackedMode == 1);
  CHECK(h.liveKnob == 20);
  CHECK(h.slots[0] == 13);
  CHECK(h.slots[1] == 20);
  CHECK(h.saveCalls == 1);
  CHECK(h.restoreCalls == 1);
}

TEST_CASE("F-08 pending mode targets keep independent request bits")
{
  volum::PendingModeSnapshotChanges pending;
  pending.Request(volum::ModeSnapshotTarget::Delay);
  pending.Request(volum::ModeSnapshotTarget::Chorus);
  const unsigned mask = pending.Take();

  CHECK((mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Delay)) != 0);
  CHECK((mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Chorus)) != 0);
  CHECK((mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::PrePitch)) == 0);
  CHECK(pending.Take() == 0);
}

TEST_CASE("F-08 Oktaverb knob automation before idle saves the remembered sub-mode")
{
  OktaverbSnapshotHarness h;
  h.AudioThreadSubModeChange(1);
  h.AudioThreadReverbKnobChange(14);

  CHECK(h.rememberedSubMode == 0);
  CHECK(h.slots[0] == 14);
  CHECK(h.slots[1] == 20);

  CHECK(h.ApplyPendingOnMainThread() == volum::PendingModeResult::Applied);
  CHECK(h.rememberedSubMode == 1);
  CHECK(h.slots[0] == 14);
  CHECK(h.slots[1] == 20);
  CHECK(h.liveKnob == 20);
}

TEST_CASE("F-08 simultaneous Reverb and Oktaverb changes keep parameter and knobs aligned")
{
  OktaverbSnapshotHarness h;
  h.AudioThreadReverbAndSubModeChange(1);

  CHECK(h.ApplyPendingOnMainThread() == volum::PendingModeResult::Applied);
  CHECK(h.currentSubMode == 1);
  CHECK(h.rememberedSubMode == 1);
  CHECK(h.liveKnob == 20);
  CHECK(h.slots[0] == 10);
  CHECK(h.slots[1] == 20);
}

TEST_CASE("F-08 stale Oktaverb request is dropped outside Oktaverb")
{
  OktaverbSnapshotHarness h;
  h.oktaverbSelected = false;
  h.AudioThreadSubModeChange(1);

  CHECK(h.ApplyPendingOnMainThread() == volum::PendingModeResult::Dropped);
  CHECK(h.rememberedSubMode == 0);
  CHECK(h.pending.Take() == 0);

  // A later restore selects Oktaverb and restores its remembered S sub-mode.
  h.oktaverbSelected = true;
  h.currentSubMode = h.rememberedSubMode;
  h.liveKnob = h.slots[h.rememberedSubMode];
  CHECK(h.ApplyPendingOnMainThread() == volum::PendingModeResult::NoRequest);
  CHECK(h.currentSubMode == 0);
  CHECK(h.liveKnob == 10);
}

TEST_CASE("F-08 idle and serialization consume pending mode changes before saving")
{
  const std::string source = ReadPluginSource();
  const std::string settings = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsLocks.inc.cpp");
  const std::string idle = MemberFnUntilNext(source, "void NeuralAmpModeler::OnIdle()");
  const std::string serialize =
    MemberFnUntilNext(source, "bool NeuralAmpModeler::SerializeState(IByteChunk& chunk) const");
  const std::string apply = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyPendingModeChanges()");

  const auto idleApply = idle.find("_VolumApplyPendingModeChanges();");
  const auto idleSave = idle.find("_VolumSaveCurrentToSettings();");
  REQUIRE(idleApply != std::string::npos);
  REQUIRE(idleSave != std::string::npos);
  CHECK(idleApply < idleSave);

  const auto serializeApply = serialize.find("_VolumApplyPendingModeChanges();");
  const auto serializeSave = serialize.find("_VolumSaveCurrentToSettings();");
  REQUIRE(serializeApply != std::string::npos);
  REQUIRE(serializeSave != std::string::npos);
  CHECK(serializeApply < serializeSave);

  RequireContains(apply, "volum::ApplyPendingModeSnapshotChangeKeepingHostKnobs(");
  RequireContains(apply, "volum::ApplyPendingNestedModeSnapshotChange(");
  RequireContains(apply, "volum::OktaverbPendingModeAction(");
  RequireContains(settings, "volum::SaveTrackedModeSnapshot(");
  RequireContains(settings, "s.subMode = GetParam(kReverbSubMode)->Int();");
}

namespace
{
// Two Delay knobs and three modes, driven through the same marks / transaction helper
// the plugin uses. HostKnob* is the audio-thread side, Apply the main-thread side.
struct HostKnobHarness
{
  static constexpr int kKnobParam[2] = {kDelayTime, kDelayFeedback};
  volum::PendingModeSnapshotChanges pending;
  volum::HostKnobMarks marks;
  int currentMode = 0;
  int tracked = 0;
  double live[2]{0.3, 0.4};
  double slots[3][2]{{0.3, 0.4}, {0.8, 0.9}, {0.6, 0.7}};

  static std::uint32_t Bit(int i) { return volum::HostKnobBit(kKnobParam[i]); }

  void HostSetMode(int mode)
  {
    currentMode = mode;
    pending.Request(volum::ModeSnapshotTarget::Delay);
  }

  void HostSetKnob(int i, double value)
  {
    live[i] = value;
    marks.Mark(kKnobParam[i]);
  }

  // OnParamChangeUI -> _VolumApplyPendingModeChanges: what OnIdle, SerializeState and
  // OnParamReset(kReset) all run. duringTransaction models the audio thread: it runs
  // after the window was taken and before the recall.
  template <typename DuringTransaction>
  volum::PendingModeResult Apply(DuringTransaction&& duringTransaction)
  {
    const unsigned mask = pending.Take();
    const std::uint32_t host = marks.Take();
    const std::uint32_t kept = host & (Bit(0) | Bit(1));
    duringTransaction();
    const auto result = volum::ApplyPendingModeSnapshotChangeKeepingHostKnobs(
      (mask & volum::ModeSnapshotBit(volum::ModeSnapshotTarget::Delay)) != 0, currentMode, 3,
      volum::PendingModeAction::Apply, tracked, kept,
      [this](int mode, std::uint32_t keep) {
        for (int i = 0; i < 2; ++i)
          if ((keep & Bit(i)) == 0)
            slots[mode][i] = live[i];
      },
      [this](int mode, std::uint32_t keep) {
        for (int i = 0; i < 2; ++i)
          if ((keep & Bit(i)) == 0 && !marks.IsMarked(kKnobParam[i]))
            live[i] = slots[mode][i];
      },
      [this](int mode) {
        for (int i = 0; i < 2; ++i)
          slots[mode][i] = live[i];
      });
    marks.EndTransaction(0, pending.Peek());
    return result;
  }

  volum::PendingModeResult Apply()
  {
    return Apply([] {});
  }
  void Reset() { Apply(); }

  void Idle()
  {
    Apply();
    for (int i = 0; i < 2; ++i)
      slots[tracked][i] = live[i];
  }
};
} // namespace

TEST_CASE("F-08 AU Initialize: a knob the host set with its mode keeps the host value")
{
  // auval sets every parameter on the uninitialized AU and reads each back after
  // AudioUnitInitialize (OnParamReset(kReset) -> _VolumApplyPendingModeChanges).
  // Delay writes knobs before the mode in parameter order; Pitch/Tremolo/Chorus after.
  for (const bool knobFirst : {true, false})
  {
    INFO("knobFirst " << knobFirst);
    HostKnobHarness h;
    if (knobFirst)
    {
      h.HostSetKnob(0, 0.55);
      h.HostSetMode(1);
    }
    else
    {
      h.HostSetMode(1);
      h.HostSetKnob(0, 0.55);
    }
    h.Reset();

    CHECK(h.live[0] == 0.55); // host-set: kept (df5c7aff kept both, F-08 wants only these)
    CHECK(h.live[1] == 0.9); // not written by the host: the new mode's own knob
    CHECK(h.slots[1][0] == 0.55);
    CHECK(h.slots[1][1] == 0.9);
    CHECK(h.slots[0][0] == 0.3); // the old mode's snapshot never takes the host's value
    CHECK(h.slots[0][1] == 0.4);
    CHECK(h.tracked == 1);

    h.Reset(); // a repeated Initialize changes nothing
    CHECK(h.live[0] == 0.55);
    CHECK(h.live[1] == 0.9);
    CHECK(h.slots[1][0] == 0.55);
    CHECK(h.slots[0][0] == 0.3);
  }
}

TEST_CASE("F-08 repeated reset after a mode change never saves the old knobs as the new mode")
{
  HostKnobHarness h;
  h.HostSetMode(1); // no knob writes

  h.Reset();
  CHECK(h.live[0] == 0.8);
  CHECK(h.live[1] == 0.9);
  CHECK(h.slots[0][0] == 0.3);
  CHECK(h.slots[0][1] == 0.4);
  CHECK(h.slots[1][0] == 0.8);
  CHECK(h.slots[1][1] == 0.9);

  h.Reset();
  h.Reset();
  CHECK(h.live[0] == 0.8);
  CHECK(h.live[1] == 0.9);
  CHECK(h.slots[0][0] == 0.3);
  CHECK(h.slots[0][1] == 0.4);
  CHECK(h.slots[1][0] == 0.8);
  CHECK(h.slots[1][1] == 0.9);

  // Control, df5c7aff's rule: every reset adopted the live knobs as the pending mode's
  // snapshot. A reset before the first transaction saved the OLD knobs as the NEW mode.
  HostKnobHarness old;
  old.HostSetMode(1);
  for (int i = 0; i < 2; ++i)
    old.slots[1][i] = old.live[i];
  CHECK(old.slots[1][0] == 0.3);
  CHECK(old.slots[1][0] != h.slots[1][0]);
}

TEST_CASE("F-08 idle mode change is unchanged and a stale knob write does not carry over")
{
  HostKnobHarness h;
  h.HostSetMode(1);
  h.Idle();
  CHECK(h.tracked == 1);
  CHECK(h.live[0] == 0.8);
  CHECK(h.slots[0][0] == 0.3);
  CHECK(h.slots[0][1] == 0.4);
  CHECK(h.slots[1][0] == 0.8);

  // Automation of a knob of the current mode, no mode change in its window.
  h.HostSetKnob(0, 0.7);
  h.Idle();
  CHECK(h.slots[1][0] == 0.7);

  // A later mode change recalls the new mode's own knob: the 0.7 write is not "host-set".
  h.HostSetMode(2);
  h.Idle();
  CHECK(h.tracked == 2);
  CHECK(h.live[0] == 0.6);
  CHECK(h.live[1] == 0.7);
  CHECK(h.slots[1][0] == 0.7);
  CHECK(h.slots[1][1] == 0.9);
}

TEST_CASE("F-08 a knob the host writes during the transaction keeps its value and does not carry over")
{
  HostKnobHarness h;
  h.HostSetMode(1);
  // The audio thread writes knob 1 after the window was taken, before the recall.
  h.Apply([&h] { h.HostSetKnob(1, 0.66); });
  CHECK(h.live[0] == 0.8); // recalled
  CHECK(h.live[1] == 0.66); // the host's late write is not overwritten by the recall
  CHECK(h.tracked == 1);

  // The late mark must not make knob 1 "host-set" in a later, unrelated mode change.
  h.HostSetMode(2);
  h.Idle();
  CHECK(h.tracked == 2);
  CHECK(h.live[0] == 0.6);
  CHECK(h.live[1] == 0.7); // the new mode's own knob
  CHECK(h.slots[1][1] == 0.66); // saved to the mode it was written under
}

TEST_CASE("F-08 a late knob write for a mode change that is still pending reaches its transaction")
{
  HostKnobHarness h;
  h.HostSetMode(1);
  h.Apply([&h] {
    h.HostSetMode(2); // queued during the transaction
    h.HostSetKnob(0, 0.44);
  });
  h.Idle();
  CHECK(h.tracked == 2);
  CHECK(h.live[0] == 0.44); // belongs to the pending change to mode 2
  CHECK(h.live[1] == 0.7);
  CHECK(h.slots[2][0] == 0.44);
}
TEST_CASE("F-08 a waiting transaction hands its host-knob window back")
{
  volum::HostKnobMarks marks;
  marks.Mark(kDelayTime);
  marks.Mark(kReverbMix);
  const auto taken = marks.Take();
  CHECK(taken == (volum::HostKnobBit(kDelayTime) | volum::HostKnobBit(kReverbMix)));
  CHECK(marks.Take() == 0);
  marks.Return(taken);
  CHECK(marks.Take() == taken);
  marks.Mark(kDelayMode); // modes are not knobs
  CHECK(marks.Take() == 0);
}

TEST_CASE("F-08 every mode knob has one host-knob id and Reverb/Oktaverb share theirs")
{
  for (int id = 0; id < volum::kHostKnobCount; ++id)
  {
    INFO("id " << id);
    CHECK(volum::HostKnobId(volum::kHostKnobParams[id]) == id);
  }
  CHECK(volum::HostKnobId(kDelayMode) == -1);
  CHECK(volum::HostKnobId(kReverbSubMode) == -1);
  CHECK(volum::HostKnobBit(kInputLevel) == 0);
}

static std::string FunctionBody(const std::string& src, const std::string& signature)
{
  const auto start = src.find(signature);
  REQUIRE(start != std::string::npos);
  const auto end = src.find("\n}", start);
  REQUIRE(end != std::string::npos);
  return src.substr(start, end - start);
}

TEST_CASE("F-08 OnParamReset has no adopt path; the one transaction keeps host-written knobs")
{
  const std::string source = ReadPluginSource();
  const std::string settings = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsLocks.inc.cpp");
  RequireDoesNotContain(source, "_VolumAdoptPendingModeChanges");
  RequireDoesNotContain(source, "AdoptPendingModeSnapshotChange");
  RequireDoesNotContain(source, "NeuralAmpModeler::OnParamReset(");

  const std::string onParam = MemberFnUntilNext(
    source, "void NeuralAmpModeler::OnParamChange(int paramIdx, EParamSource source, int sampleOffset)");
  RequireContains(onParam, "source == EParamSource::kHost");
  RequireContains(onParam, "mVolumHostKnobMarks.Mark(paramIdx);");

  const std::string apply = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyPendingModeChanges()");
  RequireContains(apply, "mVolumHostKnobMarks.Take()");
  RequireContains(apply, "volum::ApplyPendingModeSnapshotChangeKeepingHostKnobs(");
  RequireContains(apply, "mVolumHostKnobMarks.EndTransaction(retryKnobs, mVolumPendingModeChanges.Peek());");
  RequireContains(apply, "if (mVolumModeTransactionActive)");
  const std::string mayWrite = FunctionBody(settings, "bool NeuralAmpModeler::_VolumRecallMayWrite(");
  RequireContains(mayWrite, "mVolumHostKnobMarks.IsMarked(paramIdx)");

  // Every restore holds the kept knobs across SetDefault and skips them; every save
  // leaves them out of the outgoing snapshot.
  for (const char* fn :
       {"_VolumRestorePrePitchModeSnapshot", "_VolumRestoreDelayModeSnapshot", "_VolumRestoreReverbModeSnapshot",
        "_VolumRestoreOktaverbSubModeSnapshot", "_VolumRestoreTremoloModeSnapshot", "_VolumRestoreChorusModeSnapshot"})
  {
    INFO(fn);
    const std::string body = FunctionBody(settings, std::string("void NeuralAmpModeler::") + fn + "(int");
    RequireDoesNotContain(body, "->SetDefault(");
    RequireContains(body, "_VolumSetDefaultKeepValue(");
    RequireContains(body, "if (!_VolumRecallMayWrite(idx))");
  }
  for (const char* fn :
       {"_VolumSavePrePitchModeSnapshot", "_VolumSaveDelayModeSnapshot", "_VolumSaveReverbModeSnapshot",
        "_VolumSaveOktaverbSubModeSnapshot", "_VolumSaveTremoloModeSnapshot", "_VolumSaveChorusModeSnapshot"})
  {
    INFO(fn);
    const std::string body = FunctionBody(settings, std::string("void NeuralAmpModeler::") + fn + "(int");
    RequireContains(body, "if (!_VolumKnobKept(");
  }
}
TEST_CASE("A new instance's Pitch and Chorus EParams start on the shipped scene defaults")
{
  // A fresh plugin instance runs on its EParam defaults until a scene is
  // applied, so they must name the same constants VoLumAmpSettings{} uses
  // (pinned to Octaver, SEMI -2 and ENSEMBLE in test_volum_factory_presets.cpp).
  const std::string source = ReadPluginSource();

  RequireContains(source, "InitEnum(\"PrePitchMode\", volum::kVoLumPitchModeDefault, {\"Transpose\", \"Octaver\"});");
  RequireContains(source, "->InitDouble(\"PrePitchSemitones\", volum::kVoLumPitchSemitonesDefault, -12.0, 7.0");
  RequireContains(
    source, "const auto& chorusDefaults = volum::kVoLumChorusModeDefaults[volum::kVoLumChorusModeDefault];");
  RequireContains(source, "->InitEnum(\"ChorusMode\", volum::kVoLumChorusModeDefault,");
  RequireContains(source, "InitDouble(\"ChorusRate\", chorusDefaults.rate,");
  RequireContains(source, "InitDouble(\"ChorusDepth\", chorusDefaults.depth,");
  RequireContains(source, "InitDouble(\"ChorusTone\", chorusDefaults.tone,");
  RequireContains(source, "InitDouble(\"ChorusWidth\", chorusDefaults.width,");
  RequireContains(source, "InitDouble(\"ChorusMix\", chorusDefaults.mix,");
}

TEST_CASE("Tremolo depth floor + Delay/Tremolo tempo sync are wired into the audio path")
{
  // The audible-depth-floor mapping and the tempo-sync time/rate derivations are
  // unit-tested as pure helpers; pin that the process block actually routes the
  // live params through them (and clamps the synced delay time) so the wiring
  // cannot silently regress to the raw knob value.
  const std::string source = ReadPluginSource();

  RequireContains(source, "volum::VoLumTremoloDepthKnobToInternal(GetParam(kTremoloDepth)->Value())");
  RequireContains(
    source, "std::clamp(volum::VoLumTremoloSyncMs(postBpm, GetParam(kDelayDivision)->Int()), 10.0, 2000.0)");
  RequireContains(source, "volum::VoLumTremoloSyncRateHz(postBpm, GetParam(kTremoloDivision)->Int())");
}

TEST_CASE("Chorus runs first in the POST chain and is wired to its own params")
{
  // Bus order is Chorus -> Delay -> Reverb -> Tremolo. Pin the ordering by source
  // position: if Chorus ever drifts behind Delay the repeats start smearing the
  // modulation, which is audible but easy to miss in a diff.
  const std::string post = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumProcessBlock.inc.cpp");
  const std::string plan = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumProcessingPlan.h");

  const auto chorus = post.find("mChorus.Process(postPointers");
  const auto delay = post.find("if (processingPlan.runDelay)");
  const auto reverb = post.find("if (processingPlan.runReverb)");
  REQUIRE(chorus != std::string::npos);
  REQUIRE(delay != std::string::npos);
  REQUIRE(reverb != std::string::npos);
  CHECK(chorus < delay);
  CHECK(delay < reverb);

  RequireContains(post, "GetParam(kChorusMode)->Int()");
  // Bypass edge and missing-model scrub must clear the line like Delay/Reverb do.
  RequireContains(post, "mChorus.Reset();");
  RequireContains(plan, "plan.runChorus = (haveMainModel || plan.runSupportModel) && chorusActive;");
}

TEST_CASE("Delay/Tremolo Sync toggles swap the free-running setting for a note length")
{
  // Engaging Sync shows NOTE in the row of TIME or RATE, so both toggles must trigger a
  // layout refresh, and exactly one of the two may be there.
  const std::string source = ReadPluginSource();

  RequireContains(source, "case kDelaySync:");
  RequireContains(source, "_HideControlGroup(pGfx, \"DELAY_TIME\", delaySync);");
  RequireContains(source, "_HideControlGroup(pGfx, \"DELAY_DIV\", !delaySync);");
  RequireContains(source, "_HideControlGroup(pGfx, \"TREMOLO_RATE\", tremSync);");
  RequireContains(source, "_HideControlGroup(pGfx, \"TREMOLO_DIV\", !tremSync);");
}

TEST_CASE("PRE pedal capture menu toggles closed on second click of same pedal")
{
  const std::string source = ReadPluginSource(); // _VolumShowPreCaptureMenu now in VoLumSceneRig.inc.cpp
  // VoLumPreCaptureMenuControl moved to its own header on the 1.0 hygiene
  // split.
  const std::string menus = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumTriptychMenus.h");

  RequireContains(menus, "int GetSlot() const { return mSlot; }");
  RequireContains(source, "if (!rawCtrl->IsHidden() && menu && menu->GetSlot() == slot)");
  RequireContains(source, "_VolumHidePreCaptureMenu();");
}

TEST_CASE("PRE pedal capture menu closes from main-area outside click")
{
  const std::string build = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto clear = build.find("new VoLumKnobSelectionClearControl(");
  REQUIRE(clear != std::string::npos);
  const std::string onClear = build.substr(clear, build.find("}));", clear) - clear);
  RequireContains(onClear, "_ClearVoLumKnobSelection();");
  RequireContains(onClear, "for (int tag : kVoLumDropdownTags)");
}

TEST_CASE("VoLum layer caches use the !g.CheckLayer idiom (re-render only when invalid)")
{
  // iPlug2 CheckLayer returns true when the layer is still valid (cache hit)
  // and false when it must be re-rendered. The standard idiom across the
  // iPlug2 codebase is `if (!g.CheckLayer(layer)) { ... rebuild ... }`.
  //
  // The inverted condition `if (... || g.CheckLayer(layer) || ...)` rebuilds
  // the layer every frame the cache is valid - the opposite of what was
  // intended. That bug caused dropped hover frames under CPU pressure and
  // broke the AMP/POST hover lift when COMP was focused (because COMP's own
  // pedal-card art layer was thrashing on the same pattern). This test
  // pins the correct idiom in place so future cleanup does not flip it back.
  const std::string map = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAtlasArt.h");
  const std::string band = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLineView.h");
  const std::string coreControls = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCoreControls.h");

  RequireContains(map, "if (!g.CheckLayer(layer))");
  RequireContains(band, "if (!g.CheckLayer(mLayer))");
  RequireDoesNotContain(map, "|| g.CheckLayer(");
  RequireDoesNotContain(band, "|| g.CheckLayer(");
  RequireDoesNotContain(coreControls, "|| g.CheckLayer(");
}

TEST_CASE("Every way of moving a star changes its one setting, and up or down does nothing")
{
  // Regression: a dot of the Round 3 line carried two settings on two axes, so a pull that was
  // not quite straight changed both. A row is one parameter, and its drag never reads dY.
  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumStarRow.h");
  RequireContains(row, "class VoLumStarRowControl : public NAMKnobControl"); // wheel, keys, exact entry, reset
  for (const char* cls : {"class VoLumStarRowControl :", "class VoLumNoteStarControl :"})
  {
    const auto at = row.find(cls);
    REQUIRE(at != std::string::npos);
    const std::string drag = InlineMember(
      row.substr(at), "  void OnMouseDrag(float x, float y, float dX, float dY, const IMouseMod& mod) override\n");
    RequireContains(drag, "DragValue(");
    RequireContains(drag, "dX, ");
    RequireContains(drag, "(void)dY;");
    CHECK(drag.find("dY", drag.find("(void)dY;") + 9) == std::string::npos);
  }
  // Two parameters in one control would need a second GetParamIdx.
  CHECK(row.find("GetParamIdx(1)") == std::string::npos);
  CHECK(row.find("SetNVals(") == std::string::npos);
}

TEST_CASE("The hand places a star at once, everything else lets it glide")
{
  // A star that glides after the pointer feels like rubber; one that jumps on a preset hides
  // what the preset changed. Both end in SetValueFromUserInput or do not pass it at all.
  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumStarRow.h");
  const std::string byHand = InlineMember(row, "  void SetValueFromUserInput(double value, int valIdx = 0) override\n");
  RequireContains(byHand, "mView->Place(GetParamIdx());");
  RequireContains(byHand, "HandValue(GetParamIdx(), "); // whole semitones
  const std::string view = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLineView.h");
  RequireContains(InlineMember(view, "  float Shown(int param)\n"), "glide.Aim(hooks.value(param), now);");
  // The picture above asks the same glide, so star and picture arrive together.
  RequireContains(InlineMember(view, "  EffectState Effect(Section section)\n"), "= Shown(table[i].param);");
}

TEST_CASE("A setting that is hidden or covered by PLAY has nothing to paint at rest")
{
  // The rows pull their state once per tick. A hidden one that found a change would ask for a
  // repaint it can never get, every tick, and the view would paint for ever.
  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumStarRow.h");
  const std::string deck = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumDeckButtons.h");
  const std::string onScreen = "if (!IsHidden() && !mView->Covered())\n";
  for (const char* cls : {"class VoLumStarRowControl :", "class VoLumNoteStarControl :"})
  {
    const auto at = row.find(cls);
    REQUIRE(at != std::string::npos);
    RequireContains(InlineMember(row.substr(at), "  bool IsDirty() override\n"), (onScreen + "      Poll();").c_str());
  }
  RequireContains(InlineMember(deck, "  bool IsDirty() override\n"), onScreen.c_str());
  for (const char* file : {"VoLumPedalColumn.h", "VoLumAmpStrip.h"})
    RequireContains(InlineMember(ReadText(RepoRoot() / "NeuralAmpModeler" / file), "  bool IsDirty() override\n"),
                    "if (!mView->Covered())\n      Poll();");
  // And a change is what was painted against what would be, not a timer.
  RequireContains(row, "if (shown == mShown && lit == mLit)\n      return;");
}

TEST_CASE("Every mode is a word on screen and one click, never a list to open")
{
  const std::string deck = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumDeckButtons.h");
  const auto at = deck.find("class VoLumWordPickerControl :");
  REQUIRE(at != std::string::npos);
  const std::string picker = deck.substr(at, deck.find("\n};", at) - at);
  // All words are drawn at rest; hovering only lights them.
  const std::string draw = InlineMember(picker, "  void Draw(IGraphics& g) override\n");
  RequireContains(draw, "for (int i = 0; i < static_cast<int>(mCells.size()); ++i)");
  RequireContains(draw, "mWords[static_cast<std::size_t>(i)], r.GetVShifted(1.f));");
  RequireContains(InlineMember(picker, "  void OnMouseDown(float x, float y, const IMouseMod& mod) override\n"),
                  "SetValueFromUserInput(static_cast<double>(ValueOf(word)) / static_cast<double>(Last()));");
  RequireDoesNotContain(ReadPluginSource(), "kCtrlTagVoLumModeMenu");

  // The pedal in a NAM slot does open a list, and looks like it: an edge and a caret at rest.
  const std::string column = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPedalColumn.h");
  const std::string name = InlineMember(column, "  void DrawPedalName(IGraphics& g) const\n");
  RequireContains(name, "g.DrawRoundRect(c.WithOpacity(hot ? 0.95f : 0.45f), r, 3.f);");
  RequireContains(name, "g.DrawLine(c, ax - 3.f, r.MH() - 1.5f, ax, r.MH() + 1.5f");
}

TEST_CASE("No pedal and no amp setting is ever put away because another one has the focus")
{
  // Up to Round 3 the lower half showed one block at a time and folded the amp to an icon.
  // What is hidden now follows from the mode, SYNC, an empty slot and the lane, never from
  // what was clicked last.
  const std::string source = ReadPluginSource();
  const std::string layout = MemberFnUntilNext(source, "void NeuralAmpModeler::_UpdateVoLumLayout(");
  RequireDoesNotContain(layout, "mVolumFocusedEffect");
  RequireDoesNotContain(layout, "mVolumExpandedSection");
  RequireDoesNotContain(
    MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyDualAmpFocus("), "mVolumExpandedSection");
}

TEST_CASE("Menus over BUILD leave the settings in sight and name the empty pedal slot")
{
  const std::string source = ReadPluginSource();
  RequireContains(source, "return \"(none) - Empty slot\";");
  RequireDoesNotContain(source, "\"Click to change\"");
  const auto pedal = source.find("void NeuralAmpModeler::_VolumShowPreCaptureMenu(");
  REQUIRE(pedal != std::string::npos);
  RequireContains(source.substr(pedal, 5000), "const float lowest = anchorRect.T - 4.f;");
  const auto support = source.find("void NeuralAmpModeler::_VolumShowSupportAmpMenu(");
  REQUIRE(support != std::string::npos);
  const std::string body = source.substr(support, 4500);
  RequireContains(body, "const float menuTop = volum::atlas::kLaneSwitch.B + 4.f;");
  RequireContains(body, "VoLumListMenuControl::FitHeight(rows.size(), below ? spaceBelow : spaceAbove)");
  // No list picks its own height any more, or a row gets cut again.
  CHECK(source.find("std::min(VoLumListMenuControl::MenuHeight(") == std::string::npos);
}

TEST_CASE("The star map draws, hovers, clicks and sweeps on one set of star positions")
{
  // Regression: clicks were tested against where the stars were heading and sweeps against
  // where they rest, while the picture showed them in flight. A quick second click then
  // landed on a neighbour. The stars' home positions may not come back into this file.
  const std::string map = ReadStarMapSource();
  RequireContains(map, "const std::vector<Pt>& Stars() const { return mFlight.Now(); }");
  RequireContains(map, "HitStarCore(Stars(), mFlight.Zooms(), skyX, y)");
  RequireContains(map, "HitStar(Stars(), mFlight.Zooms(), NamesNow(), skyX, y)");
  RequireContains(map, "NearestStar(Stars(), mPointerX + Pan(), mPointerY, OnPage(mShown))");
  RequireDoesNotContain(map, "FactoryBase()");
  RequireDoesNotContain(map, "mSky.base");
  // Letting go picks the star below the pointer now, not the one that was there before.
  const auto letGo = map.find("void VoLumAtlasMapControl::OnMouseUp(");
  REQUIRE(letGo != std::string::npos);
  const std::string up = map.substr(letGo, map.find("\n}\n", letGo) - letGo);
  RequireContains(up, "SweepOver();");
  RequireContains(up, "CommitPending();");
}

TEST_CASE("The custom map's scrollbar is draggable and keeps clear of the names")
{
  // Regression: the amp list's scrollbar used to be draw-only (no OnMouseDown
  // scrollbar zone, no OnMouseDrag), so it could not be grabbed, and rows ran
  // right up to the bar.
  const std::string map = ReadStarMapSource();
  RequireContains(map, "::OnMouseDrag(");
  RequireContains(map, "mDrag = Drag::Scrollbar;");
  RequireContains(map, "if (y >= kMapB - 12.f && Range().scrolls)"); // easy to grab, below the constellations' names
}

TEST_CASE("Cached star art blits scale-invariant and invalidates on rescale (Q1)")
{
  // Regression B3: cached art layers must blit through DrawFittedLayer
  // (logical bounds, scale-invariant) NOT DrawFittedBitmap (pixel-width
  // denominator -> art rendered at the old resolution after a window resize),
  // and OnRescale() must null the cached layers so they re-render crisp at the
  // new backing scale. This exact invariant regressed once during 1.2.0, so it
  // is pinned with teeth before any refactor pass.
  const std::string map = ReadStarMapSource();
  const std::string art = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAtlasArt.h");

  RequireContains(map, "g.DrawFittedLayer(");
  RequireDoesNotContain(map, "DrawFittedBitmap(");

  RequireContains(map, "void OnRescale() override { mArt.Drop(); }");
  RequireContains(art, "for (auto& layer : mSky)");
  RequireContains(art, "for (auto& set : mFactory)");
  RequireContains(art, "for (auto& set : mCustom)");
  RequireContains(art, "mCurtain = nullptr;");
}

TEST_CASE("Custom overlay hover highlight is wired through mHoverAction (Q1/B12)")
{
  // Regression B12: the custom overlay's per-hotspot hover glow is driven by
  // mHoverAction. OnMouseOver sets it from the hovered hotspot, OnMouseOut
  // resets it to -1, and Draw gates the glow on mHoverAction >= 0. If any of
  // these three is dropped the hover affordance silently dies (a "missed
  // highlighting" class of bug). Pinned so the Phase 3 overlay decomposition
  // keeps the wiring intact.
  const std::string customUi = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  RequireContains(customUi, "if (!mPopupOpen && mHoverAction >= 0)"); // Draw gate
  RequireContains(customUi, "mHoverAction = hoverAction;"); // OnMouseOver set
  RequireContains(customUi, "mHoverAction = -1;"); // OnMouseOut reset
}

TEST_CASE("Mode pickers route selection through the shared DrawVoLumSelection helper (Phase 2)")
{
  // Selection language SSOT: every mutually-exclusive mode control must draw its
  // active/hover chrome through DrawVoLumSelection (VoLumColorHelpers.h) instead
  // of hand-rolling an amber fill. This is the enforcement guard for the "missed
  // highlighting on a new mode picker" bug class - a new picker that forgets the
  // highlight will not call the helper and will fail this pin in review.
  const std::string colors = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumColorHelpers.h");

  // The helper exists with an explicit style enum.
  RequireContains(colors, "enum class VoLumSelectionStyle");
  RequireContains(colors, "void DrawVoLumSelection(");
  RequireContains(colors, "AmberPicker");

  // The mode words, the channel buttons, the setting rows and the map's buttons all route through it.
  const std::string deck = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumDeckButtons.h");
  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumStarRow.h");
  const std::string buttons = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAtlasButtons.h");
  RequireContains(deck, "DrawVoLumSelection(g, r, on, i == mHovered, VoLumSelectionStyle::AmberPicker, 2.5f, 1.f);");
  RequireContains(deck, "DrawVoLumSelection(g, r, on, hot, VoLumSelectionStyle::Brass, 3.f, 0.f);");
  RequireContains(row, "DrawVoLumSelection(g, r, look.selected, look.hot, VoLumSelectionStyle::Brass, 2.f, 0.5f);");
  RequireContains(buttons, "DrawVoLumSelection(g, r, on, hot, VoLumSelectionStyle::Brass, 3.f, 0.f);");
}

TEST_CASE("Standalone settings persist the active preset id (Q1/B5)")
{
  // The active preset id round-trips through the standalone settings file:
  // written in _VolumSaveSettingsToFile and read back into mVolumRestorePresetId,
  // which OnUIOpen consumes via _VolumRestoreSessionSelection. Pin the write +
  // read sides so a settings refactor cannot silently drop preset restore.
  const std::string plugin = ReadPluginSource();
  RequireContains(plugin, "j[\"volumActivePresetId\"] = mVolumActivePresetId;");
  RequireContains(plugin, "mVolumRestorePresetId = j[\"volumActivePresetId\"].get<std::string>();");
}

TEST_CASE("VST3/AU reopen routes the chunk's custom amp + preset through the deferred restore")
{
  // The "VST3/AU reopen drops the focused custom amp" fix: UnserializeState must
  // seed the SAME deferred-restore members standalone uses (consumed by OnUIOpen
  // -> _VolumRestoreSessionSelection), sourcing them from the CHUNK id tail and
  // resetting the one-shot guard so the restore re-runs against the freshly built
  // UI. Without this the plugin re-applied the machine-global settings pick (or
  // nothing) and fell back to a factory amp. Pin the wiring so a future refactor
  // cannot silently drop it back to the immediate-select-only path.
  const std::string plugin = ReadPluginSource();
  RequireContains(plugin, "const volum::RestoreSelection restored = volum::ResolveRestoreSelection(");
  RequireContains(plugin, "mVolumRestoreCustomMainId = restored.customMainId;");
  RequireContains(plugin, "mVolumRestorePresetId = restored.activePresetId;");
  RequireContains(plugin, "mVolumDidRestorePresetSelection = false;");
  // Second stage: the editor-open consumer drops ids the content store cannot
  // resolve, so a deleted custom amp cannot leave an ownerless preset label.
  RequireContains(plugin, "volum::ValidateRestoreSelection(");
  RequireContains(plugin, "mVolumLastRecalledPlaySlot = idTail.lastPlaySlot;");
}

TEST_CASE("The switch of a pedal is bound to its parameter, whichever part of its head is clicked")
{
  // The pill used to notify only the host, so a second control on the same parameter kept
  // its stale value. Bound to the parameter, iPlug tells host and peers.
  using namespace volum::line;
  const std::string column = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPedalColumn.h");
  RequireContains(column,
                  ": IControl(volum::line::ToRect(volum::line::ColumnBox(section)), "
                  "volum::line::SwitchesFor(section).active)");
  const std::string down =
    InlineMember(column, "  void OnMouseDown(float x, float y, const IMouseMod& mod) override\n");
  RequireContains(down, "SetValueFromUserInput(GetValue() > 0.5 ? 0.0 : 1.0);");
  RequireContains(InlineMember(column, "  Part PartAt(float x, float y) const\n"), "return Part::Switch;");
  for (const Section s : {Pitch, Comp, Nam1, Nam2, Chorus, Section::Delay, Reverb, Trem})
  {
    CHECK(SwitchesFor(s).active >= 0);
    // The head keeps clear of the modes, so one press can only mean one thing.
    CHECK(HeadBox(ColumnBox(s)).B <= ModesBox(ColumnBox(s)).T);
  }
}

TEST_CASE("PRE/POST lock UI and settings helpers are wired")
{
  const std::string line = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLineView.h");
  const std::string settings = ReadPluginSource();

  RequireContains(line, "volum::glyph::DrawLock(");
  RequireContains(line, "volum::glyph::DrawStore(");
  RequireContains(line, "mView->hooks.toggleLock(mPost);");
  RequireContains(line, "mView->hooks.store(mPost);");
  RequireContains(settings, "_VolumSetPreLocked(!_VolumIsPreLocked());");
  RequireContains(settings, "_VolumSetPostLocked(!_VolumIsPostLocked());");
  RequireContains(settings, "_VolumSavePreToSlot");
  RequireContains(settings, "_VolumSavePostToSlot");
  RequireContains(settings, "_VolumRestorePreFromSlot");
  RequireContains(settings, "_VolumStorePreToCurrentAmp");
  RequireContains(settings, "_VolumIsPreDirty");
  RequireContains(settings, "mVolumPreLocked");
  // Dirty checks compare the live locked block against the *active* scene, which is
  // the focused custom amp's scene when a custom amp is focused (factory amps map
  // back to mVolumAmpSettings[...] via _VolumActiveScene()). This is what makes
  // lock/unlock work on custom amps, not just factory ones.
  RequireContains(settings, "PreBlockEquals(mVolumLiveLockedPre, scene)");
  RequireContains(settings, "PostBlockEquals(mVolumLiveLockedPost, scene)");
  RequireContains(settings, "if (!mVolumPostLocked)");
  RequireContains(settings, "_VolumRestoreEffectSettings()");
}

TEST_CASE("SerializeState carries custom-amp scenes in the chunk, not the library")
{
  // 1.2.0 kept a focused custom amp's live knobs in the shared content library, so
  // SerializeState had to flush the whole store to keep them - and that write was
  // also how one instance's catalog save moved another instance's knobs.
  //
  // 1.3.0 (two-writer library): custom amps behave like factory amps. The scene
  // belongs to the instance and travels in the DAW chunk's id tail, so a host
  // state-save must NOT write the library at all.
  const std::string source = ReadPluginSource();
  const std::string idTail = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumChunkIdTail.h");

  // Single-line substrings only: file line endings differ across platforms (CRLF
  // on Windows checkouts, LF on macOS/Linux), so a multi-line "\r\n" match would
  // pass on Windows but fail on macOS CI.
  RequireContains(source, "const_cast<NeuralAmpModeler*>(this)->_VolumSaveCurrentToSettings();");
  RequireContains(source, "idTail.customScenes = mVolumCustomScenes;");
  RequireContains(idTail, "if (!t.customScenes.empty())");
  RequireContains(source, "if (idTail.customScenesPresent)");

  // The instance's scene map is the only home for a custom amp's live knobs. A
  // reference to the library's map here would be the shared-state bug returning.
  RequireDoesNotContain(source, "reg().customScenes");

  // The constructor must not re-read the file over a live sibling's unflushed
  // catalog: every plugin instance's constructor reaches the same global store.
  RequireContains(source, "volum::content::GlobalContentStore().EnsureLoaded();");
  RequireDoesNotContain(source, "volum::content::GlobalContentStore().Load();");
}

TEST_CASE("Deleting content that is playing moves the sounding rig, not just the list")
{
  // Before 1.3.0 a delete updated the catalog and part of the chrome and stopped:
  // nothing set mVolumNeedsLoad, so the audio thread kept running a capture whose
  // file had just been removed - factory amp in the sidebar, dead custom amp in
  // the speakers. Every delete path now plans the repair (VoLumRigRepair.h) before
  // the catalog mutation and applies it after.
  const std::string source = ReadPluginSource();
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");

  // Sidebar bin (custom amps): plan -> confirm with the planned copy -> delete ->
  // repair. The copy has to be the planned one, or the dialog stops naming the
  // in-use case and the destination.
  RequireContains(source, "_VolumPlanLibraryDelete(volum::rig::LibraryKind::CustomAmp,");
  RequireContains(source, "dlg->As<VoLumConfirmDialogControl>()->Show(\"Delete?\", confirmBody, doDelete);");
  RequireDoesNotContain(source, "\"Delete custom amp \\\"\" + nm + \"\\\"? This cannot be undone.\"");
  RequireContains(source, "_VolumApplyPendingRigRepair();");

  // Manage panel (IRs, pedals, presets) goes through the same two callbacks.
  RequireContains(source, "return pPlugin->_VolumPlanLibraryDelete(kind, id, name);");
  RequireContains(source, "[pPlugin]() { pPlugin->_VolumApplyPendingRigRepair(); });");
  RequireContains(overlay, "mPlanRigRepair(RigKind(), id, nm)");
  RequireContains(overlay, "if (mApplyRigRepair)");

  // The MAIN fallback is a real amp selection - scene restore plus a capture
  // reload - not a chrome update. And it must not fold the deleted amp's knobs
  // into the factory slot it is reverting to.
  RequireContains(source, "void NeuralAmpModeler::_VolumSelectFactoryAmp(int ampIdx, bool snapshotOutgoing)");
  RequireContains(source, "if (snapshotOutgoing)");
  RequireContains(source, "_VolumSelectFactoryAmp(mVolumAmpIdx, /*snapshotOutgoing=*/false);");
  RequireContains(MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumPickStar("), "_VolumSelectFactoryAmp(star);");

  // The IR teardown is deferred so the lane does not expose a burst of raw,
  // cab-less amp while the baked-cab capture loads (VoLumDspStaging.h).
  RequireContains(source, "_VolumFallbackToAvailableCab();");
  RequireDoesNotContain(source, "_VolumClearIR(false, true);");
  RequireContains(source, "_VolumFallbackSupportToAvailableCab(/*deferToCabSwap=*/true);");

  // A dropped PRE slot drops the live model too: capture EMPTY, pill off.
  RequireContains(source, "_VolumSetPreNamCapture(0, 0); // EMPTY: drops the live PRE model");
  RequireContains(source, "_VolumSetPreNamCapture(1, 0);");

  // SUPPORT drops to "(none)" through the ordinary path, which clears the custom
  // partner as well as the factory reference.
  RequireContains(source, "_VolumSetSupportAmp(-1); // \"(none)\": clears the custom partner too");
}

TEST_CASE("IR staging passes the UTF-8 path into ImpulseResponse")
{
  // AudioDSPTools #25: filesystem::path::string() is the ANSI code page on
  // Windows. _StageIR must hand irPath.Get() (UTF-8) to ImpulseResponse.
  const std::string source = ReadPluginSource();
  RequireContains(source, "stagedIR = std::make_unique<dsp::ImpulseResponse>(irPath.Get(), sampleRate);");
  RequireDoesNotContain(source, "irPathU8.string()");
}

TEST_CASE("Plugin code keeps clear of names the Windows and macOS headers own")
{
  // <rpcndr.h> has `#define small char`, <windef.h> empties near and far, and Apple's
  // OSUtils.h declares Delay(). GCC on Linux sees none of them, so a clash compiles there
  // and breaks both other builds.
  const std::regex windowsMacro("\\b(small|hyper|near|far|interface|cdecl|pascal)\\b");
  const std::regex bareDelay("(^|[^:\\w])Delay\\b");

  CHECK(std::regex_search(CodeOnly("const IText small = Label();"), windowsMacro));
  CHECK_FALSE(std::regex_search(CodeOnly("a; // small\nb(\"near\"); /* far */ smaller"), windowsMacro));
  CHECK(std::regex_search(CodeOnly("section == Delay"), bareDelay));
  CHECK_FALSE(std::regex_search(CodeOnly("section == Section::Delay"), bareDelay));

  int scanned = 0;
  int usesSections = 0;
  for (const auto& entry : std::filesystem::directory_iterator(RepoRoot() / "NeuralAmpModeler"))
  {
    const auto ext = entry.path().extension();
    if (ext != ".h" && ext != ".cpp")
      continue;
    ++scanned;
    const std::string code = CodeOnly(ReadText(entry.path()));
    INFO(entry.path().filename().string());
    std::smatch hit;
    const bool clash = std::regex_search(code, hit, windowsMacro);
    INFO((clash ? hit.str() : std::string()));
    CHECK_FALSE(clash);
    if (code.find("using namespace volum::line;") == std::string::npos)
      continue;
    ++usesSections;
    CHECK_FALSE(std::regex_search(code, bareDelay));
  }
  CHECK(scanned > 50);
  CHECK(usesSections >= 4);
}

TEST_CASE("Every way of choosing an amp in BUILD ends in one rule, and KEEP PEDALS completes both locks")
{
  const std::string map = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNightAtlasMap.inc.cpp");
  const auto pick = map.find("void NeuralAmpModeler::_VolumPickStar(int star)");
  const auto focus = map.find("void NeuralAmpModeler::_VolumFocusAmpLane(bool support)");
  REQUIRE(pick != std::string::npos);
  REQUIRE(focus > pick);
  const std::string body = map.substr(pick, focus - pick);
  CHECK(body.find("_VolumSetSupportCustom(star - kCustomBase)") != std::string::npos);
  CHECK(body.find("_VolumSetSupportAmp(star)") != std::string::npos);
  CHECK(body.find("_VolumSelectCustomAmp(star - kCustomBase)") != std::string::npos);
  CHECK(body.find("_VolumSelectFactoryAmp(star)") != std::string::npos);
  CHECK(body.find("mVolumPickSupportNext = false;") != std::string::npos); // one star, not the next ones too
  CHECK(map.find("hooks.pick = [this](int star) { _VolumPickStar(star); };") != std::string::npos);

  const auto keep = map.find("void NeuralAmpModeler::_VolumToggleKeepPedals()");
  REQUIRE(keep != std::string::npos);
  const std::string keepBody = map.substr(keep, 300);
  CHECK(keepBody.find("const bool keep = !(mVolumPreLocked && mVolumPostLocked);") != std::string::npos);
  CHECK(keepBody.find("_VolumSetPreLocked(keep);") != std::string::npos);
  CHECK(keepBody.find("_VolumSetPostLocked(keep);") != std::string::npos);
}
TEST_CASE("The store arrow is there only while a locked block differs from the amp's own")
{
  using namespace volum::line;
  const std::string source = ReadPluginSource();
  const std::string line = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLineView.h");

  RequireContains(source, "mVolumPreLocked && mVolumPreLockUiDirty");
  RequireContains(source, "mVolumPostLocked && mVolumPostLockUiDirty");
  RequireContains(line, "Unlock to go back to this amp's own PRE");
  RequireContains(line, "Unlock to go back to this amp's own POST");
  for (const bool post : {false, true})
  {
    CHECK(BracketFor(post, false).store.W() == 0.f);
    CHECK(BracketFor(post, true).store.W() > 0.f);
  }
}

TEST_CASE("A chunk truncated inside the per-amp tail leaves every scene alone")
{
  // The tail is fifteen scenes, the lock flags and the lock snapshots. A failed read
  // spares the numbers but still writes every boolean from a local carrying the
  // decoder's default (see the codec test), so one truncation used to reset the
  // toggles of all fifteen amps, and the instance then saved them. Rejecting the
  // load instead is not available here: the same version predicate matches upstream
  // NAM projects, which have no VoLum tail at all.
  const std::string source = ReadPluginSource();

  RequireContains(source, "auto pendingAmpSettings = mVolumAmpSettings;");
  RequireContains(source, "auto& s = pendingAmpSettings[i];");
  RequireContains(source, "const bool perAmpTailComplete = haveSelection && pos >= 0;");
  RequireContains(source, "mVolumAmpSettings = pendingAmpSettings;");
  // The decoders must never see the live members again.
  RequireDoesNotContain(source, "auto& s = mVolumAmpSettings[i];");
  RequireDoesNotContain(source, "GetPrePostLockFlags(chunk, pos, mVolumPreLocked, mVolumPostLocked)");
  RequireDoesNotContain(source, "chunk, pos, mVolumPreLocked, mVolumPostLocked, mVolumLiveLockedPre");

  // The selection is part of the same commit: it used to be assigned straight out
  // of a read that may have failed.
  RequireContains(source, "const int selectionEnd = volum::GetVoLumChunkSelection(chunk, pos, selection);");
  RequireContains(source, "const bool haveSelection = selectionEnd >= 0;");
  RequireDoesNotContain(source, "pos = volum::GetVoLumChunkSelection(chunk, pos, selection);");

  // And there is no id tail behind a tail that did not read.
  RequireContains(source, "perAmpTailComplete && volum::TryGetChunkIdTail(");

  // The headerless legacy path applied its config even when the read failed.
  RequireContains(source, "rejecting truncated headerless chunk");
}

TEST_CASE("VoLum loader queue coalesces duplicate support and PRE requests")
{
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");

  RequireContains(loader, "_VolumDropQueuedLoadRequests");
  RequireContains(loader, "return queued.kind == VoLumLoadKind::Support;");
  RequireContains(loader, "return queued.kind == VoLumLoadKind::Pre && queued.slot == slot;");
}

TEST_CASE("VoLum NAM loaders are owned and publish through DSP staging")
{
  // The loader thread + queue helpers moved to VoLumLoader.inc.cpp on the 1.0
  // hygiene split. ReadPluginSource() aggregates the whole TU.
  const std::string source = ReadPluginSource();
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");

  RequireContains(
    source, "volum::dsp_staging::CopyPathNoAlloc(pendingPath, volum::dsp_staging::kRtPathCapacity, irPath.Get());");
  RequireContains(source, "volum::dsp_staging::ApplyPublishedPath(lane.action, lane.text, lane.paths);");
  RequireContains(
    source,
    "volum::dsp_staging::CopyPathNoAlloc(mPendingNamPath, volum::dsp_staging::kRtPathCapacity, modelPath.Get());");
  RequireContains(source, "_VolumProcessMainAmpChain");
  RequireContains(source, "_VolumProcessDualAmpSupportLane");
  RequireContains(loader, "std::lock_guard<std::mutex> lock(mStagingMutex);");
  RequireContains(
    loader,
    "volum::dsp_staging::CopyPathNoAlloc(mPendingNamPath, volum::dsp_staging::kRtPathCapacity, result.path.c_str());");
  RequireContains(header, "volum::dsp_staging::WdlStagedPathPair mNAMPaths;");
  RequireContains(header, "void _VolumDropQueuedLoadRequests(Pred pred)");
  RequireDoesNotContain(source, ".detach()");
  RequireContains(header, "std::thread mVolumLoaderThread;");
  RequireContains(source, "_VolumStopLoader();");
  RequireContains(source, "_VolumDrainLoaderResults();");
  RequireContains(source, "mVolumLoadResults.push_back(std::move(result));");
}

TEST_CASE("VoLum NAM cache copies dspData before Core consumes cached fields")
{
  const std::string source = ReadPluginSource();

  RequireContains(source, "nam::dspData cachedConfig = *shared;");
  RequireContains(source, "return nam::get_dsp(cachedConfig);");
  RequireDoesNotContain(source, "return nam::get_dsp(*shared);");
}

TEST_CASE("Switching from a custom IR to a baked cab keeps convolving until the swap")
{
  // 1.2.1 deferred the convolver teardown but left _VolumClearIR turning the IR
  // toggle off immediately, and the audio thread gates convolution on that toggle -
  // so the cab-less burst survived the fix and was reported again. The gate must
  // read the deferral, and the shaping reset must wait with it or a shaped IR drops
  // to unity mid-note. The timing itself is unit-tested in test_volum_dsp_staging.
  const std::string source = ReadPluginSource();
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");

  RequireContains(source, "volum::dsp_staging::IrConvolutionActive(");
  RequireContains(source, "mVolumDeferredRemoveIR.load(std::memory_order_relaxed))");
  RequireContains(source, "mVolumDeferredRemoveSupportIR.load(std::memory_order_relaxed))");
  // The raw param must not reach the plan again; that is exactly the regression.
  RequireDoesNotContain(source, "toneStackActive, GetParam(kIRToggle)->Value()");

  RequireContains(header, "bool mVolumIrShapingPushPending[2]{false, false};");
  RequireContains(source, "mVolumIrShapingPushPending[lane] = deferToCabSwap;");
  RequireContains(source, "void NeuralAmpModeler::_VolumFlushDeferredIrShaping()");
  RequireContains(source, "_VolumFlushDeferredIrShaping();");

  // Choosing an IR again during the wait cancels the swap: the pending removal
  // clears mStagedIR too, so firing it afterwards would discard the new IR.
  const auto selectPos = source.find("void NeuralAmpModeler::_VolumSelectIR(int irIdx");
  REQUIRE(selectPos != std::string::npos);
  const auto cancelPos = source.find("mVolumDeferredRemoveIR).store(false);", selectPos);
  REQUIRE(cancelPos != std::string::npos);
  CHECK(cancelPos < source.find("_VolumForceDirectCapture(support);", selectPos));
}

TEST_CASE("Switching from a baked cab to a custom IR waits for the DIRECT capture")
{
  // The mirror image of the gap above, reported as a volume jump: the IR applied on
  // the next block while the baked-cab capture it replaces was still live, so the
  // lane briefly ran cab plus IR. The staged IR is held until its capture is staged.
  const std::string source = ReadPluginSource();
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");

  RequireContains(header, "std::atomic<bool> mVolumDeferredApplyIR = false;");
  RequireContains(header, "std::atomic<bool> mVolumDeferredApplySupportIR = false;");
  RequireContains(source, "const bool captureLoading = _VolumForceDirectCapture(support);");
  RequireContains(source, "mVolumDeferredApplySupportIR : mVolumDeferredApplyIR).store(captureLoading);");
  // The hold is what keeps the staged IR parked for those blocks.
  RequireContains(source, "if (mStagedIR != nullptr && !holdMainIr)");
  RequireContains(source, "if (mStagedSupportIR != nullptr && !holdSupportIr)");
  RequireContains(source, "_VolumStepDeferredIrSwaps(holdMainIr, holdSupportIr);");
  // Only wait when a capture is actually on its way; _VolumForceDirectCapture says so.
  RequireContains(source, "bool NeuralAmpModeler::_VolumForceDirectCapture(bool support)");
  RequireContains(source, "return !alreadyDirect;");
}

TEST_CASE("Picking No Cab while an IR is active switches at once instead of waiting")
{
  // An active IR already holds the lane on DIRECT, so No Cab reuses the live capture
  // and nothing is staged. Deferring there held the IR for the whole bounded wait,
  // reported as "from custom IR to no cab takes forever".
  const std::string source = ReadPluginSource();

  RequireContains(source, "const bool captureChanges =");
  RequireContains(source, "_VolumClearIR(supportFocus, /*deferToCabSwap=*/captureChanges);");
}

TEST_CASE("VoLum settings panel reports round-trip latency, not just plugin PDC")
{
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const std::string source = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");

  // The wording and arithmetic live in the pure header (test_volum_latency_report);
  // here we pin that the control renders it and the plugin feeds it real device data.
  RequireContains(controls, "SetCurrentLatency(const volum::LatencyReport& report)");
  RequireContains(controls, "volum::FormatLatencyLines(report, kStandalone)");
  RequireContains(source, "host->GetStreamLatencyFrames()");
  RequireContains(source, "host->GetIOBufferSize()");
  // The old PDC-only line read 0.0 ms while the player heard 21 ms of ASIO.
  RequireDoesNotContain(controls, "Current latency: %.1f ms (%d samples)");
  RequireDoesNotContain(source, " |  Latency:");

  // iPlug2's standalone host calls OnReset() before openStream(), so a report taken
  // only there can never see the driver's latency and the line silently degrades to
  // "driver reports none" after every audio-settings change. The OnIdle poll is what
  // makes it correct itself; without it the readout is stale exactly when looked at.
  RequireContains(source, "void NeuralAmpModeler::_VolumRefreshLatencyReport(bool force)");
  RequireContains(source, "_VolumRefreshLatencyReport();");
  RequireContains(source, "_VolumRefreshLatencyReport(/*force=*/true);");

  // Both rows must exist, or the caveat line has nowhere to render and the readout
  // clips mid-sentence like it did in 1.2.1.
  RequireContains(controls, "mControlNames.latencyDetail");
}

TEST_CASE("Custom SUPPORT cab/channel + IR-direct gate + amp-name helper are wired")
{
  const std::string source = ReadPluginSource();
  const std::string catalog = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpeteCatalog.h");
  const std::string speakerRow = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSpeakerRow.h");

  // A: custom SUPPORT cab/channel persist onto the active scene.
  RequireContains(catalog, "int supportCustomSlot");
  RequireContains(source, "_VolumActiveScene().supportCustomSlot = mVolumCustomSupportSlot;");
  RequireContains(source, "s.supportCustomSlot = mVolumCustomSupportSlot;");

  // B/C: a single helper names the MAIN amp (custom or factory) for the spine,
  // sub-row, and preset-manage subtitle.
  RequireContains(source, "const char* NeuralAmpModeler::_VolumMainAmpDisplayName() const");
  RequireContains(source, "_VolumStarOfLane(false)"); // the map's MAIN star, custom or factory
  RequireContains(source, "pPlugin->_VolumMainAmpDisplayName());"); // manage-presets subtitle

  // D: a custom IR needs a DIRECT capture; the row greys out and selection is
  // hard-blocked otherwise. Channel-first: the gate is now per-channel (the IR
  // enable comes from the resolved plan; selection checks ChannelHasDirect).
  RequireContains(speakerRow, "void SetIrEnabled(bool enabled");
  RequireContains(source, "row->SetIrEnabled(plan.irEnabled");
  RequireContains(source, "if (!volum::custom::ChannelHasDirect(amp, laneChannel))");
}

TEST_CASE("Custom cab navigation is channel-first")
{
  const std::string source = ReadPluginSource();
  const std::string speakerRow = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSpeakerRow.h");
  const std::string syncPlan = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumUiSyncPlan.h");

  // The speaker row can gate the No Cab button (per-channel DIRECT availability).
  RequireContains(speakerRow, "void SetNoCabEnabled(bool enabled");
  // Cab refresh runs through the pure channel-first resolver, now reached via the
  // shared UI sync planner rather than open-coded in the plugin.
  RequireContains(syncPlan, "custom::ResolveLaneCabs(amp, in.customSlot, channel)");
  RequireContains(source, "row->SetNoCabEnabled(plan.noCabEnabled");
  RequireContains(source, "row->SetIrEnabled(plan.irEnabled");
  // The channel stepper lists the amp-WIDE gain stages.
  RequireContains(source, "const auto channels = volum::custom::AssignedChannels(amp);");
  // Custom IR selection is gated per-channel, not amp-wide.
  RequireContains(source, "volum::custom::ChannelHasDirect(amp, laneChannel)");
}

TEST_CASE("Editor reopen re-derives the whole visible selection from backend state")
{
  // Regression (1.2.1): closing and reopening the window with a custom IR active
  // showed "No Cab". The editor rebuilds every control from constructor defaults,
  // and the old reopen path only pushed SetSelected(speakerIdx) - which an IR had
  // forced to 0 - so nothing restored the copper IR chip. Custom amps escaped it
  // only because their restore happened to run the full cab-resolve path.
  const std::string source = ReadPluginSource();

  // One entry point, called once the whole editor exists.
  RequireContains(source, "void NeuralAmpModeler::_VolumSyncUiFromState()");
  RequireContains(source, "_VolumSyncUiFromState();");

  // The layout build must NOT push a partial selection of its own; that split
  // between "build" and "apply" is what let the IR chip go missing. Matched without
  // the receiver name: as written with `spkRow->` this pin sat next to a live
  // `spkCtrl->` copy in _VolumApplyAmpSettings and never saw it.
  RequireDoesNotContain(source, "SetSelected(mVolumSpeakerIdx);");

  // Both lanes resolve through the same pure planner.
  RequireContains(source, "volum::MakeUiSyncPlan(_VolumMakeUiSyncInput(supportFocus, unusedAmp))");
  RequireContains(source, "volum::MakeUiSyncPlan(_VolumMakeUiSyncInput(supportLane, amp))");
}

TEST_CASE("Loading DAW state into an open editor re-derives the visible selection")
{
  // Regression (1.2.1): the chunk reader only pushed individual params, on the
  // assumption that the editor is built after state arrives. Hosts also load state
  // into a window that is already open - reopening a project with the plug-in window
  // up, undo, switching host presets - and that left the cab row, IR chip and amp
  // list describing the rig the chunk had just replaced. Clicking any of them then
  // committed the stale reading back over the restored state.
  const std::string unserialize = ReadText(RepoRoot() / "NeuralAmpModeler" / "Unserialization.cpp");

  const auto fnPos = unserialize.find("int NeuralAmpModeler::_UnserializeStateWithKnownVersion(");
  REQUIRE(fnPos != std::string::npos);
  const auto fnEnd = unserialize.find("\n}", fnPos);
  REQUIRE(fnEnd != std::string::npos);
  const std::string body = unserialize.substr(fnPos, fnEnd - fnPos);

  INFO("chunk restore must end by requesting a re-derive of the whole visible selection");
  CHECK(body.find("mVolumUiSyncPending.store(true);") != std::string::npos);

  // But it must not run the applier itself. UnserializeState is called on the host's
  // thread; the applier writes IGraphics controls and can rescan a rig directory into
  // shared channel vectors, so running it there races the editor's own drawing and
  // input. The request crosses to OnIdle, which is the UI-thread pump.
  CHECK(body.find("_VolumSyncUiFromState();") == std::string::npos);

  const std::string source = ReadPluginSource();
  RequireContains(source, "if (GetUI() && mVolumUiSyncPending.exchange(false))");
  const auto idlePos = source.find("void NeuralAmpModeler::OnIdle()");
  REQUIRE(idlePos != std::string::npos);
  const auto consume = source.find("mVolumUiSyncPending.exchange(false)", idlePos);
  REQUIRE(consume != std::string::npos);
  CHECK(consume - idlePos < 400);

  // A request that arrives with the window shut is satisfied by the open path, which
  // runs the same applier - so the flag is cleared there rather than left to fire a
  // second, redundant sync on the first idle.
  const auto openPos = source.find("void NeuralAmpModeler::OnUIOpen()");
  REQUIRE(openPos != std::string::npos);
  const auto clear = source.find("mVolumUiSyncPending.store(false);", openPos);
  REQUIRE(clear != std::string::npos);
  CHECK(clear < source.find("\n}", openPos));
}

TEST_CASE("Unserialize regression: host state restore applies the rig synchronously and only flags the UI")
{
  const std::string unserialize = ReadText(RepoRoot() / "NeuralAmpModeler" / "Unserialization.cpp");
  const std::string source = ReadPluginSource();
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");

  // The rig is applied inside the restore call, so the next audio block (and an
  // immediate offline render) plays the restored sound and host automation that
  // arrives after setState simply wins. Nothing is parked for a later idle.
  const std::string restore =
    MemberFnUntilNext(unserialize, "int NeuralAmpModeler::_UnserializeStateWithKnownVersion(");
  RequireContains(restore, "_VolumRestoreFromSettings(mVolumAmpIdx);");
  RequireContains(restore, "_VolumApplyLiveLockSnapshots();");
  RequireContains(restore, "mVolumNeedsLoad.store(true);");
  RequireContains(restore, "_VolumSelectCustomAmp(cmi);");
  RequireContains(restore, "mVolumUiSyncPending.store(true);");
  RequireDoesNotContain(restore, "_VolumSyncUiFromState();");
  RequireDoesNotContain(restore, "_VolumResyncUi();");
  RequireDoesNotContain(unserialize, "mVolumPendingStateRestore");
  RequireDoesNotContain(unserialize, "mVolumStateRestorePending");
  RequireDoesNotContain(source, "_VolumApplyPendingStateRestore");
  RequireDoesNotContain(header, "VolumPendingStateRestore");
  RequireDoesNotContain(header, "mVolumStateRestoreMutex");

  // The UI-touching half cannot run on the host's thread: the whole restore runs
  // with the editor hidden from that thread, so the appliers above take their
  // headless path and write no IGraphics control.
  const std::string entry = MemberFnUntilNext(source, "int NeuralAmpModeler::UnserializeState(");
  RequireContains(entry, "const volum::HostRestoreGate::Scope uiHiddenFromHostThread(RestoreGate());");
  CHECK(entry.find("uiHiddenFromHostThread") < entry.find("_UnserializeStateWithKnownVersion("));
  // GetUI() is not virtual and iPlug's Send*FromDelegate helpers use mGraphics directly, so the
  // class must sit on the layer that overrides all of them (behaviour: test_volum_host_restore_gate.cpp).
  RequireContains(header, "class NeuralAmpModeler final : public VolumHostBase");
  RequireContains(header, "volum::HostRestoreDelegate<iplug::Plugin, iplug::IEditorDelegate>");
  RequireDoesNotContain(header, "mVolumHostRestoreGate");
  RequireContains(header, "void OnRestoreStateDeferred() override { mVolumUiSyncPending.store(true); }");
}

TEST_CASE("Unserialize regression: the UI resync reads live state and is idempotent")
{
  const std::string source = ReadPluginSource();

  // One flag, no payload: OnIdle (or OnUIOpen) re-derives every skipped control
  // from the state as it is NOW, so a second restore before the idle, or a resync
  // that runs twice, converges instead of replaying a stale snapshot.
  const std::string idle = MemberFnUntilNext(source, "void NeuralAmpModeler::OnIdle()");
  RequireContains(idle, "if (GetUI() && mVolumUiSyncPending.exchange(false))");
  RequireContains(idle, "_VolumResyncUi();");

  const std::string resync = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumResyncUi()");
  RequireContains(resync, "SendCurrentParamValuesFromDelegate();");
  RequireContains(resync, "_UpdateVoLumLayout(pGfx);");
  RequireContains(resync, "_VolumRefreshSupportChannels();");
  RequireContains(resync, "_VolumRefreshPresetBar();");
  RequireContains(resync, "_VolumSyncUiFromState();");
  RequireDoesNotContain(resync, "mVolumRestore");
  RequireDoesNotContain(resync, "pending");
  RequireDoesNotContain(resync, "std::move");
  RequireDoesNotContain(resync, "= std::");
}

TEST_CASE("Unserialize regression: an explicitly empty current chunk custom-scene map clears stale scenes")
{
  const std::string idTail = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumChunkIdTail.h");
  const std::string unserialize = ReadText(RepoRoot() / "NeuralAmpModeler" / "Unserialization.cpp");
  const std::string pack = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackActions.inc.cpp");

  RequireContains(idTail, "bool customScenesPresent = false;");
  RequireContains(idTail, "t.customScenesPresent = true;");
  RequireContains(unserialize, "if (idTail.customScenesPresent)");
  RequireDoesNotContain(unserialize, "if (!idTail.customScenes.empty())");
  RequireContains(pack, "mVolumCustomScenes.clear();");
  CHECK(pack.find("mVolumCustomScenes.clear();") < pack.find("_VolumLoadSettingsFromFile();"));
}

TEST_CASE("Unserialize regression: legacy chunks override the machine-global custom amp with factory selection")
{
  const std::string unserialize = ReadText(RepoRoot() / "NeuralAmpModeler" / "Unserialization.cpp");

  const std::string restore =
    MemberFnUntilNext(unserialize, "int NeuralAmpModeler::_UnserializeStateWithKnownVersion(");
  RequireContains(restore, "const volum::RestoreSelection chunkSelection =");
  RequireContains(restore, "haveIdTail ? volum::RestoreSelection{idTail.customMainId, idTail.activePresetId}");
  RequireContains(restore, ": volum::RestoreSelection{};");
  RequireContains(restore, "/*loadedFromChunk=*/true, chunkSelection,");
  RequireContains(restore, "mVolumCustomMainIdx = -1;");
  RequireContains(restore, "mVolumDidRestorePresetSelection = false;");
  const std::string headerless =
    unserialize.substr(unserialize.find("int NeuralAmpModeler::_UnserializeStateWithUnknownVersion("));
  RequireContains(headerless, "mVolumCustomMainIdx = -1;");
  RequireContains(headerless, "mVolumRestoreCustomMainId.clear();");
}

TEST_CASE("Forcing DIRECT for a custom IR reads the persisted channel position, not the runtime cache")
{
  // Regression (1.2.1): a custom amp saved on gain stage 5 with an active IR came
  // back on stage 1 after an app restart. _VolumForceDirectCapture read
  // mVolumCustomMainChannel, a runtime cache still at its default (1) during a
  // restore, instead of deriving the stage from the persisted stepper position.
  const std::string source = ReadPluginSource();

  // The same stale read survived one function up, in _VolumSelectIR's DIRECT gate,
  // which every restore path reaches first - and that one does not merely pick the
  // wrong stage, it clears the scene's IR id and lets the next save write the
  // clearing out. So the pin covers both functions, not just the one that was fixed.
  auto bodyOf = [&source](const char* signature) {
    const auto fnPos = source.find(signature);
    REQUIRE(fnPos != std::string::npos);
    const auto fnEnd = source.find("\n}", fnPos);
    REQUIRE(fnEnd != std::string::npos);
    return source.substr(fnPos, fnEnd - fnPos);
  };

  for (const char* fn : {"bool NeuralAmpModeler::_VolumForceDirectCapture(",
                         "void NeuralAmpModeler::_VolumSelectIR(int irIdx, bool support, bool interactive)"})
  {
    const std::string body = bodyOf(fn);
    INFO("MAIN must derive its gain stage from the persisted stepper position: " << fn);
    CHECK(body.find("volum::CustomChannelAtStep(amp, mVolumChannelIdx)") != std::string::npos);
    INFO("reading the runtime gain-stage cache for MAIN is the bug being pinned out: " << fn);
    CHECK(body.find(": mVolumCustomMainChannel;") == std::string::npos);
  }
}

TEST_CASE("Reopen restores the dirty baseline from preset content")
{
  // Funnel C: both the standalone session-restore and the DAW chunk-restore
  // paths must seed the recalled snapshot from the preset bank entry's stored
  // settings (pr.settings), not from the just-restored live scene.
  const std::string source = ReadPluginSource();
  size_t count = 0;
  size_t pos = source.find("mVolumRecalledSnapshot = pr.settings;");
  while (pos != std::string::npos)
  {
    ++count;
    pos = source.find("mVolumRecalledSnapshot = pr.settings;", pos + 1);
  }
  INFO("expected the preset-content baseline in both restore paths");
  CHECK(count >= 2);
}

TEST_CASE("Preset recall refreshes the focused custom amp's cabs, not the factory rig")
{
  // Regression: recalling a preset while a custom amp is focused used to call the
  // factory _VolumRefreshChannels() unconditionally. That rescans the underlying
  // factory rig folder, clobbers the custom cab row / channel stepper, and leaves
  // mVolumCustomMainSlot/Channel stale so the wrong .nam loads - reproduced by
  // custom preset A -> factory amp -> back to custom -> recall preset B. The recall
  // path must mirror _VolumSelectCustomAmp: use _VolumApplyCustomMainCabs when a
  // custom amp is focused.
  const std::string source = ReadPluginSource();

  const auto fnPos = source.find("void NeuralAmpModeler::_VolumApplyRecalledPreset(");
  REQUIRE(fnPos != std::string::npos);
  const auto fnEnd = source.find("\n}", fnPos);
  REQUIRE(fnEnd != std::string::npos);
  const std::string body = source.substr(fnPos, fnEnd - fnPos);

  INFO("recall must branch on the focused custom main amp");
  CHECK(body.find("if (mVolumCustomMainIdx >= 0)") != std::string::npos);
  CHECK(body.find("_VolumApplyCustomMainCabs(mVolumCustomMainIdx, false)") != std::string::npos);
  // The factory refresh must still be the else branch for factory amps.
  CHECK(body.find("_VolumRefreshChannels();") != std::string::npos);
  // A focused custom SUPPORT amp is refreshed too so its cab chip tracks the preset.
  CHECK(body.find("_VolumApplyCustomMainCabs(mVolumCustomSupportIdx, true)") != std::string::npos);
}

TEST_CASE("Destructive confirmations act on the item they named, not on a row number")
{
  // The prompt captured the row and re-applied it when the user confirmed. Another
  // editor removing an earlier row in the meantime made that row belong to a
  // different item, so "Delete Foo" deleted Bar - irreversibly, and against exactly
  // the promise the prompt makes.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");

  RequireContains(overlay, "std::string RowIdAt(int idx) const");
  RequireContains(overlay, "int RowIndexById(const std::string& id) const");
  // Both destructive confirmations resolve at confirm time and bail out by name.
  RequireContains(overlay, "const int now = volum::ResolveConfirmRowIndex(id, idx, RowIndexById(id));");
  RequireContains(overlay, "is no longer in your library.");
  RequireContains(overlay, "ApplyDelete(now);");
  RequireContains(overlay, "mOverwritePreset(now);");
  // And the stale-index calls are gone.
  RequireDoesNotContain(overlay, "ApplyDelete(idx);");
  RequireDoesNotContain(overlay, "mOverwritePreset(idx);");

  // Rename too. It was left on the row index while delete and overwrite moved to
  // identity, and it is the operation whose field stays open longest - the whole
  // time the user is typing - so it has the widest window for another editor to
  // shift the rows underneath it.
  RequireContains(overlay, "mRenameId = RowIdAt(mSel);");
  RequireContains(
    overlay, "const int target = volum::ResolveConfirmRowIndex(mRenameId, mSel, RowIndexById(mRenameId));");
  RequireContains(overlay, "ApplyRename(target, s);");
  RequireContains(overlay, "NameTaken(s, target)");
  RequireDoesNotContain(overlay, "ApplyRename(mSel, s);");
  RequireDoesNotContain(overlay, "NameTaken(s, mSel)");

  // Saving an open amp builder re-resolves its target the same way: a deletion
  // before that index would otherwise make UpdateCustomAmp adopt another amp's id
  // and overwrite its record with this draft.
  const std::string source = ReadPluginSource();
  RequireContains(source, "editIdx = volum::custom::CustomAmpIndexById(ampIn.id);");
  RequireContains(source, "return \"Save failed: this amp is no longer in your library\";");
}

TEST_CASE("Every preset operation names the owner of the bank it acts on")
{
  // The capture/apply hooks and the active owner key are process-global, so the
  // instance that last installed them decides whose rig a preset records and whose
  // rig a recall changes. Installing at construction handed that to whichever
  // instance the host created last; re-claiming per operation fixed the hooks.
  //
  // 1.3.0 (two-writer library) finishes the job for the *bank*: the owner key is a
  // parameter, not ambient state. Reading it back out of a global still meant a
  // second editor switching amps mid-operation could redirect the first editor's
  // read, and nothing in the code said which bank was intended.
  const std::string source = ReadPluginSource();

  RequireContains(source, "std::string NeuralAmpModeler::_VolumClaimPresetOps()");
  RequireContains(source, "volum::custom::PresetHookOwner() = this;");
  RequireContains(source, "volum::custom::ClearPresetHooksIfOwnedBy(this);");

  auto count = [&source](const char* needle) {
    const std::string n(needle);
    std::size_t total = 0;
    for (std::size_t pos = source.find(n); pos != std::string::npos; pos = source.find(n, pos + n.size()))
      ++total;
    return total;
  };

  // No production path resolves a preset bank through the ambient key. The legacy
  // index-based signatures still exist for the bridge's own tests; the plugin does
  // not use them.
  RequireDoesNotContain(source, "MockPresetsForAmp");
  RequireDoesNotContain(source, "volum::custom::AddPreset(");
  RequireDoesNotContain(source, "volum::custom::OverwritePreset(");
  RequireDoesNotContain(source, "volum::custom::RecallPreset(");
  RequireDoesNotContain(source, "volum::custom::PresetIdAt(");

  // Every write names its owner.
  RequireContains(source, "volum::custom::AddPresetForOwner(_VolumActiveOwnerKey(), name)");
  RequireContains(source, "volum::custom::OverwritePresetForOwner(_VolumActiveOwnerKey(), index)");
  RequireContains(source, "volum::custom::RecallPresetForOwner(_VolumActiveOwnerKey(), index)");

  // ... and so does every read. Six: the preset bar, the preset menu, the two
  // callbacks that bounds-check a chosen row before recalling it, the recall that
  // splits a row into Factory or User, and Ctrl+S.
  CHECK(count("volum::custom::PresetsForOwner(") == 6);
  RequireContains(source, "volum::custom::PresetsForOwner(_VolumActiveOwnerKey()).size()");

  // The overlay gets a key supplier, not a bare "claim" it cannot inspect, so its
  // rename/delete (which bypass the plugin) act on this instance's bank.
  RequireContains(source, "[pPlugin]() { return pPlugin->_VolumClaimPresetOps(); }");

  // Two owner-key publishes: one inside the claim helper (for the legacy bridge
  // signatures) and one on amp switch. A third inside an operation would look like
  // a claim while leaving the hooks pointing at another instance.
  CHECK(count("volum::custom::SetActivePresetOwner(_VolumActiveOwnerKey());") == 2);
}

TEST_CASE("A double-click the overlay did not begin cannot run a row's action")
{
  // Windows delivers down, up, dblclick, up. The confirmation modal acts and hides
  // on the down, so the dblclick that follows was hit-tested again and landed on the
  // Manage overlay underneath - at the default window size, on row five. Confirming
  // a delete with a double-click therefore also recalled an unrelated preset (or
  // selected an unrelated IR, or loaded an unrelated pedal) and closed Manage.
  //
  // The overlay needs a real graphics host to instantiate, so this pins the wiring:
  // the gesture flag is set on mouse-down and required by the double-click handler
  // before it does anything.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");

  RequireContains(
    overlay, "const bool ownsGesture = mOwnsGesture && mGestureConfirmEpoch == VoLumConfirmClickEpoch();");
  RequireContains(overlay, "if (!ownsGesture)");

  // It BEGINS with a mouse-down the overlay's own panel received, and the modal's
  // click counter is sampled with it.
  RequireContains(overlay, "mOwnsGesture = PanelRect().Contains(x, y);");
  RequireContains(overlay, "mGestureConfirmEpoch = VoLumConfirmClickEpoch();");
  RequireDoesNotContain(overlay, "mOwnsGesture = true;");

  // What it must NOT do is clear the claim on mouse-up. That was the second attempt
  // at this fix and it rejected every legitimate double-click as well: Windows sends
  // the up BEFORE the dblclick, so by the time the handler ran the claim from the
  // matching down was already gone, and double-clicking a Manage row did nothing.
  // The overlay's own events are identical in both cases; only the modal's counter
  // distinguishes them.
  RequireDoesNotContain(overlay, "void OnMouseUp(float, float, const IMouseMod&) override { mOwnsGesture = false; }");

  // The counter only moves where it should: the modal bumps it on the click it
  // consumes, nowhere else.
  const std::string dialog = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumConfirmDialog.h");
  RequireContains(dialog, "++VoLumConfirmClickEpoch();");
  const auto bump = dialog.find("++VoLumConfirmClickEpoch();");
  const auto down = dialog.find("void OnMouseDown(float x, float y, const IMouseMod&) override");
  REQUIRE(down != std::string::npos);
  CHECK(bump > down);

  // The guard has to come before the row dispatch, or it guards nothing.
  const auto guard = overlay.find("if (!ownsGesture)");
  const auto rowDispatch = overlay.find("mPrimaryAction(mManageKind, mAmpIdx, mPedalSlot, idx);");
  REQUIRE(guard != std::string::npos);
  REQUIRE(rowDispatch != std::string::npos);
  CHECK(guard < rowDispatch);
}

TEST_CASE("A keyboard-selected knob that a mode switch hid consumes the key that drops it")
{
  // The bail-out returned false, meaning "not handled", so the chain below it ran:
  // Up/Down is amp navigation and Left/Right steps the channel. Both stage a model
  // load and are immediately audible, which is a worse outcome than the silent edit
  // of an off-screen knob that the bail-out was added to stop. The Left/Right guard
  // could not save it either, because it tests the very selection just cleared.
  const std::string keyboard = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboard.inc.cpp");

  const auto hidden = keyboard.find("if (pControl->IsHidden())");
  REQUIRE(hidden != std::string::npos);
  const auto blockEnd = keyboard.find("}", keyboard.find("_UpdateVoLumKeyboardFocusHint();", hidden));
  REQUIRE(blockEnd != std::string::npos);
  const std::string bail = keyboard.substr(hidden, blockEnd - hidden);
  RequireContains(bail, "return true;");
  RequireDoesNotContain(bail, "return false;");

  // And it drops the whole selection rather than two of its four fields, or the knob
  // keeps its keyboard ring - coming back looking selected while no longer answering
  // arrows - and an open exact-value box is left with nothing driving it.
  RequireContains(bail, "_ClearVoLumKnobSelection();");

  // Consuming the key is right for the arrows and wrong for the two keys the focus
  // handler suppresses while a knob is selected. It ran before this one and declined
  // them on behalf of the selection just dropped, so eating them here as well costs
  // the user a press: Enter would not open the knob that replaced the hidden one, and
  // the on/off key would not toggle the focused block.
  RequireContains(bail, "return _ActivateVoLumKeyboardTarget();");
  RequireContains(bail, "return _ToggleVoLumKeyboardTarget();");
  RequireContains(bail, "key.VK == kVK_RETURN");
}

TEST_CASE("Clamping focus off an empty SUPPORT lane re-derives the row it invalidates")
{
  // The cab row is one control shared by both lanes and every write to it is now
  // conditioned on which lane is focused. A clamp that only flipped the flag left the
  // row describing SUPPORT while MAIN was focused - the exact state that guard exists
  // to prevent - and a click on a cab then edited MAIN with an index belonging to the
  // support amp's layout. The decision lives in CommitFocus; clamp installs it.
  const std::string source = ReadPluginSource();

  // The clamp is shared with the hero's click protocol. Both used to be written
  // separately and disagreed - the hero demanded SUPPORT focus before it would
  // open the picker, this refused focus to a lane with no amp, and the empty
  // lane became unfillable (v1.2.3). Behaviour lives in VoLumDualAmpInput.h now
  // so one test can drive the whole round trip (test_volum_dual_amp_input.cpp).
  // The clamp installs its verdict through CommitFocus, which calls
  // ClampSupportFocus and additionally reports whether the shared cab row has to
  // be re-derived - focus and that rederive travel together so a path cannot
  // take one without the other.
  const std::string body = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumClampSupportFocus(");
  RequireContains(body, "volum::dualamp::CommitFocus(");
  RequireContains(body, "volum::dualamp::ApplyFocusCommit(");
  RequireContains(body, "_VolumApplyFocusedLaneCabs();");

  // The amp section must not re-derive the protocol locally; that divergence is the bug.
  RequireContains(source, "volum::dualamp::DecideHeroClick(state, dualChip, supportHalf)");
  // A lane whose amp the library no longer contains is not a lane either: a custom
  // support amp deleted from another instance left a stale index behind.
  RequireContains(source, "mVolumCustomSupportIdx < static_cast<int>(volum::custom::MockCustomAmps().size())");

  // The layout pass reads the focus flag twice - once to choose between the two amp
  // knob groups, once to choose between the two lane toggle rows - so it has to clamp
  // before the FIRST of those, not just before the second. Clamping in between put
  // the support amp's knobs on screen under a hero, cab row and hint bar that had all
  // already moved back to MAIN, and left them there until some later pass.
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutRuntime.inc.cpp");
  const auto clampCall = runtime.find("_VolumClampSupportFocus();");
  const auto knobGroups = runtime.find("_HideControlGroup(pGfx, \"AMP_KNOBS\", supportFocus);");
  const auto snapshot = runtime.find("const bool supportFocus = mVolumDualAmpFocusedSupport;");
  REQUIRE(clampCall != std::string::npos);
  REQUIRE(knobGroups != std::string::npos);
  REQUIRE(snapshot != std::string::npos);
  CHECK(clampCall < knobGroups);
  CHECK(clampCall < snapshot);
}

TEST_CASE("Custom NAM save and async load failures cannot masquerade as success")
{
  const std::string source = ReadPluginSource();
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  RequireContains(source, "PrepareCustomNamImport(");
  RequireContains(overlay, "PathFromUtf8(fn.Get())");
  RequireContains(source, "PathToUtf8(volum::content::GlobalContentStore().ResolveStored(rel))");
  RequireContains(source, "if (!prepared)");
  RequireContains(source, "return \"Save failed: \" + prepared.error;");
  RequireContains(source, "mVolumMainLoadFailed.store(true);");
  // A load the user has already moved on from must not be applied as if it were
  // the one they asked for. The drain used to spell that `if (superseded)`; it now
  // feeds the same fact into the shared decision so the retire-vs-apply choice is
  // testable off the audio thread (test_volum_dsp_staging.cpp).
  RequireContains(source, "superseded = true;");
  RequireContains(source, "volum::dsp_staging::DecideLoaderResult(");
  RequireContains(source, "result.model != nullptr, superseded,");
  RequireContains(source, "LOAD FAILED");
  RequireContains(source, "(still playing ");
  // Keep every WDL/iPlug path string UTF-8 all the way to the native filesystem
  // boundary. Reconstructing with path(std::string) invokes the Windows ANSI
  // code page and can recreate the original failure under a Unicode profile.
  RequireContains(source, "mVolumRigsRoot = volum::content::PathToUtf8(root);");
  // A rigs tree without pedal captures used to fill the PRE menu with named
  // placeholders that load nothing ("Klon - Gold Horse"); users switched them on
  // and heard no change. An empty tree lists EMPTY and the custom pedals only.
  RequireDoesNotContain(source, "Gold Horse");
  RequireDoesNotContain(source, "addMockCaptures");
  RequireContains(source, "\"rigs root: \"");
  RequireContains(source, "std::filesystem::is_regular_file(volum::content::PathFromUtf8(fileToLoad)");
  RequireContains(overlay, "IrFileValidForImport(fn.Get(), why)");
  RequireDoesNotContain(source, "std::filesystem::path(fileToLoad)");
  RequireDoesNotContain(source, "std::filesystem::path(mVolumRigsRoot)");
  RequireDoesNotContain(overlay, "std::filesystem::path(fn.Get())");
  // The active footer filename is committed from mNAMPaths only after the DSP
  // staging path reports a successful model swap.
  RequireContains(source, "volum::content::PathToUtf8(volum::content::PathFromUtf8(mNAMPaths.live.Get()).filename());");
}

TEST_CASE("Keyboard and mouse toggles share one dirty-marking funnel")
{
  // Funnel B: the keyboard toggle historically skipped _VolumMarkPresetDirty
  // while the mouse chip called it. Both must now route through _VolumUserToggleParam.
  const std::string source = ReadPluginSource();

  // The shared funnel exists and marks the preset dirty.
  RequireContains(source, "bool NeuralAmpModeler::_VolumUserToggleParam(int paramIdx)");
  {
    const auto funnelPos = source.find("bool NeuralAmpModeler::_VolumUserToggleParam(int paramIdx)");
    REQUIRE(funnelPos != std::string::npos);
    const auto dirtyPos = source.find("_VolumMarkPresetDirty();", funnelPos);
    const auto endPos = source.find("\n}", funnelPos);
    REQUIRE(dirtyPos != std::string::npos);
    REQUIRE(endPos != std::string::npos);
    CHECK(dirtyPos < endPos); // dirty marked inside the funnel body
  }

  // Keyboard toggle routes through the funnel (so every keyboard-actionable
  // toggle: dual amp, COMP, PRE_NAM1/2, DELAY, REVERB now marks dirty).
  const std::string keys = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboard.inc.cpp");
  RequireContains(keys, "  _VolumUserToggleParam(paramIdx);\n");
  // The DUAL AMP button and the keyboard share one more step: both land on the same lane.
  RequireContains(keys, "  if (paramIdx == kDualAmpActive)\n  {\n    _VolumToggleDualAmp();");
  RequireContains(source, "case ClickAction::ToggleDual: _VolumToggleDualAmp(); break;");
  RequireContains(source, "const bool on = _VolumUserToggleParam(kDualAmpActive);");

  // The dead, unreachable PRE-capture keyboard cycler was removed (it had no
  // callers and wiring it needs a key-binding decision).
  RequireDoesNotContain(source, "_VolumCyclePreNamCapture");
}

TEST_CASE("Restore re-applies cached DSP gains and tone coefficients")
{
  // Funnel A: programmatic restore (preset recall / amp switch / session / DAW)
  // pushes params via SendParameterValueFromDelegate, which skips OnParamChange.
  // _VolumApplyAmpSettings must therefore re-apply every cached DSP value, or
  // OUTPUT recalled from -inf shows 0 dB on the knob but stays silent.
  const std::string source = ReadPluginSource();

  // _VolumApplyAmpSettings ends by re-applying the caches.
  RequireContains(source, "_VolumApplyDspCaches();");

  // The funnel re-applies exactly the cached set: 3 gains + 6 tone coefficients.
  RequireContains(source, "void NeuralAmpModeler::_VolumApplyDspCaches()");
  RequireContains(source, "_SetInputGain();");
  RequireContains(source, "_SetOutputGain();");
  RequireContains(source, "_SetSupportOutputGain();");
  RequireContains(source, "mToneStack->SetParam(\"bass\", GetParam(kToneBass)->Value());");
  RequireContains(source, "mToneStack->SetParam(\"middle\", GetParam(kToneMid)->Value());");
  RequireContains(source, "mToneStack->SetParam(\"treble\", GetParam(kToneTreble)->Value());");
  RequireContains(source, "mSupportToneStack->SetParam(\"bass\", GetParam(kSupportToneBass)->Value());");
  RequireContains(source, "mSupportToneStack->SetParam(\"middle\", GetParam(kSupportToneMid)->Value());");
  RequireContains(source, "mSupportToneStack->SetParam(\"treble\", GetParam(kSupportToneTreble)->Value());");
}

TEST_CASE("A custom SUPPORT partner is admitted to the audio graph")
{
  // A custom (library) SUPPORT amp has no factory index, so the selection path
  // parks kSupportAmpIdx at -1. ProcessBlock used to derive "a support amp is
  // selected" from that param alone, so runSupportModel/runDualAmp stayed false
  // and the custom dual-amp lane was silent while the UI showed it loaded.
  const std::string source = ReadPluginSource();
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");

  const auto processBlock = source.find("void NeuralAmpModeler::ProcessBlock(");
  REQUIRE(processBlock != std::string::npos);
  const std::string processBody = source.substr(processBlock, 2500);

  RequireContains(processBody, "mVolumSupportSelected.load(std::memory_order_relaxed)");
  RequireDoesNotContain(processBody, "GetParam(kSupportAmpIdx)->Int() >= 0");

  // The flag is only trustworthy if the one function that owns it maintains it on
  // every path. Two load paths (custom partner, factory amp) arm it; every exit
  // that asks the audio thread to drop the model clears it. Counting them is what
  // makes a newly added exit that forgets the flag fail here.
  auto countOf = [](const std::string& haystack, const std::string& needle) {
    size_t n = 0;
    for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + 1))
      ++n;
    return n;
  };
  const auto request = loader.find("void NeuralAmpModeler::_VolumRequestSupportModelLoad()");
  REQUIRE(request != std::string::npos);
  const std::string requestBody = loader.substr(request);

  CHECK(countOf(requestBody, "_VolumSetSupportSelected(true)") == 2);
  CHECK(countOf(requestBody, "_VolumSetSupportSelected(false)") == 5);
  CHECK(countOf(requestBody, "mShouldRemoveSupportModel.store(true)")
        == countOf(requestBody, "_VolumSetSupportSelected(false)"));
}

TEST_CASE("The audio-thread loader drain does no diagnostic-log file I/O")
{
  // _VolumDrainLoaderResults runs on the audio thread: ProcessBlock ->
  // _ApplyDSPStaging -> _VolumDrainLoaderResults. Every VOLUM_LOG entry takes a
  // mutex, stats the log file, may rename it, and opens an ofstream. Logging load
  // outcomes from the drain therefore put blocking file I/O in the realtime
  // callback on every amp, channel or cab switch - and VoLumDiagLog.h's own
  // contract says never to call it from the audio thread.
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");

  const auto drain = loader.find("void NeuralAmpModeler::_VolumDrainLoaderResults()");
  REQUIRE(drain != std::string::npos);
  const auto loaderMain = loader.find("void NeuralAmpModeler::_VolumLoaderThreadMain()");
  REQUIRE(loaderMain != std::string::npos);
  REQUIRE(drain < loaderMain); // the drain body is bounded by the next function

  const std::string drainBody = loader.substr(drain, loaderMain - drain);
  RequireDoesNotContain(drainBody, "VOLUM_LOG");
  // T1-2: a stale-rate result used to ResetAndPrewarm on this thread. The helper
  // decides RetireAndReload; the drain must not call Reset itself.
  RequireDoesNotContain(drainBody, "->Reset(");
  RequireContains(drainBody, "DecideLoaderResult");
  RequireContains(drainBody, "RetireToGraveyard");

  // The outcomes are still logged, just from the worker thread that produced them -
  // and worded for what that thread actually knows. It has read and parsed the file;
  // whether the model reaches the audio graph is decided later, in the drain, which
  // may discard it as superseded. "loaded" claimed the second thing.
  const std::string loaderBody = loader.substr(loaderMain);
  RequireContains(loaderBody, "VOLUM_LOG(\"model\"");
  RequireContains(loaderBody, "\" read \"");
  RequireContains(loaderBody, "\" load FAILED \"");
}

TEST_CASE("Audio-thread model apply retires to the graveyard and never throws")
{
  // NeuralAmpModeler cannot be constructed in this binary (iPlug). The helpers in
  // test_volum_dsp_staging.cpp and test_process_io.cpp own the behaviour, and
  // test_volum_golden_render.cpp renders through ResamplingNAM; these pins are
  // only the call sites.
  const std::string source = ReadPluginSource();
  const std::string pluginHeader = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");
  RequireContains(pluginHeader, "#include \"VoLumResamplingNam.h\"");
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumResamplingNam.h");

  const auto apply = source.find("void NeuralAmpModeler::_ApplyDSPStaging()");
  REQUIRE(apply != std::string::npos);
  const auto applyEnd = source.find("void NeuralAmpModeler::_VolumFlushDeferredIrShaping()", apply);
  REQUIRE(applyEnd != std::string::npos);
  const std::string applyBody = source.substr(apply, applyEnd - apply);
  RequireContains(applyBody, "PublishStagedModel");
  RequireContains(applyBody, "PublishPathNoAlloc(mPublishedNamPath, mPendingNamPath)");
  RequireDoesNotContain(applyBody, "CommitStagedPathOnApply(mNAMPaths)");

  // 1.3.0 hardening: IRs follow the same rules. The apply used to free the outgoing
  // convolver (`mIR = std::move(mStagedIR)`, `mIR = nullptr`) and copy or clear the
  // WDL_String paths in the callback. The helpers are unit-tested in
  // test_volum_dsp_staging.cpp; these are the call sites.
  RequireContains(applyBody, "PublishStagedModel(mIR, mStagedIR, mIrGraveyard)");
  RequireContains(applyBody, "PublishStagedModel(mSupportIR, mStagedSupportIR, mIrGraveyard)");
  RequireContains(applyBody, "RetireLiveAndStaged(mIR, mStagedIR, mIrGraveyard)");
  RequireContains(applyBody, "RetireLiveAndStaged(mSupportIR, mStagedSupportIR, mIrGraveyard)");
  RequireContains(applyBody, "PublishPathNoAlloc(mPublishedIRPath, mPendingIRPath)");
  RequireContains(applyBody, "PublishPathNoAlloc(mPublishedSupportIRPath, mPendingSupportIRPath)");
  RequireContains(applyBody, "PublishPathClearNoAlloc(mPublishedIRPath)");
  RequireContains(applyBody, "PublishPathClearNoAlloc(mPublishedSupportIRPath)");
  RequireContains(applyBody, "PublishPathClearNoAlloc(mPublishedNamPath)");
  RequireDoesNotContain(applyBody, "mIR = ");
  RequireDoesNotContain(applyBody, "mSupportIR = ");
  RequireDoesNotContain(applyBody, "mStagedIR = ");
  RequireDoesNotContain(applyBody, "mStagedSupportIR = ");
  RequireDoesNotContain(applyBody, "CommitStagedPathOnApply");
  RequireDoesNotContain(applyBody, "ClearLiveAndStagedPath");
  RequireContains(source, "mIrGraveyard.reserve(volum::dsp_staging::kDspGraveyardCapacity);");

  // OnIdle reaps both graveyards and the drained loader batches, and commits all
  // three published paths.
  const std::string reap = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumReapAudioThreadRetirees()");
  RequireContains(reap, "doomedIrs.swap(mIrGraveyard);");
  RequireContains(reap, "doomed.swap(mDspGraveyard);");
  RequireContains(reap, "doomedResults.swap(mVolumSpentLoadResults);");
  RequireContains(reap, "{mPublishedNamPath, mNAMPaths, {}}");
  RequireContains(reap, "{mPublishedIRPath, mIRPaths, {}}");
  RequireContains(reap, "{mPublishedSupportIRPath, mSupportIRPaths, {}}");
  RequireContains(MemberFnUntilNext(source, "void NeuralAmpModeler::OnIdle()"), "_VolumReapAudioThreadRetirees();");

  // _StageIR / _StageModel destroy what they replace after dropping mStagingMutex.
  const std::string stageIr = MemberFnUntilNext(source, "dsp::wav::LoadReturnCode NeuralAmpModeler::_StageIR(");
  RequireContains(stageIr, "replacedIR = volum::dsp_staging::ReplaceStaged(stagedSlot, std::move(stagedIR));");
  RequireContains(stageIr, "replacedIR = volum::dsp_staging::ReplaceStaged(stagedSlot, nullptr);");
  RequireDoesNotContain(stageIr, "stagedSlot = std::move");
  RequireDoesNotContain(stageIr, "stagedSlot = nullptr");
  RequireDoesNotContain(stageIr, "StagePathOnSuccess");
  RequireDoesNotContain(stageIr, "ClearStagedPath");
  const std::string stageModel = MemberFnUntilNext(source, "std::string NeuralAmpModeler::_StageModel(");
  RequireContains(stageModel, "replacedModel = volum::dsp_staging::ReplaceStaged(mStagedModel, nullptr);");
  RequireDoesNotContain(stageModel, "mStagedModel = nullptr");
  RequireDoesNotContain(stageModel, "StagePathOnSuccess");

  // The drained batch is handed to OnIdle, never a local that dies in the callback.
  const std::string loaderSource = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");
  const std::string drain = MemberFnUntilNext(loaderSource, "void NeuralAmpModeler::_VolumDrainLoaderResults()");
  RequireDoesNotContain(drain, "std::deque<VoLumLoadResult> results;");
  RequireContains(drain, "auto& results = mVolumDrainBatch;");
  size_t handOffs = 0;
  for (auto at = drain.find("HandOffSpentBatch("); at != std::string::npos;
       at = drain.find("HandOffSpentBatch(", at + 1))
    ++handOffs;
  CHECK(handOffs == 2); // the parked retry and the end of every drain

  // No Reset in the ResamplingNAM constructor: it prewarmed the Full slice of
  // every Lite load (behaviour pinned in test_volum_dsp_staging.cpp).
  const auto ctor = header.find("ResamplingNAM(std::unique_ptr<nam::DSP> encapsulated");
  REQUIRE(ctor != std::string::npos);
  const auto ctorEnd = header.find("~ResamplingNAM()", ctor);
  REQUIRE(ctorEnd != std::string::npos);
  RequireDoesNotContain(header.substr(ctor, ctorEnd - ctor), "Reset(");

  const auto process = header.find("void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int num_frames)");
  REQUIRE(process != std::string::npos);
  const auto processEnd =
    header.find("void process(NAM_SAMPLE* input, NAM_SAMPLE* output, const int num_frames)", process);
  REQUIRE(processEnd != std::string::npos);
  const std::string processBody = header.substr(process, processEnd - process);
  RequireContains(processBody, "ProcessNamInChunks");
  RequireDoesNotContain(processBody, "throw std::runtime_error");

  // Every NAM Reset goes through NamResetBlockSize. The 8192 scratch reserve on
  // a NAM is the 1.3.0 crackle (see test_volum_realtime_budget.cpp).
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");
  RequireDoesNotContain(loader, "ReservedAudioBlockSize");
  RequireContains(loader, "request.blockSize = volum::dsp_staging::NamResetBlockSize(GetBlockSize());");
  RequireContains(source, "_ResetModelAndIR(sampleRate, volum::dsp_staging::NamResetBlockSize(maxBlockSize));");
  RequireContains(source, "temp->Reset(GetSampleRate(), volum::dsp_staging::NamResetBlockSize(GetBlockSize()));");
}

TEST_CASE("Closing the editor deactivates the tuner so the instance cannot stay muted")
{
  // An active tuner memsets every output channel (silenceForTuner in
  // ProcessBlock). mTunerDSP is a plugin member, so it outlives the editor, and
  // the only two places that can clear it -- the tuner toggle and the tuner
  // control's dismiss action -- both require an editor. Closing the plugin window
  // with the tuner open therefore silenced the instance for good, invisibly: the
  // editor is rebuilt with the tuner hidden, so reopening showed a normal UI over
  // a dead signal path. The metronome click is the sibling: same editor-owned
  // DSP, same OnUIClose, one helper so the second copy cannot be forgotten.
  const std::string source = ReadPluginSource();

  const auto onUIClose = source.find("void NeuralAmpModeler::OnUIClose()");
  REQUIRE(onUIClose != std::string::npos);
  const auto body = source.substr(onUIClose, 900);

  RequireContains(body, "HaltEditorOwnedOverlayDsp(");
  RequireContains(body, "mTunerDSP");
  RequireContains(body, "mMetronomeDSP");

  // Pin the two facts that make the above load-bearing, so this test keeps
  // failing for the right reason if either moves.
  RequireContains(source, "processingPlan.silenceForTuner");
  RequireContains(source, "mTunerDSP.IsActive()");
}

TEST_CASE("Keyboard Dual Amp focus commits through the shared cab-row helper")
{
  // Tab and the Dual-on key used to assign mVolumDualAmpFocusedSupport
  // and rebuild layout without re-deriving the shared cab row. Knobs followed the
  // new lane; a cab click then wrote that lane using the other lane's names.
  const std::string keyboard = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboard.inc.cpp");

  const std::string cycle = MemberFnUntilNext(keyboard, "bool NeuralAmpModeler::_CycleVoLumKeyboardTarget(");
  RequireContains(cycle, "volum::dualamp::CommitFocus(");
  RequireContains(cycle, "volum::dualamp::ApplyFocusCommit(");
  RequireContains(cycle, "_VolumApplyFocusedLaneCabs();");

  const std::string section = MemberFnUntilNext(keyboard, "bool NeuralAmpModeler::_SwitchVoLumKeyboardSection(");
  // 1, 2 and 3 move the keyboard, not the lane: the strip shows SUPPORT all the time, and
  // going back to MAIN unasked handed the next star to the wrong amp.
  RequireDoesNotContain(section, "mVolumDualAmpFocusedSupport");

  const std::string toggle = MemberFnUntilNext(keyboard, "bool NeuralAmpModeler::_ToggleVoLumKeyboardTarget(");
  RequireContains(toggle, "_VolumToggleDualAmp();"); // the button's own path
}

TEST_CASE("Dual Amp with a remembered partner edits SUPPORT, so the next star never replaces MAIN")
{
  // Round 3: an amp that remembered its partner came back with MAIN in the hand, because only
  // an empty lane waited for the next star. Pressing DUAL AMP and clicking a star, the way it
  // works without a partner, then replaced the MAIN amp.
  const std::string line = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNightAtlasLine.inc.cpp");
  const std::string toggle = MemberFnUntilNext(line, "void NeuralAmpModeler::_VolumToggleDualAmp(");
  RequireContains(toggle, "const bool on = _VolumUserToggleParam(kDualAmpActive);");
  RequireContains(toggle, "CommitFocus(mVolumDualAmpFocusedSupport, on, _VolumHasSupportAmp());");
  RequireContains(toggle, "_VolumApplyFocusedLaneCabs();");
  // Every switch for it takes this path.
  CHECK(line.find("case ClickAction::ToggleDual: _VolumToggleDualAmp(); break;") != std::string::npos);

  // What the player gets, from the pure rules the plugin asks: on, then a star.
  for (const bool remembered : {false, true})
  {
    CAPTURE(remembered);
    const auto commit = volum::dualamp::CommitFocus(false, /*on=*/true, remembered);
    volum::atlas::MapView view;
    view.dual = true;
    view.main = 3;
    view.support = remembered ? 7 : volum::atlas::kNoStar;
    view.supportFocused = commit.supportFocused;
    view.pickingSupport = !remembered;
    CHECK(volum::atlas::ClickMeans(view, view.Focus(), 9) == volum::atlas::StarClick::Pick);
    CHECK((view.supportFocused || view.pickingSupport)); // so the star goes to SUPPORT
  }
  CHECK_FALSE(volum::dualamp::CommitFocus(true, /*on=*/false, true).supportFocused); // off: MAIN
}

TEST_CASE("Custom sidebar selection re-derives the focused lane's cab row")
{
  // _VolumApplyAmpSettings claims every caller ends in _VolumApplyFocusedLaneCabs.
  // The custom sidebar path called _VolumApplyCustomMainCabs(Y) with MAIN, so a
  // SUPPORT-focused click left the previous partner's names on the shared row.
  const std::string select = MemberFnUntilNext(ReadPluginSource(), "void NeuralAmpModeler::_VolumSelectCustomAmp(");
  RequireContains(select, "_VolumApplyCustomMainCabs(customIdx);");

  // The headless early-return also calls ApplyCustomMainCabs (routing only, no paint).
  // The focused-lane rederive has to run on the UI path after that return, or a
  // SUPPORT-focused sidebar click still leaves the previous partner on the row.
  const auto noUi = select.find("if (!pGfx)");
  REQUIRE(noUi != std::string::npos);
  const auto noUiReturn = select.find("return;", noUi);
  REQUIRE(noUiReturn != std::string::npos);
  REQUIRE(select.find("_VolumApplyFocusedLaneCabs();", noUiReturn) != std::string::npos);
}

TEST_CASE("Custom lane routing commits with the editor closed")
{
  // With no editor, a MIDI Sound recall of a custom amp (and a preset recall or a
  // host session restore) left mVolumCustomMainSlot/Channel at DIRECT / 1: both
  // appliers returned on a null GetUI() ahead of the routing write, so the loader
  // staged the wrong capture or none. The plugin class is not linked into this
  // binary and the plan is covered in test_volum_ui_sync_plan.cpp, so this pins
  // that nothing editor-gated stands between the plan and the routing write.
  const std::string source = ReadPluginSource();
  const std::string cabs = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyCustomMainCabs(");
  RequireDoesNotContain(cabs, "GetUI()");
  RequireDoesNotContain(cabs, "return;");
  RequireContains(cabs, "_VolumApplyUiSyncPlan(");

  const std::string apply = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyUiSyncPlan(");
  const auto commit = apply.find("mVolumCustomMainSlot = plan.customSlot;");
  REQUIRE(commit != std::string::npos);
  const auto factoryExit = apply.find("if (plan.sidebarCustomIdx < 0)");
  REQUIRE(factoryExit != std::string::npos);
  REQUIRE(factoryExit < commit);
  const std::string beforeCommit = apply.substr(0, commit);
  INFO("the factory-lane exit must be the only return ahead of the routing write");
  CHECK(beforeCommit.find("return;") == beforeCommit.find("return;", factoryExit));
  RequireContains(apply.substr(commit), "mVolumNeedsLoad.store(true);");
}

TEST_CASE("Clicks on the amp strip's lanes ask the shared Dual Amp click protocol")
{
  // The protocol itself, including the empty-lane behaviour that #29 was about,
  // is covered in test_volum_dual_amp_input.cpp. This only pins that the plugin
  // asks and carries out every answer: a correct protocol nobody calls is how that
  // bug shipped.
  const std::string source = ReadPluginSource();
  const std::string body = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumClickAmpLane(");
  RequireContains(body, "volum::dualamp::DecideHeroClick(state, dualChip, supportHalf)");
  for (const char* action : {"ToggleDual", "FocusMain", "FocusSupport", "OpenPicker", "DismissPicker"})
    RequireContains(body, (std::string("ClickAction::") + action + ":").c_str());

  // Both platforms deliver the second click of a fast double-click as OnMouseDblClick,
  // so a two-click protocol is unreachable without the replay. A double-click whose
  // first press closed a dropdown does not replay.
  const std::string strip = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpStrip.h");
  const std::string replay =
    InlineMember(strip, "  void OnMouseDblClick(float x, float y, const IMouseMod& mod) override\n");
  RequireContains(replay, "if (mSecondPress.Take())");
  RequireContains(replay, "OnMouseDown(x, y, mod);");
  RequireContains(strip, "mView->hooks.ampClick(true, false, ");
  RequireContains(strip, "mView->hooks.ampClick(false, false, ");
  RequireContains(strip, "mView->hooks.ampClick(false, true, ");
}

TEST_CASE("Polarity writes the active scene, not the parked factory slot")
{
  // While a custom MAIN is focused, mVolumAmpIdx still names the parked factory
  // amp. The glyph and Dual-on heal used to write that slot; returning to the
  // factory amp restored a polarity it never had. The save path already writes
  // _VolumActiveScene().
  const std::string source = ReadPluginSource();
  RequireContains(source, "_VolumActiveScene().supportPolarityInvert");
  RequireDoesNotContain(source, "mVolumAmpSettings[mVolumAmpIdx].supportPolarityInvert");
}

TEST_CASE("tier2a ProcessBlock keeps denormals off through the safety clip")
{
  const std::string source = ReadPluginSource();
  const auto pb = source.find("void NeuralAmpModeler::ProcessBlock(");
  REQUIRE(pb != std::string::npos);
  const auto end = source.find("void NeuralAmpModeler::OnReset()", pb);
  REQUIRE(end != std::string::npos);
  const std::string body = source.substr(pb, end - pb);
  const auto safety = body.rfind("SoftSafetyClip");
  const auto restore = body.rfind("feupdateenv");
  REQUIRE(safety != std::string::npos);
  REQUIRE(restore != std::string::npos);
  CHECK(restore > safety);
}

TEST_CASE("tier2a tuner mute leaves the metronome click on the bus")
{
  const std::string source = ReadPluginSource();
  const auto pb = source.find("void NeuralAmpModeler::ProcessBlock(");
  REQUIRE(pb != std::string::npos);
  const auto end = source.find("void NeuralAmpModeler::OnReset()", pb);
  REQUIRE(end != std::string::npos);
  const std::string body = source.substr(pb, end - pb);
  const auto tuner = body.find("silenceForTuner");
  const auto metro = body.find("mMetronomeDSP.Process");
  REQUIRE(tuner != std::string::npos);
  REQUIRE(metro != std::string::npos);
  CHECK(tuner < metro);
}

TEST_CASE("tier2a PRE pitch and compressor reset on the bypass edge")
{
  const std::string source = ReadPluginSource();
  const auto pre = source.find("NeuralAmpModeler::_VolumProcessPreChain(");
  REQUIRE(pre != std::string::npos);
  const auto end = source.find("NeuralAmpModeler::_VolumProcessMainAmpChain(", pre);
  REQUIRE(end != std::string::npos);
  const std::string body = source.substr(pre, end - pre);
  RequireContains(body, "mPitch.Reset()");
  RequireContains(body, "mPreCompressor.Reset()");
}

TEST_CASE("tier2a model apply latches latency instead of updating it on the audio thread")
{
  const std::string source = ReadPluginSource();
  const auto apply = source.find("void NeuralAmpModeler::_ApplyDSPStaging()");
  REQUIRE(apply != std::string::npos);
  const auto end = source.find("void NeuralAmpModeler::_VolumFlushDeferredIrShaping()", apply);
  REQUIRE(end != std::string::npos);
  const std::string body = source.substr(apply, end - apply);
  RequireDoesNotContain(body, "_UpdateLatency()");
  RequireContains(body, "_VolumPublishLiveLatency();");
}

TEST_CASE("F-40 OnParamChange only latches main-thread layout and support work")
{
  const std::string source = ReadPluginSource();
  const std::string body = MemberFnUntilNext(
    source, "void NeuralAmpModeler::OnParamChange(int paramIdx, EParamSource source, int sampleOffset)");

  RequireDoesNotContain(body, "_UpdateVoLumLayout(");
  RequireDoesNotContain(body, "_VolumRefreshSupportChannels(");
  RequireDoesNotContain(body, "SendParameterValueFromDelegate(");
  RequireContains(body, "mVolumDualAmpParamDirty.store(true");
  RequireContains(body, "mVolumSupportChannelsDirty.store(true");

  const std::string idle = MemberFnUntilNext(source, "void NeuralAmpModeler::OnIdle()");
  RequireContains(idle, "_VolumApplyPendingDualAmpChange();");
  RequireContains(idle, "_VolumRefreshSupportChannels();");
}

TEST_CASE("tier2a loader drain does not block on the loader mutex")
{
  const std::string loader = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLoader.inc.cpp");
  const auto drain = loader.find("void NeuralAmpModeler::_VolumDrainLoaderResults()");
  REQUIRE(drain != std::string::npos);
  const auto next = loader.find("void NeuralAmpModeler::_VolumLoaderThreadMain()", drain);
  REQUIRE(next != std::string::npos);
  const std::string body = loader.substr(drain, next - drain);
  RequireContains(body, "try_to_lock");
  RequireContains(body, "superseded = true;");
  RequireDoesNotContain(body, "lock_guard<std::mutex> lock(mVolumLoaderMutex)");
}

TEST_CASE("tier2a OnReset reserves the dual-amp latency line")
{
  const std::string source = ReadPluginSource();
  const auto reset = source.find("void NeuralAmpModeler::OnReset()");
  REQUIRE(reset != std::string::npos);
  const auto end = source.find("void NeuralAmpModeler::ProcessMidiMsg(", reset);
  REQUIRE(end != std::string::npos);
  const std::string body = source.substr(reset, end - reset);
  RequireContains(body, "mDualMainLatencyDelay.Reserve(");
  RequireContains(body, "mDualSupportLatencyDelay.Reserve(");
}

TEST_CASE("tier2b a missing IR id is cleared on the scene that recalled it")
{
  const std::string source = ReadPluginSource();
  const std::string body = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyActiveIr(");
  const auto missing = body.find("if (idx < 0)");
  REQUIRE(missing != std::string::npos);
  const std::string branch = body.substr(missing);
  RequireContains(branch, "_VolumActiveScene().activeIrId.clear();");
  RequireContains(branch, "_VolumActiveScene().supportActiveIrId.clear();");
}

TEST_CASE("tier2b sidebar delete tells the user when the library write fails")
{
  const std::string build = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNightAtlasMap.inc.cpp");
  const auto fail = build.find("if (volum::custom::Store().TakeWriteFailure())");
  REQUIRE(fail != std::string::npos);
  const std::string branch = build.substr(fail, 700);
  RequireContains(branch, "_ShowMessageBox(");
  RequireContains(branch, "Your library could not be saved - this change will be lost.");
}

TEST_CASE("tier2b opening the window shows a corrupt-library recovery")
{
  const std::string source = ReadPluginSource();
  const auto open = source.find("void NeuralAmpModeler::OnUIOpen()");
  REQUIRE(open != std::string::npos);
  const auto end = source.find("void NeuralAmpModeler::", open + 10);
  REQUIRE(end != std::string::npos);
  const std::string body = source.substr(open, end - open);
  RequireContains(body, "TakeCorruptRecoveryNotice()");
  RequireContains(body, "mVolumPendingLibraryNotice = std::move(notice);");
  // OnUIOpen runs before the standalone window is shown; the box appeared alone.
  RequireDoesNotContain(body, "_ShowMessageBox(");

  const std::string idle = MemberFnUntilNext(source, "void NeuralAmpModeler::OnIdle()");
  const auto take = idle.find("std::move(mVolumPendingLibraryNotice)");
  REQUIRE(take != std::string::npos);
  const auto show = idle.find("_ShowMessageBox(gfx, notice.c_str(), \"VoLum\", EMsgBoxType::kMB_OK)", take);
  REQUIRE(show != std::string::npos);
  CHECK(idle.find("mVolumPendingLibraryNotice.clear();", take) < show);
}

TEST_CASE("tier2b preset rename uniqueness uses this overlay's owner")
{
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  const auto start = overlay.find("bool NameTaken(");
  REQUIRE(start != std::string::npos);
  const auto end = overlay.find("void SetNameError(", start);
  REQUIRE(end != std::string::npos);
  const std::string body = overlay.substr(start, end - start);
  RequireContains(body, "PresetsForOwner(PresetOwnerKey())");
  RequireDoesNotContain(body, "PresetNameExists");
}

TEST_CASE("tier2b editing an amp queues a delete for a capture the edit dropped")
{
  const std::string api = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomContentApi.h");
  const auto start = api.find("inline int UpdateCustomAmp(");
  REQUIRE(start != std::string::npos);
  const auto end = api.find("inline int AddCustomAmp(", start);
  REQUIRE(end != std::string::npos);
  const std::string body = api.substr(start, end - start);
  RequireContains(body, "QueueStoredFileDelete(oldFile.storedPath)");
}

TEST_CASE("tier2c a plugin import preview names the MIDI map replace")
{
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackOverlay.h");
  const auto start = overlay.find("if (preview.writesSettings)");
  REQUIRE(start != std::string::npos);
  const std::string body = overlay.substr(start, 900);
  RequireContains(body, "preview.replacesMidiSoundMap");
  RequireContains(body, "\"MIDI slots\"");
}

TEST_CASE("F-89 a committed Pack import rebuilds the map's custom amps")
{
  // The map keeps its own copy of each custom amp's name and art. An import that
  // replaces an amp under the same id changes neither the id nor the index, so nothing
  // else rebuilds them: the old name and art stayed.
  const std::string actions = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackActions.inc.cpp");
  const auto start = actions.find("volum::pack::ApplyPack(store, pack, verb");
  REQUIRE(start != std::string::npos);
  const auto end = actions.find("return {};", start);
  REQUIRE(end != std::string::npos);
  const std::string body = actions.substr(start, end - start);
  const auto committed = body.find("if (result.libraryCommitted)");
  const auto failed = body.find("if (!result.ok)");
  REQUIRE(committed != std::string::npos);
  CHECK(committed < failed);
  RequireContains(body.substr(committed, failed - committed), "_VolumRefreshCustomAmpSidebar();");

  const auto helper = actions.find("void NeuralAmpModeler::_VolumRefreshCustomAmpSidebar()");
  REQUIRE(helper != std::string::npos);
  const std::string helperBody = actions.substr(helper, 1800);
  RequireContains(helperBody, "GetControlWithTag(kCtrlTagVoLumAtlasMap)");
  RequireContains(helperBody, "SetCustomAmps(");
  RequireContains(helperBody, "volum::custom::MockCustomAmps(), volum::custom::MockCustomAmpArts()");
  RequireContains(helperBody, "_VolumRefreshBuildView();");
}
TEST_CASE("F-31 applying a scene heals a custom SUPPORT partner that is gone before the Dual params are set")
{
  const std::string scene = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsScene.inc.cpp");
  const auto heal = scene.find("volum::content::DropSupportPartner(s, orphan);");
  const auto dualParam = scene.find("setParam(kDualAmpActive, s.dualAmpActive ? 1.0 : 0.0);");
  REQUIRE(heal != std::string::npos);
  REQUIRE(dualParam != std::string::npos);
  CHECK(heal < dualParam);
}
TEST_CASE("tier2c a committed library reloads when the settings write fails")
{
  const std::string actions = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackActions.inc.cpp");
  const auto start = actions.find("volum::pack::ApplyPack(store, pack, verb");
  REQUIRE(start != std::string::npos);
  const auto end = actions.find("return {};", start);
  REQUIRE(end != std::string::npos);
  const std::string body = actions.substr(start, end - start);
  const auto committed = body.find("if (result.libraryCommitted)");
  const auto failed = body.find("if (!result.ok)");
  REQUIRE(committed != std::string::npos);
  REQUIRE(failed != std::string::npos);
  CHECK(committed < failed);
  const std::string beforeError = body.substr(committed, failed - committed);
  RequireContains(beforeError, "_VolumReloadReplacedLibraryIds(result.replacedIds)");
}

TEST_CASE("tier2d the PLAY rail accepts a drop on Add and in the row gap")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const auto drop = play.find("void UpdateDropTarget(");
  REQUIRE(drop != std::string::npos);
  const auto end = play.find("void CommitRailDrop(", drop);
  REQUIRE(end != std::string::npos);
  const std::string body = play.substr(drop, end - drop);
  RequireContains(body, "row == kHoverAdd");
  RequireContains(body, "within >= kRowH");
}

TEST_CASE("tier2d PLAY plates commit on mouse-up and a drag still reorders")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const auto up = play.find("void OnMouseUp(");
  REQUIRE(up != std::string::npos);
  const auto end = play.find("void OnMouseDblClick(", up);
  REQUIRE(end != std::string::npos);
  const std::string body = play.substr(up, end - up);
  const auto drag = body.find("if (wasDrag)");
  const auto clear = body.find("kPressClear");
  REQUIRE(drag != std::string::npos);
  REQUIRE(clear != std::string::npos);
  CHECK(drag < clear);
  RequireContains(body, "CommitRailDrop(pressSlot, x, y)");
}

TEST_CASE("tier2d PLAY SetData follows the pressed Sound and OnMouseOut cancels the gesture")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const auto data = play.find("void SetData(");
  REQUIRE(data != std::string::npos);
  const auto dataEnd = play.find("void OnRescale()", data);
  REQUIRE(dataEnd != std::string::npos);
  const std::string setBody = play.substr(data, dataEnd - data);
  RequireContains(setBody, "mSlots[static_cast<size_t>(i)].slot == mPressSlot");
  const auto surface = play.find("class VoLumPlaySurfaceControl");
  REQUIRE(surface != std::string::npos);
  const auto out = play.find("void OnMouseOut() override", surface);
  REQUIRE(out != std::string::npos);
  const std::string outBody = play.substr(out, 400);
  RequireContains(outBody, "mDragging = false");
  RequireContains(outBody, "mPressSlot = -1");
}

TEST_CASE("tier2d a full PLAY map opens the replace picker instead of doing nothing")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  RequireContains(play, "FirstFreeSlot() >= 0");
  RequireContains(play, "void OpenReplacePicker()");
  RequireContains(runtime, "OpenReplacePicker()");
}

TEST_CASE("tier2e Calibrated n/a disables that radio state")
{
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const auto start = controls.find("void SetCalibratedDisable(");
  REQUIRE(start != std::string::npos);
  const auto end = controls.find("void OnMouseDown(", start);
  REQUIRE(end != std::string::npos);
  const std::string body = controls.substr(start, end - start);
  RequireContains(body, "SetStateDisabled(2, disable)");
  // A bare Resize leaves Raw/Normalized holding garbage and the radio stuck.
  RequireContains(body, "EnsureRadioDisabledStates(mDisabledState, mNumStates)");
  RequireDoesNotContain(body, "mDisabledState.Resize(");
  const std::string click = controls.substr(end, 280);
  RequireContains(click, "GetStateDisabled(index)");
}

TEST_CASE("tier2e the disabled dBu field draws through the grey blend")
{
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const auto start = controls.find("class InputLevelControl");
  REQUIRE(start != std::string::npos);
  const std::string body = controls.substr(start, 900);
  RequireContains(body, "g.FillRect(VoLumColors::HERO_BG, mRECT, &mBlend)");
}

TEST_CASE("tier2e an empty MIDI map does not teach drag or clear")
{
  // The drag / clear lines are the default; an empty map swaps them for the one
  // thing that can happen next.
  const std::string view = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitchDraw.h");
  const auto drag = view.find("Drag onto another to swap. The cross clears.");
  REQUIRE(drag != std::string::npos);
  const auto empty = view.find("else if (mSlots.empty())", drag);
  REQUIRE(empty != std::string::npos);
  CHECK(empty - drag < 900);
  const auto emptyLine = view.find("Click a switch to give its program number a Sound.", empty);
  REQUIRE(emptyLine != std::string::npos);
  CHECK(emptyLine - empty < 200);
  // No cross to hit on an empty switch.
  RequireContains(view, "if (tileHover && assigned)");
}

TEST_CASE("tier2e Manage in a menu is teal and a clipped Manage row has no hotspot")
{
  const std::string menu = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumListMenu.h");
  const auto draw = menu.find("const IColor col");
  REQUIRE(draw != std::string::npos);
  const std::string col = menu.substr(draw, 240);
  RequireContains(col, "r.action ? VoLumColors::TEAL");
  RequireDoesNotContain(col, "kManage");
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  const auto manage = overlay.find("void DrawManage(");
  REQUIRE(manage != std::string::npos);
  const auto clamp = overlay.find("void ClampManageScroll(", manage);
  REQUIRE(clamp != std::string::npos);
  const std::string body = overlay.substr(manage, clamp - manage);
  RequireContains(body, "const bool rowVisible");
  const auto rename = overlay.find("case TextTarget::RenameItem:");
  REQUIRE(rename != std::string::npos);
  RequireContains(overlay.substr(rename, 700), "Enter a name.");
  const auto visible = body.find("const bool rowVisible");
  const auto hotspot = body.find("AddHotspot(row,", visible);
  REQUIRE(hotspot != std::string::npos);
  CHECK(body.find("if (rowVisible)", visible) < hotspot);
}

TEST_CASE("tier2e a failed update check does not stamp the 24 hour clock")
{
  const std::string inc = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumUpdateCheck.inc.cpp");
  const auto thread = inc.find("std::thread([result");
  REQUIRE(thread != std::string::npos);
  const auto get = inc.find("VolumHttpGetString", thread);
  REQUIRE(get != std::string::npos);
  const std::string before = inc.substr(thread, get - thread);
  CHECK(before.find("lastCheckUtc") == std::string::npos);
  RequireContains(inc, "CheckFailureNotice()");
}

TEST_CASE("tier2f chorus last-knob memory is inside the target array")
{
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");
  RequireContains(header, "std::array<int, 10> mVolumLastKeyboardKnobByTarget");
  const std::string keyboard = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboard.inc.cpp");
  const auto read = keyboard.find("int NeuralAmpModeler::_RememberedVoLumKeyboardKnobForFocus()");
  REQUIRE(read != std::string::npos);
  const std::string body = keyboard.substr(read, 500);
  RequireContains(body, "target < static_cast<int>(mVolumLastKeyboardKnobByTarget.size())");
}

TEST_CASE("tier2f keyboard POST lands on the same first pedal as the header")
{
  const std::string keyboard = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboard.inc.cpp");
  const auto post = keyboard.find("case EVoLumSection::POST:");
  REQUIRE(post != std::string::npos);
  const std::string body = keyboard.substr(post, 700);
  RequireContains(body, "kChorusActive");
  RequireContains(body, "EVoLumEffectFocus::CHORUS");
  CHECK(body.find("kChorusActive") < body.find("kDelayActive"));
}

TEST_CASE("tier2f post lock chrome includes chorus and tremolo")
{
  const std::string cpp = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  const auto start = cpp.find("bool IsPostBlockParam(");
  REQUIRE(start != std::string::npos);
  const auto end = cpp.find("void NeuralAmpModeler::_VolumRefreshPrePostLockChrome", start);
  REQUIRE(end != std::string::npos);
  const std::string body = cpp.substr(start, end - start);
  RequireContains(body, "kChorusRate");
  RequireContains(body, "kTremoloRate");
  RequireContains(body, "kDelaySync");
  RequireContains(body, "kDelayDivision");
}


TEST_CASE("tier2f MAIN cab fallback does not paint the row while SUPPORT is focused")
{
  const std::string rig = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSceneRig.inc.cpp");
  const auto start = rig.find("void NeuralAmpModeler::_VolumFallbackToAvailableCab()");
  REQUIRE(start != std::string::npos);
  const std::string body = rig.substr(start, 2200);
  RequireContains(body, "row && !_VolumSupportFocused()");
}

TEST_CASE("IR import and delete fixes are wired into their UI paths")
{
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  const auto validate = overlay.find("IrFileValidForImport");
  const auto copy = overlay.find("ImportFileCopy", validate);
  REQUIRE(validate != std::string::npos);
  REQUIRE(copy != std::string::npos);
  CHECK(validate < copy); // malformed files never enter the owned library

  const std::string dialog = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumConfirmDialog.h");
  // The message is only ever drawn as the lines the clamped wrap returns, one
  // DrawText each. Drawing mMessage itself (one clipped line) is the regression.
  RequireContains(dialog, "volum::textfit::WrapWordsClamped(mMessage");
  RequireContains(dialog, "for (const auto& line : lines)");
  RequireContains(dialog, "g.DrawText(messageText, line.c_str()");
  RequireDoesNotContain(dialog, "mMessage.c_str()");

  const std::string rig = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumRigRepair.inc.cpp");
  RequireContains(rig, "_VolumFallbackToAvailableCab();");
  RequireDoesNotContain(rig, "_VolumClearIR(false, true);");
  RequireContains(rig, "_VolumFallbackSupportToAvailableCab(/*deferToCabSwap=*/true);");
  RequireDoesNotContain(rig, "_VolumClearIR(true, true);");
  // Both plan paths take their labels from the one builder; the label behaviour
  // itself is covered by PlanDelete tests in test_volum_rig_repair.cpp.
  RequireContains(rig, "const volum::rig::RigLabels labels = _VolumRigLabels();");
}

TEST_CASE("Manage > Add never skips a file for a name clash, only an identical one")
{
  // Two long IRs that differ only in a trailing number used to be cut to the same
  // 24-character prefix, and the second was skipped as "already exists".
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  const auto start = overlay.find("void StartImport()");
  REQUIRE(start != std::string::npos);
  const auto end = overlay.find("volum::custom::CustomAmp NewBuilderAmp(", start);
  REQUIRE(end != std::string::npos);
  const std::string body = overlay.substr(start, end - start);
  RequireContains(body, "volum::custom::UniqueImportName(");
  RequireContains(body, "IdenticalLibraryItemName(fn.Get())");
  RequireContains(body, "volum::custom::ImportOutcomeSummary(renamed, duplicates)");
  RequireDoesNotContain(body, "ClampName(BaseName(");
  RequireDoesNotContain(body, "already exists - skipped");
  // The identity check runs before anything is copied into the owned library.
  CHECK(body.find("IdenticalLibraryItemName(fn.Get())") < body.find("ImportFileCopy"));

  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSpeakerRow.h");
  RequireContains(row, "volum::custom::IrChipLabel(mIrName)");
}

TEST_CASE("F-76 SUPPORT IR fallback lands on a real cab and is shared with reconcile")
{
  const std::string rig = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSceneRig.inc.cpp");
  const auto at = rig.find("void NeuralAmpModeler::_VolumFallbackSupportToAvailableCab(bool deferToCabSwap)");
  REQUIRE(at != std::string::npos);
  const std::string body = rig.substr(at);
  RequireContains(body, "_VolumClearIR(true, deferToCabSwap);");
  RequireContains(body, "volum::custom::StockCabFallback(amp, mVolumCustomSupportChannel)");
  RequireContains(body, "GetParam(kSupportSpeakerIdx)->Set(1.0); // first baked cab");
  // The sibling-delete reconcile uses the same fallback, not its own copy.
  RequireContains(rig, "_VolumFallbackSupportToAvailableCab(/*deferToCabSwap=*/true);");
}
TEST_CASE("tier2f SUPPORT identity follows the custom amp id")
{
  const std::string menus = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpMenus.inc.cpp");
  const auto start = menus.find("void NeuralAmpModeler::_VolumRebindCustomSupportIdx()");
  REQUIRE(start != std::string::npos);
  const std::string body = menus.substr(start, 400);
  RequireContains(body, "supportCustomId");
  RequireContains(body, "CustomAmpIndexById(id)");
  const std::string cpp = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  const auto idle = cpp.find("void NeuralAmpModeler::OnIdle()");
  REQUIRE(idle != std::string::npos);
  RequireContains(cpp.substr(idle, 800), "_VolumRebindCustomSupportIdx()");
}

TEST_CASE("tier2h host undo refreshes the unsaved flag and Enter confirms off the dialog")
{
  const std::string source = ReadPluginSource();
  const auto ui = source.find("void NeuralAmpModeler::OnParamChangeUI");
  REQUIRE(ui != std::string::npos);
  const auto modeCase = source.find("case kDelayMode:", ui);
  REQUIRE(modeCase != std::string::npos);
  CHECK(source.substr(ui, modeCase - ui).find("_VolumRecomputePresetDirty") == std::string::npos);
  const auto recompute = source.find("_VolumRecomputePresetDirty()", modeCase);
  REQUIRE(recompute != std::string::npos);
  RequireContains(source.substr(recompute - 220, 260), "source == EParamSource::kUI || source == EParamSource::kHost");

  const std::string keys = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboardModel.h");
  RequireContains(keys, "return KeyConsumer::ConfirmEnter;");
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto enter = layout.find("case KeyConsumer::ConfirmEnter:");
  REQUIRE(enter != std::string::npos);
  RequireContains(layout.substr(enter, 280), "confirm->OnKeyDown(0.f, 0.f, key);");

  const std::string menus = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpMenus.inc.cpp");
  const auto pick = menus.find("void NeuralAmpModeler::_VolumSetSupportCustom");
  REQUIRE(pick != std::string::npos);
  const std::string pickBody = menus.substr(pick, 1600);
  RequireContains(pickBody, "CaptureSelectionOrDefault(amp, s, c)");
  RequireDoesNotContain(pickBody, "if (volum::content::DefaultCaptureSelection(amp, s, c))");
}

TEST_CASE("tier2h macOS alert swap matches the panel and WinMM drops a status-less byte")
{
  const std::string mac = ReadText(RepoRoot() / "iPlug2" / "IGraphics" / "Platforms" / "IGraphicsMac.mm");
  const auto panel = mac.find("EMsgBoxResult IGraphicsMac::ShowMessageBox");
  REQUIRE(panel != std::string::npos);
  RequireContains(mac.substr(panel, 1600), "NSRunAlertPanel(msg, @\"%@\", @\"OK\"");
  const std::string plugin = ReadPluginSource();
  RequireContains(plugin, "return pGraphics->ShowMessageBox(caption, str, type);");

  const std::string rtmidi = ReadText(RepoRoot() / "iPlug2" / "Dependencies" / "IPlug" / "RTMidi" / "RtMidi.cpp");
  const auto winmm = rtmidi.find("if ( inputStatus == MIM_DATA )");
  REQUIRE(winmm != std::string::npos);
  RequireContains(rtmidi.substr(winmm, 400), "if ( !(status & 0x80) ) return;");
}

TEST_CASE("tier2g the settings reader is the block readers and chorus has no private restore flag")
{
  const std::string io = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumUserSettingsIO.h");
  const auto from = io.find("inline void VolumUserSettingsFromJson(");
  REQUIRE(from != std::string::npos);
  const std::string body = io.substr(from, 8000);
  RequireContains(body, "ReadAmpCoreBlock(a, s)");
  RequireContains(body, "PreBlockFromJson(a, s, &preHealed)");
  RequireContains(body, "PostBlockFromJson(a, s)");
  RequireContains(body, "ReadDualAmpUserSettings(a, s, ampCount)");
  RequireDoesNotContain(body, "loadBool(a, \"postChorusActive\"");
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");
  RequireDoesNotContain(header, "mVolumChorusRestoreInProgress");
  const std::string tail = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumChunkIdTail.h");
  RequireContains(tail, "double octDown = 0.8");
  const std::string repair = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumRigRepair.inc.cpp");
  const auto plan = repair.find("SiblingDeletedAmpNeedsRepair(ampGone(rig.mainCustomAmpId))");
  const auto support = repair.find("SiblingDeletedAmpNeedsRepair(ampGone(rig.supportCustomAmpId))", plan);
  REQUIRE(plan != std::string::npos);
  REQUIRE(support != std::string::npos);
}

namespace
{
// Every \u / \U escape inside a narrow ("...") string literal, outside comments.
std::vector<std::string> NarrowLiteralUnicodeEscapes(const std::string& text)
{
  std::vector<std::string> hits;
  bool inBlockComment = false;
  size_t lineNo = 1;
  for (size_t i = 0; i < text.size(); ++i)
  {
    const char c = text[i];
    const char next = i + 1 < text.size() ? text[i + 1] : '\0';
    if (c == '\n')
    {
      ++lineNo;
      continue;
    }
    if (inBlockComment)
    {
      if (c == '*' && next == '/')
      {
        inBlockComment = false;
        ++i;
      }
      continue;
    }
    if (c == '/' && next == '/')
    {
      while (i < text.size() && text[i] != '\n')
        ++i;
      --i;
      continue;
    }
    if (c == '/' && next == '*')
    {
      inBlockComment = true;
      ++i;
      continue;
    }
    if (c == '\'')
    {
      for (++i; i < text.size() && text[i] != '\'' && text[i] != '\n'; ++i)
        if (text[i] == '\\')
          ++i;
      continue;
    }
    if (c != '"')
      continue;
    const char before = i > 0 ? text[i - 1] : ' ';
    const bool wide = before == 'L' || before == 'u' || before == 'U' || (before == '8' && i > 1 && text[i - 2] == 'u');
    for (++i; i < text.size() && text[i] != '"' && text[i] != '\n'; ++i)
    {
      if (text[i] != '\\')
        continue;
      if (!wide && i + 1 < text.size() && (text[i + 1] == 'u' || text[i + 1] == 'U'))
        hits.push_back("line " + std::to_string(lineNo));
      ++i;
    }
  }
  return hits;
}
} // namespace

TEST_CASE("Product strings spell non-ASCII as UTF-8 bytes, never \\u escapes")
{
  // MSVC builds without /utf-8, so "\u2026" in a narrow literal compiles to one
  // cp1252 byte. That is not UTF-8, and NanoVG stops drawing there: the name
  // dialog hint lost "· Esc to cancel" and truncated labels lost their tail.
  // Write the bytes ("\xE2\x80\xA6") the way the About card does.
  CHECK(NarrowLiteralUnicodeEscapes("auto s = \"a\\u2026\";").size() == 1);
  CHECK(NarrowLiteralUnicodeEscapes("auto s = u8\"a\\u2026\"; // \"\\u00B7\"").empty());
  CHECK(NarrowLiteralUnicodeEscapes("auto s = \"a\\xE2\\x80\\xA6\";").empty());

  namespace fs = std::filesystem;
  std::vector<std::string> offenders;
  const fs::path root = RepoRoot() / "NeuralAmpModeler";
  for (fs::recursive_directory_iterator it(root), end; it != end; ++it)
  {
    const std::string rel = fs::relative(it->path(), root).generic_string();
    if (it->is_directory()
        && (rel.rfind("build", 0) == 0 || rel == "tests" || rel.find("third_party") != std::string::npos))
    {
      it.disable_recursion_pending();
      continue;
    }
    const auto ext = it->path().extension();
    if (!it->is_regular_file() || (ext != ".h" && ext != ".cpp"))
      continue;
    for (const auto& hit : NarrowLiteralUnicodeEscapes(ReadText(it->path())))
      offenders.push_back(rel + " " + hit);
  }
  std::string list;
  for (const auto& o : offenders)
    list += o + "\n";
  CHECK_MESSAGE(offenders.empty(), list);
}
TEST_CASE("A double-click counts as a press only on the control that took the first press")
{
  // Windows reports the second of two quick clicks as a double-click, and iPlug
  // hit-tests it afresh. A control that never saw the first press (a pedal under a
  // dropdown row that just closed) must not act on it.
  volum::ui::SecondPressGate gate;
  CHECK_FALSE(gate.TakeAt(100.0));

  gate.ArmAt(1000.0);
  CHECK(gate.TakeAt(1250.0));
  // One replay per press: a stray third message is not a fourth click.
  CHECK_FALSE(gate.TakeAt(1300.0));

  // A press long ago is not the first half of this double-click.
  gate.ArmAt(2000.0);
  CHECK_FALSE(gate.TakeAt(2000.0 + volum::ui::kSecondPressWindowMs + 1.0));

  // Covers the slowest setting of the Windows double-click speed slider.
  CHECK(volum::ui::kSecondPressWindowMs >= 900.0);
}

namespace
{
enum class DblDecision
{
  Repeats, // the second press is a second click, gated to the control's own press
  RepeatsParam, // same, replayed inside the host edit gesture (parameter-bound)
  KnobResets, // knob: double-click resets to default, gated to the knob's own press
  StockSwitch, // iPlug ISwitchControlBase already maps double-click to a click
  OwnDblClick, // deliberate double-click action of its own
  OwnDblClickGated, // its own double-click action, only after its own press
  Drops, // first press opens, closes or picks; the second press is ignored
};

struct DblRow
{
  const char* file;
  const char* cls;
  DblDecision decision;
  const char* handlers = nullptr; // the header with the handlers' bodies, when the class only declares them
};

// Every VoLum control that handles OnMouseDown, and what a double-click does on it.
const std::vector<DblRow>& DoubleClickDecisions()
{
  static const std::vector<DblRow> rows = {
    {"NeuralAmpModelerControls.h", "NAMCircleButtonControl", DblDecision::Repeats},
    {"NeuralAmpModelerControls.h", "NAMKnobControl", DblDecision::KnobResets},
    {"NeuralAmpModelerControls.h", "NAMSwitchControl", DblDecision::RepeatsParam},
    {"NeuralAmpModelerControls.h", "OutputModeControl", DblDecision::StockSwitch},
    {"NeuralAmpModelerControls.h", "VoLumLiteModeSwitchControl", DblDecision::Repeats},
    // Tabs and the lock repeat; stars do not, the first press already moved the sky.
    {"VoLumAtlasMap.h", "VoLumAtlasMapControl", DblDecision::OwnDblClickGated, "VoLumAtlasMapInput.h"},
    {"VoLumConfirmDialog.h", "VoLumConfirmDialogControl", DblDecision::Drops},
    {"VoLumCoreControls.h", "VoLumKnobSelectionClearControl", DblDecision::Drops},
    {"VoLumCustomOverlay.h", "VoLumCustomOverlayControl", DblDecision::OwnDblClick},
    {"VoLumExactEntry.h", "VoLumExactEntryControl", DblDecision::Repeats},
    {"VoLumKeyboardNav.h", "VoLumChannelStepControl", DblDecision::Repeats},
    {"VoLumDeckButtons.h", "VoLumLightSwitchControl", DblDecision::RepeatsParam},
    {"VoLumDeckButtons.h", "VoLumWordPickerControl", DblDecision::RepeatsParam},
    {"VoLumDeckButtons.h", "VoLumChannelButtonsControl", DblDecision::Repeats},
    {"VoLumDeckButtons.h", "VoLumSupportPolarityControl", DblDecision::Repeats},
    // Replaying keeps the Dual Amp two-click protocol reachable.
    {"VoLumAmpStrip.h", "VoLumAmpStripControl", DblDecision::Repeats},
    {"VoLumPedalColumn.h", "VoLumPedalColumnControl", DblDecision::RepeatsParam},
    // Resets like every other row.
    {"VoLumStarRow.h", "VoLumNoteStarControl", DblDecision::OwnDblClickGated},
    {"VoLumLineView.h", "VoLumLineBracketControl", DblDecision::Repeats},
    {"VoLumListMenu.h", "VoLumListMenuControl", DblDecision::Drops},
    {"VoLumMasterFaderControl.h", "VoLumMasterFaderControl", DblDecision::OwnDblClickGated},
    {"VoLumMidiFootswitch.h", "VoLumMidiFootswitchControl", DblDecision::OwnDblClick},
    {"VoLumNameDialog.h", "VoLumNameDialogControl", DblDecision::OwnDblClickGated},
    {"VoLumPackOverlay.h", "VoLumPackOverlayControl", DblDecision::Repeats},
    {"VoLumPlaySurface.h", "VoLumBuildTipControl", DblDecision::Drops},
    {"VoLumPlaySurface.h", "VoLumModeToggleControl", DblDecision::Drops},
    {"VoLumPlaySurface.h", "VoLumPlaySurfaceControl", DblDecision::Repeats},
    {"VoLumPresetBar.h", "VoLumPresetBarControl", DblDecision::Repeats},
    {"VoLumPresetBar.h", "VoLumPresetSaveControl", DblDecision::Drops},
    {"VoLumSettingsOverlay.h", "VoLumSettingsBackdropControl", DblDecision::Drops},
    {"VoLumSettingsOverlay.h", "VoLumUpdateNoticeControl", DblDecision::Drops},
    {"VoLumSettingsOverlay.h", "VoLumSettingsCheckboxControl", DblDecision::Repeats},
    {"VoLumSettingsOverlay.h", "VoLumSettingsCloseControl", DblDecision::Drops},
    {"VoLumSettingsOverlay.h", "VoLumSettingsPackRowControl", DblDecision::Drops},
    // One open of the modal Preferences per double-click, not two.
    {"VoLumSettingsOverlay.h", "VoLumSettingsActionButtonControl", DblDecision::Drops},
    {"VoLumSettingsTabs.h", "VoLumSettingsTabStripControl", DblDecision::Repeats},
    {"VoLumSettingsTabs.h", "VoLumAnimateArtSwitchControl", DblDecision::Repeats},
    {"VoLumSettingsTabs.h", "VoLumMidiChannelControl", DblDecision::Repeats},
    {"VoLumSettingsTabs.h", "VoLumMidiRecallCcControl", DblDecision::Repeats},
    {"VoLumSpeakerRow.h", "VoLumSpeakerRowControl", DblDecision::Repeats},
    {"VoLumTriptychMenus.h", "VoLumPreCaptureMenuControl", DblDecision::Drops},
    {"VoLumTunerMetronomeOverlay.h", "VoLumTunerControl", DblDecision::Drops},
    {"VoLumTunerMetronomeOverlay.h", "VoLumMetronomeControl", DblDecision::Repeats},
    {"VoLumTunerMetronomeOverlay.h", "VoLumMetronomeButtonControl", DblDecision::Repeats},
  };
  return rows;
}

// Body of a top-level class: from its declaration to the first column-0 "};".
std::string TopLevelClassBody(const std::string& src, const std::string& cls)
{
  const auto start = src.find("class " + cls + " :");
  REQUIRE_MESSAGE(start != std::string::npos, cls);
  const auto end = src.find("\n};", start);
  REQUIRE_MESSAGE(end != std::string::npos, cls);
  return src.substr(start, end - start);
}

std::string MemberBody(const std::string& body, const char* signature)
{
  const auto start = body.find(signature);
  if (start == std::string::npos)
    return {};
  const auto end = body.find("\n  }", start);
  return body.substr(start, end == std::string::npos ? std::string::npos : end - start);
}
} // namespace

TEST_CASE("Every clickable VoLum control has a double-click decision")
{
  // A class that handles OnMouseDown and is missing from the table gets the stock
  // IControl::OnMouseDblClick: the second of two quick clicks is dropped, and on a
  // parameter-bound control the value snaps back to its default.
  namespace fs = std::filesystem;
  std::vector<std::string> missing;
  const fs::path root = RepoRoot() / "NeuralAmpModeler";
  for (const auto& entry : fs::directory_iterator(root))
  {
    if (!entry.is_regular_file() || entry.path().extension() != ".h")
      continue;
    const std::string src = ReadText(entry.path());
    const std::string file = entry.path().filename().string();
    for (auto at = src.find("void OnMouseDown(float"); at != std::string::npos;
         at = src.find("void OnMouseDown(float", at + 1))
    {
      const auto decl = src.rfind("\nclass ", at);
      if (decl == std::string::npos)
        continue;
      const auto nameStart = decl + 7;
      const std::string cls = src.substr(nameStart, src.find_first_of(" :\n", nameStart) - nameStart);
      bool listed = false;
      for (const auto& row : DoubleClickDecisions())
        listed = listed || (file == row.file && cls == row.cls);
      if (!listed)
        missing.push_back(file + " " + cls);
    }
  }
  std::string list;
  for (const auto& m : missing)
    list += m + "\n";
  CHECK_MESSAGE(missing.empty(), list);
}

TEST_CASE("Steppers, arrows, pills and toggles count a fast second click")
{
  for (const auto& row : DoubleClickDecisions())
  {
    const std::string body = TopLevelClassBody(ReadText(RepoRoot() / "NeuralAmpModeler" / row.file), row.cls);
    const std::string handlers = row.handlers ? ReadText(RepoRoot() / "NeuralAmpModeler" / row.handlers) : body;
    const std::string owner = row.handlers ? std::string("void ") + row.cls + "::" : "void ";
    const std::string down = MemberBody(handlers, (owner + "OnMouseDown(").c_str());
    const std::string dbl = MemberBody(handlers, (owner + "OnMouseDblClick(").c_str());
    INFO(row.cls);
    switch (row.decision)
    {
      case DblDecision::Repeats:
      case DblDecision::RepeatsParam:
        RequireContains(down, "mSecondPress.Press();");
        RequireContains(dbl, "mSecondPress.Take()");
        RequireContains(dbl, row.decision == DblDecision::RepeatsParam ? "volum::ui::PressAgain(*this, x, y, mod)"
                                                                       : "OnMouseDown(x, y, mod)");
        RequireDoesNotContain(body, "mDblAsSingleClick = true");
        break;
      case DblDecision::KnobResets:
        RequireContains(down, "mSecondPress.Press();");
        RequireContains(dbl, "mSecondPress.Take()");
        RequireContains(dbl, "IVKnobControl::OnMouseDblClick(x, y, mod)");
        RequireDoesNotContain(body, "mDblAsSingleClick = true");
        break;
      case DblDecision::StockSwitch:
        RequireContains(body, "public IVRadioButtonControl");
        RequireDoesNotContain(body, "OnMouseDblClick");
        break;
      case DblDecision::OwnDblClick: REQUIRE_FALSE(dbl.empty()); break;
      case DblDecision::OwnDblClickGated:
        RequireContains(down, "mSecondPress.Press();");
        RequireContains(dbl, "mSecondPress.Take()");
        RequireDoesNotContain(body, "mDblAsSingleClick = true");
        break;
      case DblDecision::Drops:
        // The stock handler resets a bound parameter; these carry none.
        REQUIRE(dbl.empty());
        RequireDoesNotContain(body, "mDblAsSingleClick = true");
        RequireDoesNotContain(body, "paramIdx");
        break;
    }
  }

  // The stock switch path: iPlug maps a double-click to a click for every switch.
  const std::string icontrol = ReadText(RepoRoot() / "iPlug2" / "IGraphics" / "IControl.cpp");
  const auto sw = icontrol.find("ISwitchControlBase::ISwitchControlBase(");
  REQUIRE(sw != std::string::npos);
  RequireContains(icontrol.substr(sw, 400), "mDblAsSingleClick = true;");
}

TEST_CASE("A double-click that closes a dropdown or overlay never presses what is underneath")
{
  // iPlug's stock buttons and switches (and the hero, by its own flag) replayed every
  // double-click as a press, so the second click of a double-click that closed the
  // tuner toggled NOISE GATE, and one on an IR dropdown row turned Dual Amp on. They
  // carry no OnMouseDown of their own, so the decision-table scan never saw them.
  namespace fs = std::filesystem;
  const std::vector<std::string> stockBases = {"ISVGButtonControl",    "IVButtonControl",   "IVSwitchControl",
                                               "IVSlideSwitchControl", "ISVGSwitchControl", "IBSwitchControl",
                                               "IBButtonControl",      "IVToggleControl",   "ITextToggleControl"};
  // Only used inside upstream's NAMFileBrowserControl, which VoLum never attaches.
  const std::vector<std::string> unattached = {"NAMSquareButtonControl", "NAMFileNameControl"};
  RequireDoesNotContain(ReadPluginSource(), "new NAMFileBrowserControl(");

  std::vector<std::string> ungated;
  int stockDerived = 0;
  const fs::path root = RepoRoot() / "NeuralAmpModeler";
  for (const auto& entry : fs::directory_iterator(root))
  {
    if (!entry.is_regular_file() || entry.path().extension() != ".h")
      continue;
    const std::string src = ReadText(entry.path());
    const std::string file = entry.path().filename().string();
    INFO(file);
    RequireDoesNotContain(src, "mDblAsSingleClick = true");
    for (const auto& base : stockBases)
    {
      const std::string needle = " : public " + base;
      for (auto at = src.find(needle); at != std::string::npos; at = src.find(needle, at + 1))
      {
        const auto decl = src.rfind("\nclass ", at);
        if (decl == std::string::npos)
          continue;
        const std::string cls = src.substr(decl + 7, at - decl - 7);
        if (std::find(unattached.begin(), unattached.end(), cls) != unattached.end())
          continue;
        ++stockDerived;
        bool gated = false;
        for (const auto& row : DoubleClickDecisions())
          gated = gated
                  || (file == row.file && cls == row.cls
                      && (row.decision == DblDecision::Repeats || row.decision == DblDecision::RepeatsParam));
        const std::string body = TopLevelClassBody(src, cls);
        if (!gated || body.find("mDblAsSingleClick = false;") == std::string::npos)
          ungated.push_back(file + " " + cls);
      }
    }
  }
  std::string list;
  for (const auto& u : ungated)
    list += u + "\n";
  CHECK_MESSAGE(ungated.empty(), list);
  CHECK(stockDerived >= 3); // NAMCircleButtonControl, NAMSwitchControl, VoLumMetronomeButtonControl
}

TEST_CASE("Knobs keep double-click = reset to default")
{
  // Documented in the user guide. Every VoLum knob is a NAMKnobControl, and the
  // iPlug knob it forwards to resets the value.
  const std::string knob =
    TopLevelClassBody(ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h"), "NAMKnobControl");
  RequireContains(knob, "public IVKnobControl");
  RequireContains(MemberBody(knob, "void OnMouseDblClick("), "IVKnobControl::OnMouseDblClick(x, y, mod)");
  const std::string ivknob = ReadText(RepoRoot() / "iPlug2" / "IGraphics" / "Controls" / "IControls.cpp");
  const auto reset = ivknob.find("void IVKnobControl::OnMouseDblClick(");
  REQUIRE(reset != std::string::npos);
  RequireContains(ivknob.substr(reset, 200), "SetValueToDefault(");

  // BUILD's rows and PAN flags inherit it, and a note length does the same by itself.
  const std::string row = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumStarRow.h");
  RequireContains(row, "class VoLumStarRowControl : public NAMKnobControl");
  RequireContains(row, "class VoLumPanFlagControl : public VoLumStarRowControl");
  RequireDoesNotContain(TopLevelClassBody(row, "VoLumStarRowControl"), "OnMouseDblClick");
  RequireDoesNotContain(TopLevelClassBody(row, "VoLumPanFlagControl"), "OnMouseDblClick");
  RequireContains(
    MemberBody(TopLevelClassBody(row, "VoLumNoteStarControl"), "void OnMouseDblClick("), "SetValueToDefault();");
}

TEST_CASE("footer SetStatus and mode toggle skip idle dirty when unchanged")
{
  // Ticket 11 (U5): BUILD idle used to repaint the footer and mode toggle every
  // tick. SetStatus must return before SetDirty when text+alert match; OnIdle must
  // not force the toggle dirty (its own SetMode/hover already compare).
  const std::string footer = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCoreControls.h");
  const auto setStatus = footer.find("void SetStatus(const char* text, bool alert)");
  REQUIRE(setStatus != std::string::npos);
  const auto setStatusEnd = footer.find("\n  }", setStatus);
  REQUIRE(setStatusEnd != std::string::npos);
  const std::string body = footer.substr(setStatus, setStatusEnd - setStatus);
  RequireContains(body, "if (mText == t && mAlert == alert)");
  RequireContains(body, "return;");
  const auto early = body.find("if (mText == t && mAlert == alert)");
  const auto dirty = body.find("SetDirty(false)");
  REQUIRE(early != std::string::npos);
  REQUIRE(dirty != std::string::npos);
  CHECK(early < dirty);

  const std::string idle = MemberFnUntilNext(ReadPluginSource(), "void NeuralAmpModeler::OnIdle()");
  RequireDoesNotContain(idle, "toggle->SetDirty(false)");
  RequireDoesNotContain(idle, "keep the switch above animated BUILD/PLAY chrome");
}

TEST_CASE("headless OnIdle consumes the model-loaded flag once")
{
  // Ticket 16: with the editor closed the flag used to stay set, so every idle
  // rebuilt the filename and cleared mVolumMainLoadError. The take is once, before
  // the reap, and the clear is before this idle's failure handler so a later error
  // survives until the editor opens.
  const std::string idle = MemberFnUntilNext(ReadPluginSource(), "void NeuralAmpModeler::OnIdle()");
  const auto take = idle.find("mNewModelLoadedInDSP.exchange(false)");
  const auto reap = idle.find("_VolumReapAudioThreadRetirees();");
  const auto took = idle.find("if (tookNewModel)");
  const auto fail = idle.find("mVolumMainLoadFailed.exchange(false)");
  REQUIRE(take != std::string::npos);
  REQUIRE(reap != std::string::npos);
  REQUIRE(took != std::string::npos);
  REQUIRE(fail != std::string::npos);
  CHECK(take < reap);
  CHECK(reap < took);
  CHECK(took < fail);

  const auto tookEnd = idle.find("if (mVolumMainLoadFailed", took);
  REQUIRE(tookEnd != std::string::npos);
  const std::string tookBody = idle.substr(took, tookEnd - took);
  RequireContains(tookBody, "mVolumLastLoadedFile =");
  RequireContains(tookBody, "mVolumMainLoadError.clear()");
  RequireContains(tookBody, "mVolumModelRefreshPending = true");
  CHECK(tookBody.find("GetUI()") == std::string::npos);

  const auto pending = idle.find("if (mVolumModelRefreshPending)");
  REQUIRE(pending != std::string::npos);
  CHECK(fail < pending);
  const auto pendingEnd = idle.find("if (mModelCleared)", pending);
  REQUIRE(pendingEnd != std::string::npos);
  const std::string pendingBody = idle.substr(pending, pendingEnd - pending);
  RequireContains(pendingBody, "GetUI()");
  RequireContains(pendingBody, "_UpdateControlsFromModel()");
  RequireContains(pendingBody, "mVolumModelRefreshPending = false");
  CHECK(idle.find("if (mNewModelLoadedInDSP)") == std::string::npos);
}

TEST_CASE("The focused custom MAIN amp is followed by id, not by its library row")
{
  const std::string source = ReadPluginSource();
  RequireContains(source, "mVolumCustomMainId = volum::custom::CustomAmpIdAt(customIdx);");
  const auto idle = MemberFnUntilNext(source, "void NeuralAmpModeler::OnIdle()");
  RequireContains(idle, "_VolumReanchorCustomMain();");
  const auto repair = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumRepairRigForMissingContent()");
  const auto reanchor = repair.find("_VolumReanchorCustomMain();");
  const auto snapshot = repair.find("_VolumSnapshotSoundingRig()");
  REQUIRE(reanchor != std::string::npos);
  REQUIRE(snapshot != std::string::npos);
  CHECK(reanchor < snapshot);
  const auto snap = MemberFnUntilNext(source, "NeuralAmpModeler::_VolumSnapshotSoundingRig() const");
  RequireContains(snap, "rig.mainCustomAmpId = mVolumCustomMainId;");
}

TEST_CASE("A save dialog commit refuses when a MIDI recall moved the instance to another amp")
{
  const std::string source = ReadPluginSource();
  const auto prompt = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumPromptSaveAs(");
  const auto guard = prompt.find("_VolumActiveOwnerKey() != ownerKey");
  const auto overwrite = prompt.find("_VolumOverwritePreset(overwriteIdx");
  REQUIRE(guard != std::string::npos);
  REQUIRE(overwrite != std::string::npos);
  CHECK(guard < overwrite);
}

TEST_CASE("Resyncing the SUPPORT cab row only reloads a capture that is not already live")
{
  const std::string source = ReadPluginSource();
  const auto apply = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumApplyUiSyncPlan(");
  const auto lane = apply.find("supportCustomChannel = plan.customChannel;");
  REQUIRE(lane != std::string::npos);
  const auto laneEnd = apply.find("else", lane);
  REQUIRE(laneEnd != std::string::npos);
  const std::string supportBranch = apply.substr(lane, laneEnd - lane);
  RequireContains(supportBranch.c_str(), "volum::SupportCaptureAlreadyLive(");
}

TEST_CASE("A deleted focused custom amp is left before any scene is written under its row")
{
  const std::string source = ReadPluginSource();
  const auto reanchor = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumReanchorCustomMain()");
  RequireContains(reanchor, "_VolumSelectFactoryAmp(mVolumAmpIdx, /*snapshotOutgoing=*/false);");
  const auto save = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumSaveCurrentToSettings()");
  RequireContains(save, "SceneIdForFocusedAmp(mVolumCustomMainId)");
  RequireDoesNotContain(save.c_str(), "CustomAmpIdAt(mVolumCustomMainIdx)");
  const auto scene = MemberFnUntilNext(source, "NeuralAmpModeler::_VolumActiveScene()");
  RequireContains(scene, "_VolumCustomScene(mVolumCustomMainId)");
  const auto owner = MemberFnUntilNext(source, "NeuralAmpModeler::_VolumActiveOwnerKey() const");
  RequireContains(owner, "return mVolumCustomMainId;");
  RequireContains(source, "idTail.customMainId = mVolumCustomMainIdx >= 0 ? mVolumCustomMainId : std::string();");
}

TEST_CASE("The SUPPORT lane counts as live only for a capture the loader staged")
{
  const std::string source = ReadPluginSource();
  // The audio thread never touches the std::string: it publishes the path (or a clear)
  // and OnIdle commits it into the main-thread-only mVolumLiveSupportFile.
  const auto drain = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumDrainLoaderResults()");
  RequireDoesNotContain(drain.c_str(), "mVolumLiveSupportFile");
  RequireContains(drain, "CopyPathNoAlloc(");
  RequireContains(drain, "mPendingSupportCapturePath");
  const auto apply = MemberFnUntilNext(source, "void NeuralAmpModeler::_ApplyDSPStaging()");
  RequireDoesNotContain(apply.c_str(), "mVolumLiveSupportFile");
  RequireContains(apply, "PublishPathNoAlloc(mPublishedSupportCapturePath, mPendingSupportCapturePath);");
  RequireContains(apply, "PublishPathClearNoAlloc(mPublishedSupportCapturePath);");
  const auto reap = MemberFnUntilNext(source, "void NeuralAmpModeler::_VolumReapAudioThreadRetirees()");
  RequireContains(reap, "CommitSupportLiveFile(supportCaptureAction, supportCaptureText, mVolumLiveSupportFile);");
  RequireContains(source, "volum::SupportCaptureAlreadyLive(mVolumLiveSupportFile, wanted");
  RequireDoesNotContain(source.c_str(), "SupportCaptureAlreadyLive(mVolumLastLoadedSupportFile");
}

TEST_CASE("Builder art picker grid clips, scrolls, and reveals every custom art style")
{
  using namespace volum::artpicker;
  // Six styles fit cleanly in two rows with no scrollbar.
  CHECK(RowCount(6) == 2);
  CHECK_FALSE(Scrollable(6));
  CHECK(MaxScroll(6) == doctest::Approx(0.f));
  CHECK(ContentWidth(300.f, false) == doctest::Approx(300.f));

  // The 13 allowed custom styles (and larger counts) scroll cleanly in a 3-column grid.
  for (int count : {volum::custom::kNumCustomArts, 16})
  {
    INFO("count=" << count);
    CHECK(Scrollable(count));
    const float maxS = MaxScroll(count);
    CHECK(maxS > 0.f);
    CHECK(ContentWidth(300.f, true) < 300.f);

    // At scroll 0, row 0 is fully clickable and the last tile is scrolled past the viewport.
    const float viewT = 100.f;
    const float viewB = viewT + kViewH;
    const TileBox first = TileRect(0, 20.f, viewT, 300.f, 0.f, count);
    TileBox hit{};
    REQUIRE(ClippedHitBox(first, viewT, viewB, hit));
    CHECK(hit.T >= viewT - 1e-3f);
    CHECK(hit.B <= viewB + 1e-3f);

    const TileBox lastAtTop = TileRect(count - 1, 20.f, viewT, 300.f, 0.f, count);
    CHECK_FALSE(ClippedHitBox(lastAtTop, viewT, viewB, hit));

    // ScrollToRevealTile brings the last tile fully into the viewport without exceeding maxScroll.
    const float revealed = ScrollToRevealTile(0.f, count - 1, count);
    CHECK(revealed >= 0.f);
    CHECK(revealed <= maxS + 1e-3f);
    const TileBox lastRevealed = TileRect(count - 1, 20.f, viewT, 300.f, revealed, count);
    REQUIRE(ClippedHitBox(lastRevealed, viewT, viewB, hit));
    CHECK(lastRevealed.T >= viewT - 1e-3f);
    CHECK(lastRevealed.B <= viewB + 1e-3f);
  }

  // Column-preserving keyboard navigation across the incomplete final row of 13 tiles (3 cols:
  // rows are [0,1,2], [3,4,5], [6,7,8], [9,10,11], [12]).
  CHECK(StepTile(0, 13, 0, -1) == 12); // Up from col 0 top wraps to col 0 bottom (12)
  CHECK(StepTile(1, 13, 0, -1) == 10); // Up from col 1 top wraps to col 1 bottom (10)
  CHECK(StepTile(2, 13, 0, -1) == 11); // Up from col 2 top wraps to col 2 bottom (11)
  CHECK(StepTile(12, 13, 0, 1) == 0); // Down from col 0 bottom wraps to col 0 top (0)
  CHECK(StepTile(10, 13, 0, 1) == 1); // Down from col 1 bottom wraps to col 1 top (1)
  CHECK(StepTile(11, 13, 0, 1) == 2); // Down from col 2 bottom wraps to col 2 top (2)
  CHECK(StepTile(0, 13, -1, 0) == 12); // Left wraps across all tiles
  CHECK(StepTile(12, 13, 1, 0) == 0); // Right wraps across all tiles

  // Source pin: VoLumCustomOverlay clips the art gallery, draws its scrollbar with
  // DrawVoLumScrollbar, uses kCustomArtSpecs tooltips, and omits the reserved Maple pair.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  RequireContains(overlay, "volum::artpicker::TileRect(");
  RequireContains(overlay, "volum::artpicker::StepTile(");
  RequireContains(overlay, "g.PathClipRegion(artClip);");
  RequireContains(overlay, "mBuilderArtViewport.Contains(x, y)");
  RequireContains(overlay, "mBuilderArtBar.OnDown(");
  RequireContains(overlay, "DrawVoLumScrollbar(g, mBuilderArtTrack,");
  RequireContains(overlay, "volumart::kCustomArtSpecs[a].tooltip");
  RequireDoesNotContain(overlay.c_str(), "Apollonian Orbit");
  RequireDoesNotContain(overlay.c_str(), "Penrose Prism");
}
