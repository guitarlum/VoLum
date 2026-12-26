#include "third_party/doctest.h"

#include "../VoLumAboutLayout.h"
#include "../VoLumAmpeteCatalog.h"
#include "../VoLumCustomModel.h"
#include "../VoLumFactoryPresets.h"
#include "../VoLumOverlayStack.h"
#include "../VoLumHeaderChrome.h"
#include "../VoLumKeyboardModel.h"
#include "../VoLumPackLayout.h"
#include "../VoLumPickerGroups.h"
#include "../VoLumPlayLight.h"
#include "../VoLumPlayModel.h"
#include "../VoLumScroll.h"
#include "../VoLumSignalLineLayout.h"
#include "../VoLumStageArtCache.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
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
  REQUIRE(in);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}
} // namespace

TEST_CASE("Empty preset id is Save As, not overwrite")
{
  CHECK(volum::SaveActionForActivePreset("") == volum::PresetSaveAction::SaveUserCopy);
  CHECK(volum::SaveActionForActivePreset(volum::FactoryPresetId(0)) == volum::PresetSaveAction::SaveUserCopy);
  CHECK(volum::SaveActionForActivePreset("preset_user") == volum::PresetSaveAction::OverwriteUser);
}

TEST_CASE("Picker groups: one section starts open, two start collapsed, then memory")
{
  volum::PickerGroupSession s;
  volum::InitPickerGroups(s, true, false);
  CHECK(s.initialized);
  CHECK(s.factoryOpen);
  CHECK_FALSE(s.userOpen);

  volum::PickerGroupSession userOnly;
  volum::InitPickerGroups(userOnly, false, true);
  CHECK(userOnly.userOpen);
  CHECK_FALSE(userOnly.factoryOpen);

  volum::PickerGroupSession both;
  volum::InitPickerGroups(both, true, true);
  CHECK_FALSE(both.factoryOpen);
  CHECK_FALSE(both.userOpen);
  volum::TogglePickerGroup(both, true);
  CHECK(both.factoryOpen);
  volum::InitPickerGroups(both, true, true);
  CHECK(both.factoryOpen); // session memory

  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiSoundPicker.h");
  const std::string menus = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpMenus.inc.cpp");
  CHECK(play.find("InitPickerGroups(") != std::string::npos);
  CHECK(tabs.find("InitPickerGroups(") != std::string::npos);
  CHECK(menus.find("InitPickerGroups(") != std::string::npos);
  CHECK(std::string(volum::PickerGroupGlyph(false)) == "+");
  CHECK(std::string(volum::PickerGroupGlyph(true)) == "-");
  CHECK(volum::PickerGroupMenuLabel(true, false) == "+  FACTORY");
  CHECK(volum::PickerGroupMenuLabel(false, true) == "-  USER");
  CHECK(play.find("FACTORY  Â·") == std::string::npos);
  CHECK(tabs.find("FACTORY  Â·") == std::string::npos);
  CHECK(menus.find("FACTORY  Â·") == std::string::npos);
  CHECK(play.find("PickerGroupGlyph(") != std::string::npos);
  CHECK(tabs.find("PickerGroupGlyph(") != std::string::npos);
  CHECK(menus.find("PickerGroupMenuLabel(") != std::string::npos);
}

TEST_CASE("About action row is pinned inside a 96 px leftover card")
{
  const auto l = volum::LayoutAboutCard(400.f, 96.f);
  CHECK(l.actionFits);
  CHECK(l.actionB == doctest::Approx(96.f));
  CHECK(l.actionT == doctest::Approx(96.f - volum::kAboutActionH));
  CHECK(l.noticeB <= l.actionT + 0.01f);
  CHECK(l.actionT >= 0.f);
  CHECK(l.url2B > l.url2T + 1.f);
  CHECK(l.noticeB - l.noticeT >= 16.f);
}

TEST_CASE("tier2e the shipped 76 px About body keeps the update pill above Check now")
{
  const auto l = volum::LayoutAboutCard(400.f, 76.f);
  CHECK(l.actionFits);
  CHECK(l.actionB == doctest::Approx(76.f));
  CHECK(l.noticeB <= l.actionT - volum::kAboutGap + 0.01f);
  CHECK(l.noticeB - l.noticeT >= 16.f);
  CHECK(l.url1B <= l.url1T + 0.01f);
}

TEST_CASE("About card keeps Read the manual on the version row at every card height")
{
  // The two links under the version are dropped first when the card is short;
  // the manual link sits on the version row so it survives the shipped 76 px.
  for (const float h : {76.f, 96.f, 140.f})
  {
    INFO(h);
    const auto l = volum::LayoutAboutCard(760.f, h);
    CHECK(l.manualR == doctest::Approx(760.f));
    CHECK(l.manualR - l.manualL == doctest::Approx(volum::kAboutManualW));
    CHECK(l.versionR <= l.manualL - volum::kAboutGap + 0.01f);
    CHECK(l.versionR >= 300.f); // "Version 1.3.0 x86-64 APP" keeps its room
    CHECK(l.versionB - l.versionT == doctest::Approx(volum::kAboutRowH));
    CHECK(l.versionB <= l.noticeT);
  }
}

TEST_CASE("tier2e both factory and user sections start collapsed together")
{
  volum::PickerGroupSession session;
  volum::InitPickerGroups(session, true, true);
  CHECK_FALSE(session.factoryOpen);
  CHECK_FALSE(session.userOpen);
  volum::PickerGroupSession onlyFactory;
  volum::InitPickerGroups(onlyFactory, true, false);
  CHECK(onlyFactory.factoryOpen);
  CHECK_FALSE(onlyFactory.userOpen);
}

TEST_CASE("SYSTEM mid-row body fits both Pack help lines")
{
  CHECK(volum::packui::SettingsCardBodyH(volum::packui::SystemMidRowH()) >= volum::packui::PackRowMinBodyH() - 0.01f);
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  CHECK(controls.find("SystemMidRowH()") != std::string::npos);
}

TEST_CASE("Pack status sits above the also-including band")
{
  const auto withAlso = volum::packui::LayoutPackChrome(0.f, 400.f, true);
  CHECK(withAlso.statusAboveAlso);
  CHECK(withAlso.statusT >= withAlso.alsoB - 0.01f);
  CHECK(withAlso.goT > withAlso.statusB);
  const auto noAlso = volum::packui::LayoutPackChrome(0.f, 400.f, false);
  CHECK(noAlso.statusAboveAlso);
}

TEST_CASE("Scroll thumb drag maps cursor y to a new offset")
{
  const float rectT = 0.f, rectB = 200.f, rectH = 200.f, contentH = 400.f;
  auto m = volum::scroll::ComputeScroll(rectT, rectB, rectH, contentH, 0.f);
  volum::scroll::Interaction bar;
  CHECK(bar.OnDown(93.f, m.thumbY + 2.f, 90.f, 96.f, m));
  CHECK(bar.dragging);
  const float mid = bar.OnDrag(m.trackTop + (m.trackH - m.thumbH) * 0.5f + bar.grabDY, m);
  CHECK(mid == doctest::Approx(m.maxScroll * 0.5f).epsilon(0.05));
  bar.OnUp();
  CHECK_FALSE(bar.dragging);
  CHECK(volum::scroll::WheelDelta(1.f, 20.f) == doctest::Approx(-30.f));
  CHECK(volum::scroll::ListWheelDelta(0.4f, 20.f) == doctest::Approx(-8.f));
  CHECK(volum::scroll::ListWheelDelta(1.f, 20.f) == doctest::Approx(-30.f));
  CHECK(volum::scroll::ClampScroll(-4.f, 10.f) == 0.f);
  CHECK(volum::scroll::ClampScroll(40.f, 10.f) == 10.f);
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiSoundPicker.h");
  CHECK(play.find("VoLumScrollTrackRect(") != std::string::npos);
  CHECK(tabs.find("VoLumScrollTrackRect(") != std::string::npos);
  CHECK(play.find("amplist::RowRightX(") != std::string::npos);
}

TEST_CASE("PLAY + becomes Add this sound for dirty Factory or an unassigned User")
{
  CHECK(volum::PlayPlusAddsHeard(true, true, true));
  CHECK_FALSE(volum::PlayPlusAddsHeard(true, false, true));
  CHECK(volum::PlayPlusAddsHeard(false, false, false));
  CHECK_FALSE(volum::PlayPlusAddsHeard(false, false, true));
}

TEST_CASE("Add this sound Save As first for Default or dirty Factory")
{
  using A = volum::PresetSaveAction;
  CHECK(volum::AddHeardNeedsSaveAs(A::SaveUserCopy, false, true)); // clean Default
  CHECK(volum::AddHeardNeedsSaveAs(A::SaveUserCopy, true, true)); // dirty Default
  CHECK(volum::AddHeardNeedsSaveAs(A::SaveUserCopy, true, false)); // dirty Factory
  CHECK_FALSE(volum::AddHeardNeedsSaveAs(A::SaveUserCopy, false, false)); // clean Factory preset
  CHECK(volum::AddHeardNeedsSaveAs(A::OverwriteUser, true, false));
  CHECK(volum::AddHeardNeedsSaveAs(A::OverwriteUser, false, true));
  CHECK(volum::AddHeardMarksLive(3, false));
  CHECK_FALSE(volum::AddHeardMarksLive(-1, false)); // map full
  CHECK_FALSE(volum::AddHeardMarksLive(0, true)); // Default has no id yet
}

namespace
{
volum::PlayLight HoldPlayInput(volum::PlayLight light, float dbfs, int ticks)
{
  const float norm = volum::MeterNormFromDb(dbfs);
  for (int i = 0; i < ticks; ++i)
    light = volum::AdvancePlayLight(light, norm);
  return light;
}
} // namespace

TEST_CASE("PLAY light: silence is BUILD, -18 dBFS is the full look")
{
  CHECK(volum::MeterNormFromLinear(0.25f) == doctest::Approx(0.83f).epsilon(0.03f));
  CHECK(volum::PlayLampFollow(0.2f, 0.8f) > 0.2f);
  CHECK(volum::PlayLampFollow(0.2f, 0.8f) < volum::PlayLampFollow(0.2f, 0.8f, 0.9f, 0.04f));

  // Silence: nothing is drawn over the art, so PLAY shows it at BUILD brightness.
  const volum::PlayLight rest;
  CHECK(volum::PlayGlowAmount(rest) == 0.f);
  CHECK(volum::PlayBloomWeight(volum::PlayGlowAmount(rest)) == 0.f);
  // Interface hiss and pickup hum sit below the floor.
  const volum::PlayLight hum = HoldPlayInput(rest, -62.f, 600);
  CHECK(hum.energy == 0.f);
  CHECK(hum.attack == 0.f);
  CHECK(volum::PlayGlowAmount(hum) == 0.f);

  // A normal guitar level reaches the full look; 0 dBFS is not needed.
  const volum::PlayLight normal = HoldPlayInput(rest, -18.f, 600);
  CHECK(normal.energy >= 0.99f);
  CHECK(volum::PlayGlowAmount(normal) >= 0.99f);
  CHECK(normal.attack == 0.f); // a held level is not a pick
  CHECK(volum::PlayCoronaOpacity(volum::PlayGlowAmount(normal), 0.f) > volum::PlayCoronaOpacity(0.f, 1.f));

  // A rolled-back volume pot still moves the art, and louder moves it more.
  const float e45 = HoldPlayInput(rest, -45.f, 600).energy;
  const float e36 = HoldPlayInput(rest, -36.f, 600).energy;
  const float e27 = HoldPlayInput(rest, -27.f, 600).energy;
  CHECK(e45 > 0.05f);
  CHECK(e45 < e36);
  CHECK(e36 < e27);
  CHECK(e27 < normal.energy);

  // A chord ringing out keeps the art alive while it decays.
  CHECK(HoldPlayInput(normal, -50.f, 45).energy > 0.f);

  // A reverb or delay tail on the output carries the motion briefly after the
  // input stops, but never wakes the art by itself and never holds it forever.
  auto withOutput = [](volum::PlayLight light, float inDb, float outDb, int ticks) {
    const float in = volum::MeterNormFromDb(inDb);
    const float out = volum::MeterNormFromDb(outDb);
    for (int i = 0; i < ticks; ++i)
      light = volum::AdvancePlayLight(light, in, out);
    return light;
  };
  const volum::PlayLight played = withOutput(rest, -18.f, -12.f, 600);
  CHECK(withOutput(played, -90.f, -20.f, 90).energy > 0.2f); // 1.5 s into the tail
  CHECK(withOutput(played, -90.f, -20.f, 600).energy == 0.f); // 10 s later: rest
  CHECK(withOutput(rest, -90.f, -12.f, 600).energy == 0.f); // output alone (metronome)
  CHECK(HoldPlayInput(normal, -90.f, 90).energy < withOutput(played, -90.f, -20.f, 90).energy);

  // A pick: the attack jumps on the step, then decays while the note is held.
  const volum::PlayLight picked = HoldPlayInput(rest, -12.f, 1);
  CHECK(picked.attack >= 0.99f);
  CHECK(volum::PlayGlowAmount(picked) > 0.f);
  CHECK(HoldPlayInput(rest, -12.f, 45).attack < 0.05f);

  // Letting go returns to rest exactly.
  const volum::PlayLight after = HoldPlayInput(normal, -90.f, 600);
  CHECK(after.energy == 0.f);
  CHECK(after.attack == 0.f);
  CHECK(volum::PlayGlowAmount(after) == 0.f);

  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(play.find("AdvancePlayLight(mLight, mInPeak, mOutPeak)") != std::string::npos);
  CHECK(play.find("PlayGlowAmount(mLight)") != std::string::npos);
  CHECK(play.find("veil * 140") == std::string::npos);
}

TEST_CASE("VOLUM_PLAY_FAKE_PEAK takes dBFS or the meter norm")
{
  float norm = -1.f;
  CHECK(volum::ParsePlayFakePeak("-12", norm));
  CHECK(norm == doctest::Approx(volum::MeterNormFromDb(-12.f)));
  norm = -1.f;
  CHECK(volum::ParsePlayFakePeak("-12dB", norm));
  CHECK(norm == doctest::Approx(volum::MeterNormFromDb(-12.f)));
  CHECK(volum::ParsePlayFakePeak("0.5", norm));
  CHECK(norm == doctest::Approx(0.5f));
  CHECK(volum::ParsePlayFakePeak("0", norm));
  CHECK(norm == 0.f);
  CHECK_FALSE(volum::ParsePlayFakePeak(nullptr, norm));
  CHECK_FALSE(volum::ParsePlayFakePeak("", norm));
  CHECK_FALSE(volum::ParsePlayFakePeak("loud", norm));
  CHECK_FALSE(volum::ParsePlayFakePeak("2", norm));
  CHECK_FALSE(volum::ParsePlayFakePeak("-12x", norm));
}

TEST_CASE("VOLUM_PLAY_FAKE_PEAK=strum plays a looping four-strum bar")
{
  CHECK(volum::IsPlayFakeStrum("strum"));
  CHECK_FALSE(volum::IsPlayFakeStrum(nullptr));
  CHECK_FALSE(volum::IsPlayFakeStrum("strumming"));
  float norm = -1.f;
  CHECK_FALSE(volum::ParsePlayFakePeak("strum", norm));

  // Each strum starts loud and has decayed well down before the next.
  CHECK(volum::PlayFakeStrumNorm(0.0) == doctest::Approx(volum::MeterNormFromDb(-6.f)));
  CHECK(volum::PlayFakeStrumNorm(0.99) < volum::PlayFakeStrumNorm(0.0));
  CHECK(volum::PlayFakeStrumNorm(1.0) == doctest::Approx(volum::MeterNormFromDb(-10.f)));
  CHECK(volum::PlayFakeStrumNorm(1.0) > volum::PlayFakeStrumNorm(0.99));
  // The bar loops.
  CHECK(volum::PlayFakeStrumNorm(4.5) == doctest::Approx(volum::PlayFakeStrumNorm(0.5)));

  // Driven through the light, every strum lands a pick and moves the art.
  volum::PlayLight light;
  int picks = 0;
  bool wasPicking = false;
  for (int i = 0; i < 240; ++i)
  {
    light = volum::AdvancePlayLight(light, volum::PlayFakeStrumNorm(i / 60.0), volum::PlayFakeStrumNorm(i / 60.0));
    const bool picking = light.attack > 0.3f;
    if (picking && !wasPicking)
      ++picks;
    wasPicking = picking;
  }
  CHECK(picks == 4);
  CHECK(light.energy > 0.f);

  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(play.find("mInPeak = mOutPeak = volum::PlayFakeStrumNorm(mFakeStrumClock)") != std::string::npos);
}

TEST_CASE("PLAY stage art cache is keyed by art and pixel size")
{
  // Default 900x600 window: the paint rect is 662x312 in mono, 309x312 per lane in dual.
  const auto mono = volum::MakeStageArtKey(7, false, 662.f, 312.f, 1.f);
  const auto dual = volum::MakeStageArtKey(7, false, 309.f, 312.f, 1.f);
  CHECK(volum::StageArtLayerMatches(mono, volum::MakeStageArtKey(7, false, 662.f, 312.f, 1.f)));
  CHECK_FALSE(volum::StageArtLayerMatches(mono, dual));
  CHECK_FALSE(volum::StageArtLayerMatches(dual, mono));
  CHECK_FALSE(volum::StageArtLayerMatches(mono, volum::MakeStageArtKey(7, false, 662.f, 300.f, 1.f)));
  CHECK_FALSE(volum::StageArtLayerMatches(mono, volum::MakeStageArtKey(7, false, 662.f, 312.f, 2.f)));
  CHECK_FALSE(volum::StageArtLayerMatches(mono, volum::MakeStageArtKey(8, false, 662.f, 312.f, 1.f)));
  CHECK_FALSE(volum::StageArtLayerMatches(mono, volum::MakeStageArtKey(7, true, 662.f, 312.f, 1.f)));
  CHECK_FALSE(volum::StageArtLayerMatches(volum::StageArtKey{}, volum::StageArtKey{}));
  // StartLayer's rounding: ceil(scale * ceil(w)).
  CHECK(volum::MakeStageArtKey(0, false, 309.f, 312.f, 1.5f).pixelW == 464);
  CHECK(volum::MakeStageArtKey(0, false, 308.4f, 312.f, 1.f).pixelW == 309);

  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(play.find("StageArtLayerMatches(cached, want)") != std::string::npos);
  CHECK(play.find("g.DrawBitmap(bitmap, paint, 0, 0, nullptr);") != std::string::npos);
  CHECK(play.find("DrawFittedLayer(layer, paint") == std::string::npos);
}

TEST_CASE("AnyOverlayOpen is true when any listed tag is showing")
{
  CHECK_FALSE(volum::ui::AnyOverlayOpen({1, 2, 3}, [](int) { return false; }));
  CHECK(volum::ui::AnyOverlayOpen({1, 2, 3}, [](int tag) { return tag == 2; }));
}

TEST_CASE("Settings closes on a press outside its panel and keeps presses inside it")
{
  // The 900x600 Settings panel: 92 % of the window, centred.
  const float l = 36.f, t = 24.f, r = 864.f, b = 576.f;
  CHECK(volum::ui::OutsidePanelClickCloses(l, t, r, b, 18.f, 300.f)); // dim margin over the amp sidebar
  CHECK(volum::ui::OutsidePanelClickCloses(l, t, r, b, 869.f, 22.f)); // header gear
  CHECK(volum::ui::OutsidePanelClickCloses(l, t, r, b, 450.f, 590.f));
  CHECK(volum::ui::OutsidePanelClickCloses(l, t, r, b, r, 300.f)); // IRECT::Contains excludes R and B
  CHECK(volum::ui::OutsidePanelClickCloses(l, t, r, b, 450.f, b));
  CHECK_FALSE(volum::ui::OutsidePanelClickCloses(l, t, r, b, l, t));
  CHECK_FALSE(volum::ui::OutsidePanelClickCloses(l, t, r, b, 450.f, 300.f));
  CHECK_FALSE(volum::ui::OutsidePanelClickCloses(l, t, r, b, r - 0.5f, b - 0.5f));

  // The backdrop still swallows every press (so the amp row under the dim is
  // never picked), and an outside press takes the same close path as X and Esc,
  // which also resets the MIDI tab's Sound picker.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsOverlay.h");
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const auto backdrop = overlay.find("class VoLumSettingsBackdropControl");
  REQUIRE(backdrop != std::string::npos);
  const auto backdropEnd = overlay.find("\n};", backdrop);
  const std::string body = overlay.substr(backdrop, backdropEnd - backdrop);
  CHECK(body.find("mIgnoreMouse = false;") != std::string::npos);
  CHECK(body.find("volum::ui::OutsidePanelClickCloses(mPanel.L, mPanel.T, mPanel.R, mPanel.B, x, y)")
        != std::string::npos);
  CHECK(body.find("mOnOutsideClick();") != std::string::npos);
  CHECK(controls.find("new VoLumSettingsBackdropControl(rootB, panel, [this]() { HideAnimated(true); })")
        != std::string::npos);
}

TEST_CASE("Invalid PLAY slots share one label")
{
  const std::vector<volum::FactoryPreset> factory;
  volum::content::Registry registry;
  volum::content::AssignMidiSound(registry, 4, "gone", "gone");
  const auto slots = volum::BuildPlaySlots(factory, registry);
  REQUIRE(slots.size() == 1);
  CHECK(slots[0].sound.presetName == std::string(volum::kPlayInvalidSlotLabel));
  CHECK(volum::OccupiedSlotLabel(true, "Lead") == "Lead");
  CHECK(volum::OccupiedSlotLabel(false, "Lead") == std::string(volum::kPlayInvalidSlotLabel));
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitch.h")
                           + ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitchDraw.h");
  CHECK(play.find("MISSING SOUND") == std::string::npos);
  CHECK(tabs.find("MISSING SOUND") == std::string::npos);
  CHECK(play.find("Missing Sound") == std::string::npos);
  CHECK(play.find("a missing Sound") == std::string::npos);
  CHECK(tabs.find("gone missing") == std::string::npos);
  CHECK(play.find("OccupiedSlotLabel(") != std::string::npos);
  CHECK(tabs.find("OccupiedSlotLabel(") != std::string::npos);
}

TEST_CASE("Overlay attach needles exist in the layout and chrome is attached first")
{
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  size_t lastChrome = 0;
  for (const char* needle : volum::ui::kChromeUnderOverlayNeedles)
  {
    const auto at = layout.find(needle);
    REQUIRE(at != std::string::npos);
    lastChrome = std::max(lastChrome, at);
  }
  size_t firstOverlay = std::string::npos;
  size_t prev = 0;
  for (const char* needle : volum::ui::kOverlayAttachNeedles)
  {
    const auto at = layout.find(needle);
    REQUIRE(at != std::string::npos);
    CHECK(at > prev);
    prev = at;
    firstOverlay = (firstOverlay == std::string::npos) ? at : std::min(firstOverlay, at);
  }
  CHECK(lastChrome < firstOverlay);
}

TEST_CASE("Entering PLAY drops PRE/POST lock without restoring the scene")
{
  CHECK(volum::EnteringPlayDropsLocks(volum::UiMode::Build, volum::UiMode::Play));
  CHECK_FALSE(volum::EnteringPlayDropsLocks(volum::UiMode::Play, volum::UiMode::Build));
  CHECK_FALSE(volum::EnteringPlayDropsLocks(volum::UiMode::Play, volum::UiMode::Play));
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  REQUIRE(runtime.find("EnteringPlayDropsLocks(mVolumUiMode, mode)") != std::string::npos);
  REQUIRE(runtime.find("SectionForEffectFocus(f)") != std::string::npos);
  REQUIRE(runtime.find("_VolumStorePreToCurrentAmp()") != std::string::npos);
  REQUIRE(runtime.find("mVolumPreLocked = false") != std::string::npos);
  REQUIRE(runtime.find("_VolumSetPreLocked(false)") == std::string::npos);
  REQUIRE(runtime.find("_VolumClampSupportFocus()") != std::string::npos);
}

TEST_CASE("PLAY T/M/H and Ctrl+S fall through the PLAY key branch")
{
  CHECK(volum::PlayBranchConsumes(false, true, false));
  CHECK(volum::PlayBranchConsumes(true, true, false)); // Ctrl+arrow still owns the rail
  CHECK(volum::PlayBranchConsumes(false, false, true));
  CHECK(volum::PlayBranchConsumes(true, false, true));
  CHECK_FALSE(volum::PlayBranchConsumes(true, false, false)); // Ctrl+S is not a rail key
  CHECK_FALSE(volum::PlayBranchConsumes(false, false, false)); // T/M/H/plain S
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, 's'));
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, ' '));
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, 'b'));
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, '\t'));
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, 8)); // kVK_BACK
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, 13)); // kVK_RETURN
  CHECK(volum::PlaySwallowsHiddenBuildEdit(false, 0x2E)); // kVK_DELETE
  CHECK_FALSE(volum::PlaySwallowsHiddenBuildEdit(true, 's')); // Ctrl+S saves
  CHECK_FALSE(volum::PlaySwallowsHiddenBuildEdit(false, 't'));
  CHECK_FALSE(volum::PlaySwallowsHiddenBuildEdit(false, 'm'));
  CHECK_FALSE(volum::PlaySwallowsHiddenBuildEdit(false, 'h'));
  CHECK(volum::SectionForEffectFocus(EVoLumEffectFocus::PRE_NAM1) == EVoLumSection::PRE);
  CHECK(volum::SectionForEffectFocus(EVoLumEffectFocus::CHORUS) == EVoLumSection::POST);
  CHECK(volum::SectionForEffectFocus(EVoLumEffectFocus::AMP) == EVoLumSection::AMP);
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  REQUIRE(layout.find("PlayBranchConsumes(key.C, railStep, stomp >= 0)") != std::string::npos);
  REQUIRE(layout.find("PlaySwallowsHiddenBuildEdit(key.C, key.VK)") != std::string::npos);
  const auto playBranch = layout.find("if (mVolumUiMode == volum::UiMode::Play)");
  const auto consumePlay = layout.find("ConsumePlayKey(key)", playBranch);
  REQUIRE(playBranch != std::string::npos);
  REQUIRE(consumePlay != std::string::npos);
  REQUIRE(layout.find("AnyOverlayOpen(", playBranch) < consumePlay);
  const auto fallthrough = layout.find("T / M / H / Ctrl+S fall through to the shared handler.");
  const auto hideBuild = layout.find("PlaySwallowsHiddenBuildEdit(key.C, key.VK)");
  const auto shared = layout.find("if (_HandleVoLumKeyboardFocusKey(key))");
  REQUIRE(playBranch != std::string::npos);
  REQUIRE(fallthrough != std::string::npos);
  REQUIRE(hideBuild != std::string::npos);
  REQUIRE(shared != std::string::npos);
  CHECK(playBranch < fallthrough);
  CHECK(fallthrough < hideBuild);
  CHECK(hideBuild < shared);
}

TEST_CASE("Ctrl+S and Default dirty use the live-vs-default comparison")
{
  const std::string presets = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsPresets.inc.cpp");
  REQUIRE(presets.find("LivePresetDirty(mVolumHasRecalledSnapshot, sounding, mVolumRecalledSnapshot)")
          != std::string::npos);
  REQUIRE(presets.find("bool NeuralAmpModeler::_VolumHandleSaveShortcut()") != std::string::npos);
  REQUIRE(presets.find("_VolumPromptSaveAs") != std::string::npos);
  REQUIRE(presets.find("kCtrlTagVoLumNameDialog") != std::string::npos);
}

TEST_CASE("Ctrl+S always prompts and may reassign the LIVE slot only")
{
  const std::string presets = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsPresets.inc.cpp");
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  REQUIRE(presets.find("bool NeuralAmpModeler::_VolumHandleSaveShortcut()") != std::string::npos);
  REQUIRE(presets.find("_VolumPromptSaveAs()") != std::string::npos);
  REQUIRE(presets.find("SaveDialogSeedName") != std::string::npos);
  CHECK(presets.find("AssignMidiSound") == std::string::npos);
  REQUIRE(runtime.find("_VolumReassignLivePlaySlotAfterSave(int slot)") != std::string::npos);
  REQUIRE(runtime.find("FirstFreeMidiSoundSlot") != std::string::npos);

  // The edit source and the mode are read when the prompt opens, before a new
  // preset id is minted; the commit asks the pure rule with both.
  const auto prompt = presets.find("void NeuralAmpModeler::_VolumPromptSaveAs");
  REQUIRE(prompt != std::string::npos);
  const auto show = presets.find("->Show(", prompt);
  REQUIRE(show != std::string::npos);
  const std::string opening = presets.substr(prompt, show - prompt);
  CHECK(opening.find("const volum::UiMode modeAtStart = mVolumUiMode;") != std::string::npos);
  CHECK(opening.find("const volum::content::MidiSoundAssignment editSource{ownerKey, mVolumActivePresetId};")
        != std::string::npos);
  CHECK(presets.find("origin, modeAtStart, volum::content::MidiSoundAtSlot(", show) != std::string::npos);
  CHECK(presets.find("const int retargetSlot = retarget ? liveSlot : -1;", show) != std::string::npos);
}

TEST_CASE("Only the save prompt may move a PLAY switch: Manage and the preset menu pass -1")
{
  // No default argument: a caller that does not decide must not move a switch.
  const std::string header = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.h");
  CHECK(header.find("int _VolumSavePresetAs(const std::string& name, int retargetSlot);") != std::string::npos);
  CHECK(header.find("void _VolumOverwritePreset(int index, int retargetSlot);") != std::string::npos);

  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  CHECK(layout.find("return pPlugin->_VolumSavePresetAs(name, -1);") != std::string::npos);
  CHECK(layout.find("pPlugin->_VolumOverwritePreset(index, -1);") != std::string::npos);
  CHECK(layout.find("pPlugin->_VolumOverwritePreset(userIdx, -1);") != std::string::npos);

  // Every call site in the plugin sources is one of these; anything else is a new
  // path that has to decide through volum::SaveRetargetsLiveSlot first.
  const std::vector<std::string> allowed = {
    "_VolumSavePresetAs(const std::string& name, int retargetSlot)",
    "_VolumOverwritePreset(int index, int retargetSlot)",
    "_VolumSavePresetAs(name, retargetSlot)",
    "_VolumOverwritePreset(overwriteIdx, retargetSlot)",
    "_VolumSavePresetAs(name, -1)",
    "_VolumOverwritePreset(index, -1)",
    "_VolumOverwritePreset(userIdx, -1)",
  };
  int scanned = 0;
  int calls = 0;
  for (const auto& entry : std::filesystem::directory_iterator(RepoRoot() / "NeuralAmpModeler"))
  {
    const auto ext = entry.path().extension();
    if (!entry.is_regular_file() || (ext != ".h" && ext != ".cpp"))
      continue;
    ++scanned;
    const std::string text = ReadText(entry.path());
    for (const char* fn : {"_VolumSavePresetAs(", "_VolumOverwritePreset("})
      for (auto at = text.find(fn); at != std::string::npos; at = text.find(fn, at + 1))
      {
        ++calls;
        const std::string call = text.substr(at, text.find(')', at) + 1 - at);
        INFO(entry.path().filename().string() << ": " << call);
        CHECK(std::find(allowed.begin(), allowed.end(), call) != allowed.end());
      }
  }
  // .inc.cpp ends in .cpp, so the tail-included plugin bodies are in the scan:
  // two declarations, two definitions, two prompt calls, three -1 callers.
  CHECK(scanned > 50);
  CHECK(calls == 9);
}

TEST_CASE("Preset delete confirmation is planned with the PLAY switches that hold it")
{
  const std::string repair = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumRigRepair.inc.cpp");
  const auto plan = repair.find("std::string NeuralAmpModeler::_VolumPlanLibraryDelete(");
  REQUIRE(plan != std::string::npos);
  const auto end = repair.find("\n}", plan);
  REQUIRE(end != std::string::npos);
  const std::string body = repair.substr(plan, end - plan);
  CHECK(body.find("item.playSwitches.push_back(volum::PlayProgramLabel(program).c_str());") != std::string::npos);
  CHECK(body.find("MidiSlotsHoldingSound(volum::content::GlobalContentStore().reg(), _VolumActiveOwnerKey(), id)")
        != std::string::npos);
  CHECK(body.find("PlanDelete(_VolumSnapshotSoundingRig(), item, labels)") != std::string::npos);
}

TEST_CASE("Add this sound does not retarget the last Factory PLAY slot")
{
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  REQUIRE(runtime.find("FirstFreeMidiSoundSlot") != std::string::npos);
  REQUIRE(runtime.find("void NeuralAmpModeler::_VolumAddHeardPlaySound()") != std::string::npos);
  REQUIRE(runtime.find("AddHeardNeedsSaveAs") != std::string::npos);
  REQUIRE(runtime.find("AddHeardMarksLive") != std::string::npos);
  // A tweaked Factory slot used to be overwritten: the save moved the LIVE switch onto
  // the new copy, so finish() found it assigned and added nothing.
  REQUIRE(runtime.find("_VolumPromptSaveAs(finish, volum::SaveOrigin::AddSound)") != std::string::npos);
  const auto finish = runtime.find("auto finish = [this]()");
  REQUIRE(finish != std::string::npos);
  const auto finishEnd = runtime.find("_VolumPromptSaveAs(finish, volum::SaveOrigin::AddSound)", finish);
  REQUIRE(finishEnd != std::string::npos);
  CHECK(runtime.substr(finish, finishEnd - finish).find("mVolumLastRecalledPlaySlot = slot") != std::string::npos);
}

TEST_CASE("Every name prompt uses the shared name dialog; only numeric boxes stay native")
{
  // Manage new / rename and the builder's amp name / cab labels used iPlug's text
  // entry, which has no word keys, no undo and commits on focus loss.
  const std::string overlay = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCustomOverlay.h");
  const auto start = overlay.find("void StartTextEntry(");
  REQUIRE(start != std::string::npos);
  const auto native = overlay.find("->CreateTextEntry(", start);
  REQUIRE(native != std::string::npos);
  const std::string beforeNative = overlay.substr(start, native - start);
  CHECK(beforeNative.find("!IsIrValueTarget(target) && mNamePrompt") != std::string::npos);
  CHECK(beforeNative.find("return;") != std::string::npos);

  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto wire = layout.find("overlay->SetNamePromptCallback(");
  REQUIRE(wire != std::string::npos);
  CHECK(layout.substr(wire, 700).find("->ShowName(") != std::string::npos);

  const std::string bar = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPresetBar.h");
  CHECK(bar.find("CreateTextEntry(") == std::string::npos);
}

TEST_CASE("Name dialog keys and caret blink repaint the box, not the whole window")
{
  // iPlug repaints a dirty control's whole rect and every control under it. The
  // dialog used to span the window, so each key repainted the entire UI.
  const std::string dialog = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNameDialog.h");
  const auto ctor = dialog.find("explicit VoLumNameDialogControl(const IRECT& fullBounds)");
  REQUIRE(ctor != std::string::npos);
  const std::string ctorBody = dialog.substr(ctor, 220);
  CHECK(ctorBody.find(": IControl(BoxFor(fullBounds).GetPadded(5.f))") != std::string::npos);
  CHECK(ctorBody.find("SetTargetRECT(fullBounds);") != std::string::npos);
  CHECK(dialog.find("class VoLumNameDialogScrimControl") != std::string::npos);
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto scrim = layout.find("new VoLumNameDialogScrimControl(b)");
  const auto dlg = layout.find("AttachControl(nameDlg, kCtrlTagVoLumNameDialog)");
  REQUIRE(scrim != std::string::npos);
  REQUIRE(dlg != std::string::npos);
  CHECK(scrim < dlg);
  CHECK(layout.find("nameDlg->SetScrim(nameScrim);") != std::string::npos);
}

TEST_CASE("H peels Pack before it closes Settings")
{
  // This used to be pinned as "the Pack branch appears before the Settings
  // branch in the H handler". Hotkey routing is now one decision function
  // (volum::keyboard::RouteKey), so the invariant is asked directly instead of
  // inferred from the order two strings happen to appear in a file.
  using volum::keyboard::KeyConsumer;
  using volum::keyboard::KeyKind;
  using volum::keyboard::OverlayStack;
  using volum::keyboard::RouteKey;

  OverlayStack packOverSettings;
  packOverSettings.settings = true;
  packOverSettings.pack = true;
  CHECK(RouteKey(packOverSettings, KeyKind::HotkeyH) == KeyConsumer::CloseOverlay);
  CHECK(volum::keyboard::TopOverlay(packOverSettings) == volum::keyboard::OverlayId::Pack);

  OverlayStack settingsOnly;
  settingsOnly.settings = true;
  CHECK(RouteKey(settingsOnly, KeyKind::HotkeyH) == KeyConsumer::CloseOverlay);
  CHECK(volum::keyboard::TopOverlay(settingsOnly) == volum::keyboard::OverlayId::Settings);
}

TEST_CASE("Name dialog is a view over the model: only Enter and Save commit")
{
  // The decisions live in VoLumNameDialogModel.h (test_volum_name_dialog.cpp).
  // These pins keep the control from growing its own again.
  CHECK(volum::custom::NormalizePresetName("  Lead  ") == "Lead");
  const std::string dialog = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNameDialog.h");
  const auto complete = dialog.find("void OnTextEntryCompletion");
  REQUIRE(complete != std::string::npos);
  const auto completeEnd = dialog.find("\n  }", complete);
  REQUIRE(completeEnd != std::string::npos);
  const std::string completion = dialog.substr(complete, completeEnd - complete);
  CHECK(completion.find("ApplyTextEntryCompletion") != std::string::npos);
  CHECK(completion.find("Commit") == std::string::npos);
  // No iPlug text entry: it reports only on completion and eats the Cancel click.
  CHECK(dialog.find("->CreateTextEntry(") == std::string::npos);
  CHECK(dialog.find("volum::name_dialog::LabelText(label)") != std::string::npos);
  CHECK(dialog.find("std::move(mOnSave)") != std::string::npos);

  // The overwrite target is resolved by id inside the commit callback, never an
  // index captured when the dialog opened.
  const std::string presets = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsPresets.inc.cpp");
  const auto prompt = presets.find("void NeuralAmpModeler::_VolumPromptSaveAs");
  REQUIRE(prompt != std::string::npos);
  const auto commit = presets.find(
    "[this, after, origin, currentName, currentId, modeAtStart, editSource, ownerKey](const std::string& name)",
    prompt);
  REQUIRE(commit != std::string::npos);
  CHECK(presets.find("PresetIndexByIdForOwner(_VolumActiveOwnerKey(), currentId)", commit) != std::string::npos);
  CHECK(presets.find("currentUserIdx", prompt) == std::string::npos);

  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto route = layout.find("case KeyConsumer::NameDialogKey:");
  REQUIRE(route != std::string::npos);
  CHECK(layout.substr(route, 200).find("dlg->OnKeyDown(0.f, 0.f, key);") != std::string::npos);
  CHECK(layout.find("mVolumUiMode == volum::UiMode::Play && !nameDialogOpen") != std::string::npos);
}

TEST_CASE("Plugins ignore standalone volumUiMode in the machine file")
{
  const std::string scene = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsScene.inc.cpp");
  const auto load = scene.find("void NeuralAmpModeler::_VolumLoadSettingsFromFile()");
  REQUIRE(load != std::string::npos);
  const auto apply = scene.find("UiModeFromMachineSettings(true, j, mVolumUiMode)", load);
  REQUIRE(apply != std::string::npos);
  const auto midi = scene.find("MidiChannelFromMachineSettings(true, j,", load);
  REQUIRE(midi != std::string::npos);
  const auto recallCc = scene.find("MidiRecallCcFromMachineSettings(true, j,", load);
  REQUIRE(recallCc != std::string::npos);
  const auto guard = scene.rfind("#if defined(APP_API)", apply);
  REQUIRE(guard != std::string::npos);
  CHECK(scene.find("#endif", guard) > apply);
  CHECK(scene.find("#endif", guard) > midi);
  CHECK(scene.find("#endif", guard) > recallCc);
  CHECK(scene.find("j.contains(\"midiCh\")", load) == std::string::npos);
  const auto setLite = scene.find("void NeuralAmpModeler::_VolumSetLiteMode(bool lite)");
  const auto owner = scene.find("std::string NeuralAmpModeler::_VolumActiveOwnerKey()");
  REQUIRE(setLite != std::string::npos);
  REQUIRE(owner != std::string::npos);
  CHECK(setLite < owner);
  CHECK(scene.substr(setLite, owner - setLite).find("_VolumSaveLiteMode();") != std::string::npos);
  CHECK(scene.substr(setLite, owner - setLite).find("_VolumSaveSettingsToFile") == std::string::npos);
}

TEST_CASE("PLAY picker, Settings MIDI, and Pack share ListWheelDelta")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiSoundPicker.h");
  const std::string pack = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPackOverlay.h");
  CHECK(play.find("ListWheelDelta(d, kPickerRowH)") != std::string::npos);
  CHECK(tabs.find("ListWheelDelta(d, kRowH)") != std::string::npos);
  CHECK(pack.find("ListWheelDelta(d, kRowH)") != std::string::npos);
}

TEST_CASE("Degenerate dual heal only rewrites centered inverted pans")
{
  volum::VoLumAmpSettings s;
  s.dualAmpActive = true;
  s.supportPolarityInvert = true;
  s.mainAmpPan = 0.0;
  s.supportAmpPan = 0.0;
  CHECK(volum::DegenerateDualNeedsPanHeal(s));
  s.mainAmpPan = -1.0;
  s.supportAmpPan = 1.0;
  CHECK_FALSE(volum::DegenerateDualNeedsPanHeal(s));
  s.mainAmpPan = 0.0;
  s.supportAmpPan = 0.0;
  s.supportPolarityInvert = false;
  CHECK_FALSE(volum::DegenerateDualNeedsPanHeal(s));
}

TEST_CASE("BUILD preset menu hides an empty User section")
{
  const std::string menus = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumAmpMenus.inc.cpp");
  REQUIRE(menus.find("if (!presets.empty())") != std::string::npos);
  REQUIRE(menus.find("No user presets yet") == std::string::npos);
}

TEST_CASE("PLAY art sits above the name banner")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  REQUIRE(play.find("static constexpr float kBannerH = 58.f;") != std::string::npos);
  REQUIRE(play.find("stage.B - kBannerH") != std::string::npos);
  REQUIRE(play.find("IRECT BannerRect()") != std::string::npos);
  REQUIRE(play.find("DrawCachedStageArt") != std::string::npos);
}

TEST_CASE("Header chrome: name center, PLAY/BUILD on the tool rail")
{
  const auto h = volum::LayoutHeaderChrome(178.f, 900.f, 0.f);
  CHECK(h.plateB == doctest::Approx(46.f));
  CHECK(h.inkT == doctest::Approx(10.f));
  CHECK(h.inkB == doctest::Approx(36.f));
  CHECK(h.inkT == doctest::Approx((h.plateB - 26.f) * 0.5f));
  CHECK(h.toggleL == doctest::Approx(721.f));
  CHECK(h.toggleR == doctest::Approx(765.f));
  CHECK(h.presetL == doctest::Approx(419.f));
  CHECK(h.presetR == doctest::Approx(659.f));
  CHECK(h.saveL > h.presetR);
  CHECK(h.saveR < h.toggleL);
  CHECK(h.saveR - h.saveL >= 44.f);
  CHECK(h.tunerL == doctest::Approx(778.f));
  CHECK(h.gearR == doctest::Approx(882.f));
  CHECK(h.toggleR + volum::kHeaderToolGap == doctest::Approx(h.tunerL));
  CHECK(h.cabBandT == doctest::Approx(56.f));
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  CHECK(layout.find("LayoutHeaderChrome(mainL, mainR, b.T)") != std::string::npos);
  CHECK(layout.find("VoLumBuildHeaderPlateControl") != std::string::npos);
  CHECK(layout.find("VoLumSettingsVertRuleControl(IRECT(mainR - 125.f") == std::string::npos);
}

TEST_CASE("PLAY header is wordmark-only; rail Add matches empty-state copy")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const auto hdr = play.find("void DrawHeader(IGraphics& g)");
  const auto empty = play.find("void DrawEmpty(IGraphics& g)");
  REQUIRE(hdr != std::string::npos);
  REQUIRE(empty != std::string::npos);
  REQUIRE(hdr < empty);
  const std::string header = play.substr(hdr, empty - hdr);
  CHECK(header.find("FillVGradient") != std::string::npos);
  CHECK(header.find("g.DrawLine(VoLumColors::FRAME, h.L, h.B, h.R, h.B)") != std::string::npos);
  CHECK(header.find("MIDI IN") == std::string::npos);
  CHECK(header.find("kSidebarW") != std::string::npos);
  CHECK(header.find("volum::kHeaderRail") != std::string::npos);
  CHECK(header.find("LayoutHeaderChrome") != std::string::npos);
  CHECK(play.find("mPlusAddsHeard ? \"+   Add this sound\" : \"+   Add Sound\"") != std::string::npos);
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto hidePreset = layout.find("preset->Hide(mVolumUiMode == volum::UiMode::Play)");
  CHECK(hidePreset != std::string::npos);
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  CHECK(layout.find("kCtrlTagVoLumHeaderPlate") != std::string::npos);
  CHECK(layout.find("plate->Hide(mVolumUiMode == volum::UiMode::Play)") != std::string::npos);
  CHECK(runtime.find("plate->Hide(mode == volum::UiMode::Play)") != std::string::npos);
}

TEST_CASE("PLAY rail follows the LIVE slot instead of pinning it")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(play.find("void EnsureActiveRowVisible()") != std::string::npos);
  CHECK(play.find("if (lastSlot != prevSlot)") != std::string::npos);
  CHECK(play.find("volum::scroll::ScrollToReveal") != std::string::npos);
  CHECK(play.find("bool sticky") == std::string::npos);
  CHECK(play.find("RailRowRect(int index, bool") == std::string::npos);
  CHECK(play.find("if (active && !hovered)") == std::string::npos);
  CHECK(play.find("row.B - 23.f") != std::string::npos);
  CHECK(play.find("FitTextToWidth") != std::string::npos);
  CHECK(play.find("mCurTip") != std::string::npos);
}

TEST_CASE("BUILD status row shares one line under the sections, status left and hint right")
{
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumNightAtlasMap.inc.cpp");
  const std::string footer = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumCoreControls.h");
  const std::string hint = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumKeyboardNav.h");
  const auto footerClass = footer.find("class VoLumFooterControl");
  const auto hintClass = hint.find("class VoLumKeyboardHintControl");
  REQUIRE(footerClass != std::string::npos);
  REQUIRE(hintClass != std::string::npos);
  const std::string footerBody = footer.substr(footerClass, 3400);
  const std::string hintBody = hint.substr(hintClass, 1200);
  // Clear of the sections above, inside the window, and clear of each other: a long
  // capture name must not run into the shortcuts.
  CHECK(volum::line::kStatusT >= volum::line::kSectionB);
  CHECK(volum::line::kStatusB <= 600.f);
  CHECK(layout.find("VoLumFooterControl(IRECT(volum::line::kLineL, kStatusT, 290.f, kStatusB))") != std::string::npos);
  CHECK(layout.find("VoLumKeyboardHintControl(IRECT(290.f, kStatusT, volum::line::kLineR, kStatusB))")
        != std::string::npos);
  CHECK(hintBody.find("mRECT.W() - 6.f") != std::string::npos); // the gap between them
  // A warning is wider than two file names: the hint makes room for all of it.
  CHECK(layout.find("footer->SetAlertRoom(340.f, [hint](float right) { hint->SetLeft(right); });")
        != std::string::npos);
  CHECK(footerBody.find("FitTextToWidth") != std::string::npos);
  CHECK(footerBody.find("volum::textfit::FitPair(") != std::string::npos); // both Dual Amp captures
  CHECK(footerBody.find("void SetStatus(const char* text, bool alert)") != std::string::npos);
  CHECK(hintBody.find("FillRoundRect") == std::string::npos);
  CHECK(hintBody.find("FitTextToWidth") != std::string::npos);
  const std::string plugin = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  CHECK(plugin.find("SetStatus(\"Output safety active - lower output or wet mix\", true)") != std::string::npos);
}

TEST_CASE("Settings MIDI hide resets to the footswitch board and Escape pops first")
{
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  const auto hideFn = controls.find("void HideAnimated(bool hide)");
  const auto reset = controls.find("ResetToBoard()", hideFn);
  const auto hideKids = controls.find("ForAllChildrenFunc([hide]", hideFn);
  REQUIRE(hideFn != std::string::npos);
  REQUIRE(reset != std::string::npos);
  REQUIRE(hideKids != std::string::npos);
  CHECK(reset < hideKids);

  const auto esc = controls.find("if (key.VK == kVK_ESCAPE)");
  const auto consume = controls.find("ConsumeEscape()", esc);
  const auto close = controls.find("HideAnimated(true);", esc);
  REQUIRE(esc != std::string::npos);
  REQUIRE(consume != std::string::npos);
  REQUIRE(close != std::string::npos);
  CHECK(consume < close);

  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  REQUIRE(layout.find("page->ConsumeEscape()") != std::string::npos);
  REQUIRE(layout.find("ConsumePlayKey(key)") != std::string::npos);
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(play.find("bool ConsumePlayKey(const IKeyPress& key)") != std::string::npos);

  const std::string tabs = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitch.h");
  CHECK(tabs.find("bool ConsumeEscape()") != std::string::npos);
  CHECK(tabs.find("void ResetToBoard()") != std::string::npos);
  const auto hideOverride = tabs.find("void Hide(bool hide) override");
  REQUIRE(hideOverride != std::string::npos);
  const auto hideDraw = tabs.find("void Draw(IGraphics& g) override", hideOverride);
  REQUIRE(hideDraw != std::string::npos);
  const auto hideReset = tabs.find("ResetToBoard()", hideOverride);
  REQUIRE(hideReset != std::string::npos);
  CHECK(hideReset < hideDraw);
  CHECK(tabs.find("if (hide && (mScreen != kScreenBoard || mDragging))") != std::string::npos);
  CHECK(tabs.find("FlashEmptyHint()") != std::string::npos);
  // A click on a switch with nothing to choose pulses the reason instead of
  // opening an empty picker.
  const auto click = tabs.find("// A click lands only where it started");
  const auto flash = tabs.find("FlashEmptyHint();", click);
  const auto open = tabs.find("OpenPicker(from);", click);
  REQUIRE(click != std::string::npos);
  REQUIRE(flash != std::string::npos);
  REQUIRE(open != std::string::npos);
  CHECK(flash < open);
  CHECK(tabs.find("if (mChoices.empty())") != std::string::npos);
}

TEST_CASE("Settings MIDI callbacks are wired after the page attaches")
{
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto attach = layout.find("AttachControl(settingsPage, kCtrlTagSettingsBox)");
  const auto setMidi = layout.find("settingsPage->SetMidiCallbacks([pPlugin](int channel)");
  REQUIRE(attach != std::string::npos);
  REQUIRE(setMidi != std::string::npos);
  CHECK(attach < setMidi);
  const std::string controls = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModelerControls.h");
  CHECK(controls.find("_ApplyMidiWiring()") != std::string::npos);
}

TEST_CASE("Add picker lands on 0 when every program number is taken")
{
  CHECK(volum::AddPickerStartSlot(-1) == 0);
  CHECK(volum::AddPickerStartSlot(7) == 7);
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(play.find("OpenPicker(volum::AddPickerStartSlot(FirstFreeSlot()), true);") != std::string::npos);
}

TEST_CASE("Empty PLAY NAM stomps do not take a bypass click")
{
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  const auto guard = play.find("if (!mFxAvailable[(size_t)i])");
  const auto bypass = play.find("mBypass(volum::kPlayBypassParamNames");
  REQUIRE(guard != std::string::npos);
  REQUIRE(bypass != std::string::npos);
  CHECK(guard < bypass);
  REQUIRE(play.find("if (mod.R)") != std::string::npos);
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  REQUIRE(runtime.find("PlayNamCaptureAssigned(GetParam(kPreNam1Capture)->Int())") != std::string::npos);
  CHECK(runtime.find("fxAvailable[VoLumPlaySurfaceControl::Nam1] = mPreModel[0] != nullptr") == std::string::npos);
  REQUIRE(runtime.find("_ClearVoLumKnobSelection()") != std::string::npos);
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  REQUIRE(layout.find("PlayStompCanBypass(stomp,") != std::string::npos);
}

TEST_CASE("PLAY OUT meter follows the output peak")
{
  const std::string plugin = ReadText(RepoRoot() / "NeuralAmpModeler" / "NeuralAmpModeler.cpp");
  const std::string runtime = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlayRuntime.inc.cpp");
  const std::string play = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
  CHECK(plugin.find("mVolumPlayOutPeak.store") != std::string::npos);
  CHECK(plugin.find("kCtrlTagVoLumPlayMasterFader") != std::string::npos);
  CHECK(runtime.find("SetOutPeak(") != std::string::npos);
  CHECK(play.find("DrawMeter(g, false)") != std::string::npos);
  CHECK(play.find("DrawMeter(g, true)") == std::string::npos);
}

TEST_CASE("Settings MIDI and PLAY copy stay in Josefin's glyph set")
{
  auto noHigh = [](const std::filesystem::path& path) {
    const std::string text = ReadText(path);
    for (unsigned char c : text)
      CHECK(c < 0x80);
  };
  noHigh(RepoRoot() / "NeuralAmpModeler" / "VoLumSettingsTabs.h");
  noHigh(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitch.h");
  noHigh(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitchDraw.h");
  noHigh(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiFootswitchModel.h");
  noHigh(RepoRoot() / "NeuralAmpModeler" / "VoLumMidiSoundPicker.h");
  noHigh(RepoRoot() / "NeuralAmpModeler" / "VoLumPlaySurface.h");
}

TEST_CASE("P toggles BUILD and PLAY in standalone and plugin")
{
  CHECK(volum::keyboard::IsUiModeToggleKey('p', false, false));
  CHECK(volum::keyboard::IsUiModeToggleKey('P', false, false));
  CHECK_FALSE(volum::keyboard::IsUiModeToggleKey('p', true, false)); // Ctrl+P stays free for hosts
  CHECK_FALSE(volum::keyboard::IsUiModeToggleKey('p', false, true));
  CHECK_FALSE(volum::keyboard::IsUiModeToggleKey(' ', false, false)); // Space is the DAW transport

  // Checked before PLAY swallows keys, skipped while a name is typed or an overlay is up.
  const std::string layout = ReadText(RepoRoot() / "NeuralAmpModeler" / "VoLumLayoutBuild.inc.cpp");
  const auto toggle = layout.find("IsUiModeToggleKey(key.VK, key.C, key.A) && !nameDialogOpen");
  const auto playBranch = layout.find("if (mVolumUiMode == volum::UiMode::Play && !nameDialogOpen)");
  REQUIRE(toggle != std::string::npos);
  REQUIRE(playBranch != std::string::npos);
  CHECK(toggle < playBranch);
  CHECK(layout.find(
          "_VolumSetUiMode(mVolumUiMode == volum::UiMode::Play ? volum::UiMode::Build : volum::UiMode::Play)", toggle)
        < playBranch);
}
