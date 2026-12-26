#include "third_party/doctest.h"

#include "VoLumAmpSettingsJson.h"
#include "VoLumChunkIdTail.h"
#include "VoLumPlayLight.h"
#include "VoLumPlayModel.h"
#include "VoLumScroll.h"
#include "VoLumStageArtCache.h"
#include "volum_factory_bank.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <utility>
#include <vector>

namespace
{
std::string ReadPlaySource(const char* name)
{
  const auto path = std::filesystem::path(__FILE__).parent_path().parent_path() / name;
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  std::string text = ss.str();
  text.erase(std::remove(text.begin(), text.end(), '\r'), text.end()); // CRLF checkouts
  return text;
}
} // namespace

TEST_CASE("PLAY rail rows compare every field, so SetData never keeps a stale row")
{
  // SetData stores a row only when operator== reports a change. These bindings stop compiling when a
  // field is added: add it to operator== and to the mutations below, then fix the count here.
  [[maybe_unused]] auto [ampId, presetId, presetName, ampName, factory, art, customArt] = volum::SoundChoice{};
  [[maybe_unused]] auto [slot, sound, valid] = volum::PlaySlot{};

  const volum::SoundChoice base{"a", "p", "n", "amp", false, 1, false};
  const std::vector<std::function<void(volum::SoundChoice&)>> soundMutations = {
    [](volum::SoundChoice& s) { s.ampId = "b"; },      [](volum::SoundChoice& s) { s.presetId = "q"; },
    [](volum::SoundChoice& s) { s.presetName = "m"; }, [](volum::SoundChoice& s) { s.ampName = "other"; },
    [](volum::SoundChoice& s) { s.factory = true; },   [](volum::SoundChoice& s) { s.art = 2; },
    [](volum::SoundChoice& s) { s.customArt = true; },
  };
  for (size_t i = 0; i < soundMutations.size(); ++i)
  {
    CAPTURE(i);
    volum::SoundChoice changed = base;
    soundMutations[i](changed);
    CHECK_FALSE(changed == base);
  }
  const volum::PlaySlot slotBase{3, base, true};
  volum::PlaySlot other = slotBase;
  other.slot = 4;
  CHECK_FALSE(other == slotBase);
  other = slotBase;
  other.sound.art = 9;
  CHECK_FALSE(other == slotBase);
  other = slotBase;
  other.valid = false;
  CHECK_FALSE(other == slotBase);
  CHECK(volum::PlaySlot{slotBase} == slotBase);
}

TEST_CASE("Fresh installs and 1.2.x upgrades open on PLAY with the BUILD tip")
{
  CHECK(volum::kFirstRunUiMode == volum::UiMode::Play);
  // A 1.2.x volum-settings.json has no volumUiMode: the standalone keeps the
  // constructor default instead of reading it as BUILD.
  const nlohmann::json v12 = {{"version", 6}, {"midiCh", 0}};
  CHECK(volum::UiModeFromMachineSettings(true, v12, volum::kFirstRunUiMode) == volum::UiMode::Play);
  CHECK(volum::UiModeFromMachineSettings(true, nlohmann::json::object(), volum::kFirstRunUiMode)
        == volum::UiMode::Play);
  CHECK(volum::UiModeFromMachineSettings(true, nlohmann::json(), volum::kFirstRunUiMode) == volum::UiMode::Play);

  CHECK_FALSE(volum::BuildTipSeenFromJson(v12));
  CHECK_FALSE(volum::BuildTipSeenFromJson({{"buildTipSeen", false}}));
  CHECK_FALSE(volum::BuildTipSeenFromJson({{"buildTipSeen", "yes"}}));
  CHECK(volum::BuildTipSeenFromJson({{"buildTipSeen", true}}));

  CHECK(volum::ShowBuildTip(volum::UiMode::Play, false));
  CHECK_FALSE(volum::ShowBuildTip(volum::UiMode::Build, false));
  CHECK_FALSE(volum::ShowBuildTip(volum::UiMode::Play, true));

  const std::string header = ReadPlaySource("NeuralAmpModeler.h");
  CHECK(header.find("volum::UiMode mVolumUiMode = volum::kFirstRunUiMode;") != std::string::npos);
  // Projects saved before PLAY existed reopen in BUILD: a 1.2.x id-tail reads
  // uiMode "build" (above), and a chunk with no id-tail at all says so explicitly,
  // as does a headerless NAM-era chunk.
  const std::string unser = ReadPlaySource("Unserialization.cpp");
  const auto noTail = unser.find("if (!haveIdTail)\n    {");
  REQUIRE(noTail != std::string::npos);
  const auto noTailEnd = unser.find("\n    }", noTail + 10);
  CHECK(unser.substr(noTail, noTailEnd - noTail).find("mVolumUiMode = volum::UiMode::Build;") != std::string::npos);
  const auto headerless = unser.find("int NeuralAmpModeler::_UnserializeStateWithUnknownVersion(");
  REQUIRE(headerless != std::string::npos);
  const auto headerlessEnd = unser.find("\n}\n", headerless);
  CHECK(unser.substr(headerless, headerlessEnd - headerless).find("mVolumUiMode = volum::UiMode::Build;")
        != std::string::npos);
  // The first switch to BUILD, by any route, dismisses the tip for this machine.
  const std::string runtime = ReadPlaySource("VoLumPlayRuntime.inc.cpp");
  const auto setMode = runtime.find("void NeuralAmpModeler::_VolumSetUiMode(");
  REQUIRE(setMode != std::string::npos);
  const auto dismiss = runtime.find("_VolumSaveMachineBool(volum::kBuildTipSeenKey, true);", setMode);
  REQUIRE(dismiss != std::string::npos);
  CHECK(dismiss < runtime.find("\n}\n", setMode));
  CHECK(runtime.find("volum::ShowBuildTip(mode, mVolumBuildTipSeen)") != std::string::npos);
  const std::string scene = ReadPlaySource("VoLumSettingsScene.inc.cpp");
  CHECK(scene.find("mVolumBuildTipSeen = volum::BuildTipSeenFromJson(j);") != std::string::npos);
  // With no settings file at all the standalone starts on program 0, through the
  // MIDI recall path; a plugin never does (its project restore comes later).
  const auto load = scene.find("void NeuralAmpModeler::_VolumLoadSettingsFromFile()");
  REQUIRE(load != std::string::npos);
  const auto noFile = scene.find("_VolumNoteMachineKeysSynced();\n    return;", load);
  REQUIRE(noFile != std::string::npos);
  const std::string firstRun = scene.substr(load, noFile - load);
  const auto app = firstRun.rfind("#if defined(APP_API)");
  const auto enqueue = firstRun.rfind("mVolumMidiQueue.Enqueue(0);");
  REQUIRE(app != std::string::npos);
  REQUIRE(enqueue != std::string::npos);
  CHECK(app < enqueue);
  CHECK(firstRun.find("#endif", enqueue) != std::string::npos);
  CHECK(scene.find("j[volum::kBuildTipSeenKey] = mVolumBuildTipSeen;") != std::string::npos);
  const std::string layout = ReadPlaySource("VoLumLayoutBuild.inc.cpp");
  const auto toggle = layout.find("AttachControl(modeToggle, kCtrlTagVoLumModeToggle)");
  const auto tip = layout.find("AttachControl(buildTip, kCtrlTagVoLumBuildTip)");
  REQUIRE(toggle != std::string::npos);
  REQUIRE(tip != std::string::npos);
  CHECK(tip > toggle);
}

TEST_CASE("PLAY mode strings default to BUILD and round-trip valid values")
{
  CHECK(volum::UiModeFromString("") == volum::UiMode::Build);
  CHECK(volum::UiModeFromString("future") == volum::UiMode::Build);
  CHECK(volum::UiModeFromString("build") == volum::UiMode::Build);
  CHECK(volum::UiModeFromString("play") == volum::UiMode::Play);
  CHECK(std::string(volum::UiModeToString(volum::UiMode::Play)) == "play");

  volum::ChunkIdTail tail;
  CHECK(tail.uiMode == "build");
  tail.uiMode = "play";
  tail.lastPlaySlot = 7;
  CHECK(volum::IdTailFromJson(volum::IdTailToJson(tail)).uiMode == "play");
  CHECK(volum::IdTailFromJson(volum::IdTailToJson(tail)).lastPlaySlot == 7);
  tail.lastPlaySlot = -1;
  CHECK(volum::IdTailFromJson(volum::IdTailToJson(tail)).lastPlaySlot == -1);
  nlohmann::json oldTail = nlohmann::json::object();
  CHECK(volum::IdTailFromJson(oldTail).uiMode == "build");
  nlohmann::json standalone = {{"volumUiMode", "play"}};
  CHECK(volum::UiModeFromJson(standalone, "volumUiMode") == volum::UiMode::Play);
  CHECK(volum::UiModeFromJson(nlohmann::json::object(), "volumUiMode") == volum::UiMode::Build);
  CHECK(volum::UiModeFromMachineSettings(true, standalone, volum::UiMode::Build) == volum::UiMode::Play);
  CHECK(volum::UiModeFromMachineSettings(false, standalone, volum::UiMode::Build) == volum::UiMode::Build);
  CHECK(volum::UiModeFromMachineSettings(false, standalone, volum::UiMode::Play) == volum::UiMode::Play);
  CHECK(volum::UiModeFromMachineSettings(true, {{"volumUiMode", "build"}}, volum::UiMode::Play)
        == volum::UiMode::Build);
  nlohmann::json midi = {{"midiCh", 7}};
  CHECK(volum::MidiChannelFromJson(midi) == 7);
  CHECK(volum::MidiChannelFromJson(nlohmann::json::object(), 3) == 3);
  CHECK(volum::MidiChannelFromJson({{"midiCh", 99}}) == 16);
  CHECK(volum::MidiChannelFromMachineSettings(true, midi, 0) == 7);
  CHECK(volum::MidiChannelFromMachineSettings(false, midi, 0) == 0);
  CHECK(volum::MidiChannelFromMachineSettings(false, midi, 12) == 12);
  nlohmann::json cc = {{"midiRecallCc", 20}};
  CHECK(volum::MidiRecallCcFromJson(cc) == 20);
  CHECK(volum::MidiRecallCcFromJson(nlohmann::json::object()) == volum::kMidiRecallCcDefault);
  CHECK(volum::MidiRecallCcFromJson(nlohmann::json::object(), 74) == 74);
  CHECK(volum::MidiRecallCcFromJson({{"midiRecallCc", 0}}) == 0);
  CHECK(volum::MidiRecallCcFromJson({{"midiRecallCc", 119}}) == 119);
  CHECK(volum::MidiRecallCcFromJson({{"midiRecallCc", 120}}) == volum::kMidiRecallCcDefault);
  CHECK(volum::MidiRecallCcFromJson({{"midiRecallCc", 123}}) == volum::kMidiRecallCcDefault);
  CHECK(volum::MidiRecallCcFromJson({{"midiRecallCc", -2}}) == volum::kMidiRecallCcDefault);
  CHECK(volum::MidiRecallCcFromMachineSettings(true, cc, volum::kMidiRecallCcDefault) == 20);
  CHECK(volum::MidiRecallCcFromMachineSettings(false, cc, volum::kMidiRecallCcDefault) == volum::kMidiRecallCcDefault);
  CHECK(volum::MidiRecallCcFromMachineSettings(false, cc, 74) == 74);
  nlohmann::json slot = {{"lastPlaySlot", 7}};
  CHECK(volum::LastPlaySlotFromJson(slot) == 7);
  CHECK(volum::LastPlaySlotFromJson(nlohmann::json::object(), -1) == -1);
  CHECK(volum::LastPlaySlotFromJson(nlohmann::json::object(), 3) == 3);
  CHECK(volum::LastPlaySlotFromJson({{"lastPlaySlot", 99}}) == 99);
  CHECK(volum::LastPlaySlotFromJson({{"lastPlaySlot", 200}}) == 127);
  CHECK(volum::LastPlaySlotFromJson({{"lastPlaySlot", -9}}) == -1);
  CHECK(volum::LastPlaySlotFromJson({{"lastPlaySlot", 7.5}}) == -1);
  CHECK(volum::LastPlaySlotFromMachineSettings(true, slot, -1) == 7);
  CHECK(volum::LastPlaySlotFromMachineSettings(false, slot, -1) == -1);
  CHECK(volum::LastPlaySlotFromMachineSettings(false, slot, 3) == 3);
  CHECK(volum::ActionForUiModeTransition(volum::UiMode::Build, volum::UiMode::Play)
        == volum::UiModeTransitionAction::RefreshOnly);
}

TEST_CASE("PLAY stomps own exactly the eight performance bypass parameters")
{
  const std::array<std::string, 8> expected = {"PrePitchActive", "PreCompActive", "PreNam1Active", "PreNam2Active",
                                               "ChorusActive",   "DelayActive",   "ReverbActive",  "TremoloActive"};
  for (size_t i = 0; i < expected.size(); ++i)
    CHECK(volum::kPlayBypassParamNames[i] == expected[i]);
  CHECK(volum::PlayStompCanBypass(0, 0, 0));
  CHECK(volum::PlayStompCanBypass(2, 4, 0));
  CHECK_FALSE(volum::PlayStompCanBypass(2, 0, 4));
  CHECK(volum::PlayStompCanBypass(3, 0, 2));
  CHECK_FALSE(volum::PlayStompCanBypass(3, 4, 0));
}

TEST_CASE("PLAY bypass indices are the params the eight bypass names belong to")
{
  // The per-tick PLAY refresh reads the stomps by index; the board click and
  // the 1-8 keys still go by name. Each index must be the param whose InitBool
  // gives it that name.
  const std::array<std::pair<int, const char*>, 8> enums = {{{kPrePitchActive, "kPrePitchActive"},
                                                             {kPreCompActive, "kPreCompActive"},
                                                             {kPreNam1Active, "kPreNam1Active"},
                                                             {kPreNam2Active, "kPreNam2Active"},
                                                             {kChorusActive, "kChorusActive"},
                                                             {kDelayActive, "kDelayActive"},
                                                             {kReverbActive, "kReverbActive"},
                                                             {kTremoloActive, "kTremoloActive"}}};
  const std::string plugin = ReadPlaySource("NeuralAmpModeler.cpp");
  for (size_t i = 0; i < enums.size(); ++i)
  {
    const std::string init =
      std::string("GetParam(") + enums[i].second + ")->InitBool(\"" + volum::kPlayBypassParamNames[i] + "\"";
    INFO(init);
    CHECK(volum::kPlayBypassParams[i] == enums[i].first);
    CHECK(plugin.find(init) != std::string::npos);
  }
  const std::string runtime = ReadPlaySource("VoLumPlayRuntime.inc.cpp");
  CHECK(runtime.find("GetParam(volum::kPlayBypassParams[i])->Bool()") != std::string::npos);
  CHECK(runtime.find("paramBool") == std::string::npos);
}

TEST_CASE("PLAY SetData inputs: unchanged rows do not repaint, any field change does")
{
  volum::PlaySlot slot;
  slot.slot = 4;
  slot.valid = true;
  slot.sound = {"factory:13", "preset_a", "Crunch Rhythm", "Soldano SLO100", false, 13, false};
  const std::vector<volum::PlaySlot> rail = {slot};

  // The idle tick rebuilds identical rows: nothing to repaint.
  std::vector<volum::PlaySlot> shown = rail;
  CHECK_FALSE(volum::AssignIfChanged(shown, std::vector<volum::PlaySlot>(rail)));
  std::string title = "THC Sunset";
  CHECK_FALSE(volum::AssignIfChanged(title, "THC Sunset"));
  bool dirty = true;
  CHECK_FALSE(volum::AssignIfChanged(dirty, true));

  // Every field of a row takes part.
  const std::vector<std::function<void(volum::PlaySlot&)>> edits = {
    [](volum::PlaySlot& s) { s.slot = 5; },
    [](volum::PlaySlot& s) { s.valid = false; },
    [](volum::PlaySlot& s) { s.sound.ampId = "factory:14"; },
    [](volum::PlaySlot& s) { s.sound.presetId = "preset_b"; },
    [](volum::PlaySlot& s) { s.sound.presetName = "Lead Boost"; },
    [](volum::PlaySlot& s) { s.sound.ampName = "THC Sunset"; },
    [](volum::PlaySlot& s) { s.sound.factory = true; },
    [](volum::PlaySlot& s) { s.sound.art = 14; },
    [](volum::PlaySlot& s) { s.sound.customArt = true; },
  };
  for (size_t i = 0; i < edits.size(); ++i)
  {
    INFO("edit " << i);
    auto next = rail;
    edits[i](next[0]);
    auto current = rail;
    CHECK(volum::AssignIfChanged(current, next));
    CHECK(current == next);
    CHECK_FALSE(volum::AssignIfChanged(current, next));
  }
  CHECK(volum::AssignIfChanged(title, "Soldano SLO100"));
  CHECK(title == "Soldano SLO100");
  CHECK(volum::AssignIfChanged(dirty, false));
}

TEST_CASE("PLAY SetData repaints only on a change, and the refresh builds the rail once")
{
  const std::string play = ReadPlaySource("VoLumPlaySurface.h");
  const auto data = play.find("void SetData(");
  REQUIRE(data != std::string::npos);
  const auto end = play.find("void OnRescale()", data);
  REQUIRE(end != std::string::npos);
  const std::string body = play.substr(data, end - data);
  CHECK(body.find("AssignIfChanged(mSlots, std::move(slots))") != std::string::npos);
  const auto gate = body.find("if (changed)");
  REQUIRE(gate != std::string::npos);
  CHECK(body.find("SetDirty(false);", gate) < gate + 30);
  size_t dirties = 0;
  for (auto at = body.find("SetDirty("); at != std::string::npos; at = body.find("SetDirty(", at + 1))
    ++dirties;
  CHECK(dirties == 1);
  CHECK(body.find("BuildPlaySlots") == std::string::npos);

  const std::string runtime = ReadPlaySource("VoLumPlayRuntime.inc.cpp");
  const auto refresh = runtime.find("void NeuralAmpModeler::_VolumRefreshPlaySurface()");
  REQUIRE(refresh != std::string::npos);
  const auto refreshEnd = runtime.find("void NeuralAmpModeler::", refresh + 1);
  const std::string refreshBody = runtime.substr(refresh, refreshEnd - refresh);
  size_t builds = 0;
  for (auto at = refreshBody.find("BuildPlaySlots("); at != std::string::npos;
       at = refreshBody.find("BuildPlaySlots(", at + 1))
    ++builds;
  CHECK(builds == 1);
  CHECK(refreshBody.find("volum::SoundIsAssigned(slots, owner, mVolumActivePresetId)") != std::string::npos);
}

TEST_CASE("PLAY bypass edits make a recalled snapshot dirty")
{
  volum::VoLumAmpSettings recalled;
  auto live = recalled;
  live.preCompActive = !recalled.preCompActive;
  CHECK(volum::IsPlaySnapshotDirty(true, live, recalled));
  CHECK_FALSE(volum::IsPlaySnapshotDirty(false, live, recalled));
}

TEST_CASE("midiSoundMap is ordered, replaceable, clearable, and persistent")
{
  volum::content::Registry registry;
  CHECK(volum::content::FirstFreeMidiSoundSlot(registry) == 0);
  CHECK(volum::content::AssignMidiSound(registry, 12, "factory:2", "factory:2:v1"));
  CHECK(volum::content::AssignMidiSound(registry, 3, "factory:1", "factory:1:v1"));
  CHECK(volum::content::AssignMidiSound(registry, 12, "factory:4", "factory:4:v1"));
  REQUIRE(registry.midiSoundMap.size() == 2);
  CHECK(registry.midiSoundMap.count(3) == 1);
  CHECK(registry.midiSoundMap.count(12) == 1);
  CHECK(registry.midiSoundMap.at(12).ampId == "factory:4"); // reassigned, not appended

  const auto restored = volum::content::RegistryFromJson(volum::content::RegistryToJson(registry));
  REQUIRE(restored.midiSoundMap.size() == 2);
  CHECK(restored.midiSoundMap.count(3) == 1);
  CHECK(restored.midiSoundMap.at(12).presetId == "factory:4:v1");

  CHECK(volum::content::ClearMidiSound(registry, 3));
  CHECK_FALSE(volum::content::ClearMidiSound(registry, 3));
  CHECK(volum::content::FirstFreeMidiSoundSlot(registry) == 0);
}

TEST_CASE("Insert among assigned PCs keeps the numbers and slides the Sounds")
{
  volum::content::Registry registry;
  REQUIRE(volum::content::AssignMidiSound(registry, 0, "factory:0", "a"));
  REQUIRE(volum::content::AssignMidiSound(registry, 2, "factory:1", "b"));
  REQUIRE(volum::content::AssignMidiSound(registry, 5, "factory:2", "c"));
  CHECK(volum::content::InsertMidiSoundAmongAssigned(registry, 5, 2));
  CHECK(registry.midiSoundMap.at(0).presetId == "a");
  CHECK(registry.midiSoundMap.at(2).presetId == "c");
  CHECK(registry.midiSoundMap.at(5).presetId == "b");
  CHECK(registry.midiSoundMap.count(1) == 0);
  CHECK(volum::content::SwapMidiSoundSlots(registry, 0, 2));
  CHECK(registry.midiSoundMap.at(0).presetId == "c");
  CHECK(registry.midiSoundMap.at(2).presetId == "a");

  volum::content::Registry dense;
  REQUIRE(volum::content::AssignMidiSound(dense, 0, "factory:0", "a"));
  REQUIRE(volum::content::AssignMidiSound(dense, 1, "factory:1", "b"));
  REQUIRE(volum::content::AssignMidiSound(dense, 2, "factory:2", "c"));
  REQUIRE(volum::content::AssignMidiSound(dense, 3, "factory:3", "d"));
  const auto beforeDense = dense.midiSoundMap;
  CHECK(volum::content::InsertMidiSoundAmongAssigned(dense, 3, 0));
  CHECK(dense.midiSoundMap.at(0).presetId == "d");
  CHECK(dense.midiSoundMap.at(1).presetId == "a");
  CHECK(dense.midiSoundMap.at(2).presetId == "b");
  CHECK(dense.midiSoundMap.at(3).presetId == "c");
  CHECK(dense.midiSoundMap.size() == 4);
  CHECK(volum::content::FollowLiveSlotAfterReorder(beforeDense, dense.midiSoundMap, 0) == 1);
  CHECK(volum::content::FollowLiveSlotAfterReorder(beforeDense, dense.midiSoundMap, -1) == -1);
}

TEST_CASE("MIDI JSON drops out-of-range slots and keeps amp-only rows")
{
  nlohmann::json j = {{"version", 4},
                      {"midiSoundMap", nlohmann::json::array({
                                         {{"slot", 3}, {"ampId", "factory:1"}, {"presetId", "factory:1:v1"}},
                                         {{"slot", 200}, {"ampId", "factory:2"}, {"presetId", "factory:2:v1"}},
                                         {{"slot", 4}, {"ampId", "factory:3"}, {"presetId", ""}},
                                       })}};
  bool healed = false;
  const auto r = volum::content::RegistryFromJson(j, &healed);
  CHECK(healed);
  CHECK(r.midiSoundMap.count(3) == 1);
  CHECK(r.midiSoundMap.count(200) == 0);
  CHECK(r.midiSoundMap.count(4) == 1);
  CHECK(r.midiSoundMap.at(4).presetId.empty());
}

TEST_CASE("Save dialog seed is New Preset or the current User name")
{
  CHECK(volum::SaveDialogSeedName(volum::PresetSaveAction::SaveUserCopy, "Lead")
        == std::string(volum::kSaveDialogNewPresetSeed));
  CHECK(volum::SaveDialogSeedName(volum::PresetSaveAction::OverwriteUser, "Lead") == "Lead");
  CHECK(volum::SaveDialogOverwritesCurrent("Lead", "Lead"));
  CHECK_FALSE(volum::SaveDialogOverwritesCurrent("Other", "Lead"));
}

TEST_CASE("PLAY slot helper distinguishes empty assigned and invalid slots in PC order")
{
  const auto factory = volum_test::ShippedFactoryPresets();
  volum::content::Registry registry;
  CHECK(volum::BuildPlaySlots(factory, registry).empty());

  volum::content::AssignMidiSound(registry, 9, "missing-amp", "missing-preset");
  volum::content::AssignMidiSound(registry, 2, "factory:7", "factory:7:v1");
  const auto slots = volum::BuildPlaySlots(factory, registry);
  REQUIRE(slots.size() == 2);
  CHECK(slots[0].slot == 2);
  CHECK(slots[0].valid);
  CHECK(slots[0].sound.presetName == "JCM800 Crunch");
  CHECK(slots[1].slot == 9);
  CHECK_FALSE(slots[1].valid);
  CHECK(slots[1].sound.presetName == "Invalid slot");
  CHECK(volum::FindAssignedSlot(slots, "factory:7", "factory:7:v1") == 2);
  CHECK(volum::FindAssignedSlot(slots, "missing-amp", "missing-preset") == -1);
}

TEST_CASE("User Sounds on a factory amp keep that amp's fractal art")
{
  const auto factory = volum_test::ShippedFactoryPresets();
  volum::content::Registry registry;
  volum::content::Preset user;
  user.id = "preset_lead";
  user.name = "Lead";
  registry.presetBanks["factory:7"] = {user};
  volum::SoundChoice choice;
  REQUIRE(volum::ResolveSound(factory, registry, "factory:7", "preset_lead", choice));
  CHECK_FALSE(choice.customArt);
  CHECK(choice.art == 7);
  CHECK(choice.factory == false);

  volum::content::AssignMidiSound(registry, 4, "factory:7", "preset_lead");
  const auto slots = volum::BuildPlaySlots(factory, registry);
  REQUIRE(slots.size() == 1);
  CHECK_FALSE(slots[0].sound.customArt);
  CHECK(slots[0].sound.art == 7);
}

TEST_CASE("PLAY arrows step only the slots a Program Change could actually recall")
{
  const auto factory = volum_test::ShippedFactoryPresets();
  volum::content::Registry registry;

  // Nothing assigned: the arrows have nowhere to go and must say so rather than
  // silently recalling slot 0.
  CHECK(volum::StepAssignedSlot(volum::BuildPlaySlots(factory, registry), -1, 1) == -1);
  CHECK(volum::StepAssignedSlot(volum::BuildPlaySlots(factory, registry), 4, -1) == -1);

  volum::content::AssignMidiSound(registry, 2, "factory:7", "factory:7:v1");
  volum::content::AssignMidiSound(registry, 5, "missing-amp", "missing-preset"); // hole that reads red
  volum::content::AssignMidiSound(registry, 9, "factory:3", "factory:3:v1");
  const auto slots = volum::BuildPlaySlots(factory, registry);

  // Nothing recalled yet: down starts at the top of the rail, up at the bottom.
  CHECK(volum::StepAssignedSlot(slots, -1, 1) == 2);
  CHECK(volum::StepAssignedSlot(slots, -1, -1) == 9);

  // 5 is assigned but unresolvable, so stepping jumps straight over it.
  CHECK(volum::StepAssignedSlot(slots, 2, 1) == 9);
  CHECK(volum::StepAssignedSlot(slots, 9, -1) == 2);

  // Wrap at both ends: the rail is short and holding Down means "the next one".
  CHECK(volum::StepAssignedSlot(slots, 9, 1) == 2);
  CHECK(volum::StepAssignedSlot(slots, 2, -1) == 9);

  // A slot that is not reachable any more (cleared, or gone invalid while live)
  // hands off to the neighbour in the direction of travel, not back to the start.
  CHECK(volum::StepAssignedSlot(slots, 5, 1) == 9);
  CHECK(volum::StepAssignedSlot(slots, 5, -1) == 2);
  CHECK(volum::StepAssignedSlot(slots, 40, 1) == 2); // past the end, so wrap
  CHECK(volum::StepAssignedSlot(slots, 0, -1) == 9); // before the start, so wrap

  // One reachable slot: stepping is a no-op that still resolves to that slot,
  // never to -1, so the key stays consumed instead of falling through to BUILD.
  volum::content::Registry one;
  volum::content::AssignMidiSound(one, 11, "factory:7", "factory:7:v1");
  const auto single = volum::BuildPlaySlots(factory, one);
  CHECK(volum::StepAssignedSlot(single, 11, 1) == 11);
  CHECK(volum::StepAssignedSlot(single, 11, -1) == 11);
}

TEST_CASE("SwapMidiSoundSlots exchanges program numbers and can move onto a hole")
{
  volum::content::Registry registry;
  REQUIRE(volum::content::AssignMidiSound(registry, 2, "factory:7", "factory:7:v1"));
  REQUIRE(volum::content::AssignMidiSound(registry, 9, "factory:3", "factory:3:v1"));

  CHECK_FALSE(volum::content::SwapMidiSoundSlots(registry, -1, 2));
  CHECK_FALSE(volum::content::SwapMidiSoundSlots(registry, 2, 128));
  CHECK(volum::content::SwapMidiSoundSlots(registry, 2, 2));
  CHECK(registry.midiSoundMap.at(2).ampId == "factory:7");

  REQUIRE(volum::content::SwapMidiSoundSlots(registry, 2, 9));
  CHECK(registry.midiSoundMap.at(2).ampId == "factory:3");
  CHECK(registry.midiSoundMap.at(9).ampId == "factory:7");

  REQUIRE(volum::content::SwapMidiSoundSlots(registry, 9, 4)); // 4 is empty: move, do not copy
  CHECK(registry.midiSoundMap.count(9) == 0);
  CHECK(registry.midiSoundMap.at(4).ampId == "factory:7");
  CHECK(registry.midiSoundMap.at(2).ampId == "factory:3");
}

TEST_CASE("MIDI map mutation edges preserve assignments holes bounds and first-free order")
{
  using namespace volum::content;
  Registry registry;

  SUBCASE("empty-empty and same-slot swaps are successful no-ops")
  {
    CHECK(SwapMidiSoundSlots(registry, 4, 11));
    CHECK(registry.midiSoundMap.empty());

    REQUIRE(AssignMidiSound(registry, 4, "factory:7", "factory:7:v1"));
    const auto before = RegistryToJson(registry);
    CHECK(SwapMidiSoundSlots(registry, 4, 4));
    CHECK(RegistryToJson(registry) == before);
  }

  SUBCASE("both positions are range-checked without mutating the map")
  {
    REQUIRE(AssignMidiSound(registry, 6, "factory:7", "factory:7:v1"));
    const auto before = RegistryToJson(registry);
    CHECK_FALSE(SwapMidiSoundSlots(registry, -1, 6));
    CHECK_FALSE(SwapMidiSoundSlots(registry, 6, -1));
    CHECK_FALSE(SwapMidiSoundSlots(registry, 128, 6));
    CHECK_FALSE(SwapMidiSoundSlots(registry, 6, 128));
    CHECK(RegistryToJson(registry) == before);

    CHECK_FALSE(AssignMidiSound(registry, -1, "factory:2", "factory:2:v1"));
    CHECK_FALSE(AssignMidiSound(registry, 128, "factory:2", "factory:2:v1"));
    CHECK(RegistryToJson(registry) == before);
  }

  SUBCASE("assigning an occupied slot replaces exactly that Sound")
  {
    REQUIRE(AssignMidiSound(registry, 3, "factory:1", "factory:1:v1"));
    REQUIRE(AssignMidiSound(registry, 8, "factory:2", "factory:2:v1"));
    REQUIRE(AssignMidiSound(registry, 3, "factory:9", "factory:9:v1"));
    REQUIRE(registry.midiSoundMap.size() == 2);
    CHECK(registry.midiSoundMap.at(3).ampId == "factory:9");
    CHECK(registry.midiSoundMap.at(3).presetId == "factory:9:v1");
    CHECK(registry.midiSoundMap.at(8).ampId == "factory:2");
  }

  SUBCASE("occupied slots exchange both ids and a hole move frees the old lowest slot")
  {
    REQUIRE(AssignMidiSound(registry, 0, "factory:1", "factory:1:v1"));
    REQUIRE(AssignMidiSound(registry, 1, "factory:2", "factory:2:v1"));
    CHECK(FirstFreeMidiSoundSlot(registry) == 2);

    REQUIRE(SwapMidiSoundSlots(registry, 0, 1));
    CHECK(registry.midiSoundMap.at(0).ampId == "factory:2");
    CHECK(registry.midiSoundMap.at(0).presetId == "factory:2:v1");
    CHECK(registry.midiSoundMap.at(1).ampId == "factory:1");
    CHECK(registry.midiSoundMap.at(1).presetId == "factory:1:v1");
    CHECK(FirstFreeMidiSoundSlot(registry) == 2);

    REQUIRE(SwapMidiSoundSlots(registry, 0, 9));
    CHECK(registry.midiSoundMap.count(0) == 0);
    CHECK(registry.midiSoundMap.at(9).ampId == "factory:2");
    CHECK(registry.midiSoundMap.at(1).ampId == "factory:1");
    CHECK(FirstFreeMidiSoundSlot(registry) == 0);
  }
}

TEST_CASE("Last-recalled highlight survives dirty edits but not another origin")
{
  volum::PlaySlot slot;
  slot.slot = 5;
  slot.valid = true;
  slot.sound.ampId = "factory:7";
  slot.sound.presetId = "factory:7:v1";

  // Dirty is intentionally absent from this predicate: stomping keeps origin.
  CHECK(volum::IsLastRecalledSlot(slot, 5, "factory:7", "factory:7:v1"));
  CHECK_FALSE(volum::IsLastRecalledSlot(slot, 6, "factory:7", "factory:7:v1"));
  CHECK_FALSE(volum::IsLastRecalledSlot(slot, 5, "factory:8", "factory:8:v1"));
}

TEST_CASE("Two slots with the same Sound: last recalled PC wins")
{
  volum::PlaySlot a;
  a.slot = 2;
  a.valid = true;
  a.sound.ampId = "factory:7";
  a.sound.presetId = "factory:7:v1";
  volum::PlaySlot b = a;
  b.slot = 9;
  CHECK_FALSE(volum::IsLastRecalledSlot(a, 9, "factory:7", "factory:7:v1"));
  CHECK(volum::IsLastRecalledSlot(b, 9, "factory:7", "factory:7:v1"));
  CHECK(volum::IsLastRecalledSlot(a, 2, "factory:7", "factory:7:v1"));
}

TEST_CASE("FocusSlotForLiveSound keeps or moves PLAY focus after a BUILD pick")
{
  volum::PlaySlot x;
  x.slot = 2;
  x.valid = true;
  x.sound.ampId = "factory:7";
  x.sound.presetId = "factory:7:v1";
  volum::PlaySlot y;
  y.slot = 7;
  y.valid = true;
  y.sound.ampId = "factory:3";
  y.sound.presetId = "factory:3:v1";

  // Live pair is y while last-recalled still names x: jump to y's row.
  CHECK(volum::FocusSlotForLiveSound({x, y}, 2, "factory:3", "factory:3:v1") == 7);

  // Two rows share y; current already matches: stay put (do not steal to first hit).
  volum::PlaySlot yAt2 = y;
  yAt2.slot = 2;
  volum::PlaySlot yAt9 = y;
  yAt9.slot = 9;
  CHECK(volum::FocusSlotForLiveSound({yAt2, yAt9}, 2, "factory:3", "factory:3:v1") == 2);

  // Live pair is not on the rail: leave the cursor alone.
  CHECK(volum::FocusSlotForLiveSound({x}, 2, "factory:3", "factory:3:v1") == 2);
}

TEST_CASE("Save As from a Factory PLAY origin drops LIVE on that slot")
{
  volum::PlaySlot origin;
  origin.slot = 4;
  origin.valid = true;
  origin.sound.ampId = "factory:7";
  origin.sound.presetId = "factory:7:v1";
  CHECK(volum::IsLastRecalledSlot(origin, 4, "factory:7", "factory:7:v1"));
  CHECK_FALSE(volum::IsLastRecalledSlot(origin, 4, "factory:7", "preset_lead"));
  CHECK(volum::PlayPlusAddsHeard(false, false, false));
  volum::content::Registry registry;
  volum::content::AssignMidiSound(registry, 4, "factory:7", "factory:7:v1");
  CHECK(volum::content::FirstFreeMidiSoundSlot(registry) == 0);
}

TEST_CASE("PLAY rail scroll reveals the LIVE row instead of pinning it")
{
  using volum::scroll::ScrollToReveal;
  // Row 4 (70 px pitch, 66 px tall) in a 200 px view, currently at 0: must scroll down.
  CHECK(ScrollToReveal(0.f, 280.f, 346.f, 200.f, 500.f) == doctest::Approx(146.f));
  // Row 0 while scrolled to the bottom: must scroll up.
  CHECK(ScrollToReveal(400.f, 0.f, 66.f, 200.f, 500.f) == doctest::Approx(0.f));
  // Already visible: stay put so a dirty refresh does not yank the list.
  CHECK(ScrollToReveal(100.f, 120.f, 186.f, 200.f, 500.f) == doctest::Approx(100.f));
}

TEST_CASE("Default with no snapshot dirties against factory settings")
{
  volum::VoLumAmpSettings live;
  CHECK_FALSE(volum::LivePresetDirty(false, live, {}));
  live.toneBass = 8.0;
  CHECK(volum::LivePresetDirty(false, live, {}));
  volum::VoLumAmpSettings recalled = live;
  CHECK_FALSE(volum::LivePresetDirty(true, live, recalled));
  live.toneMid = 2.0;
  CHECK(volum::LivePresetDirty(true, live, recalled));
}

TEST_CASE("Sound recall applies the Factory snapshot, not noon or ResolveMidiSound empty settings")
{
  auto factory = volum_test::ShippedFactoryPresets();
  auto* jcm = volum_test::FindMutableFactoryPreset(factory, "factory:7:v1");
  REQUIRE(jcm != nullptr);
  jcm->settings.toneBass = 8.25;
  jcm->settings.speakerIdx = 1;
  jcm->settings.dualAmpActive = true;

  volum::content::Registry registry;
  REQUIRE(volum::content::AssignMidiSound(registry, 2, "factory:7", "factory:7:v1"));

  const auto midi = volum::content::ResolveMidiSound(registry, 2);
  REQUIRE(midi.has_value());
  CHECK(midi->ampId == "factory:7");
  CHECK(midi->presetId == "factory:7:v1");
  CHECK(midi->settings.toneBass == doctest::Approx(5.0)); // trap: PC lookup is ids only
  CHECK(midi->settings.speakerIdx == 3);

  const auto applied = volum::ResolveSoundSettings(factory, registry, midi->ampId, midi->presetId);
  REQUIRE(applied.has_value());
  CHECK(volum::AmpSettingsEqual(*applied, jcm->settings));
  CHECK_FALSE(volum::AmpSettingsEqual(*applied, midi->settings));
}

TEST_CASE("Sound recall applies User preset settings including cab Dual Amp and PRE")
{
  auto factory = volum_test::ShippedFactoryPresets();
  volum::content::Registry registry;
  volum::content::Preset user;
  user.id = "preset_lead";
  user.name = "Lead";
  user.settings.speakerIdx = 0;
  user.settings.channelIdx = 2;
  user.settings.dualAmpActive = true;
  user.settings.supportAmpIdx = 3;
  user.settings.preCompActive = true;
  user.settings.preCompAmount = 6.5;
  user.settings.postDelayActive = true;
  user.settings.postDelayMix = 0.4;
  registry.presetBanks["factory:7"] = {user};
  REQUIRE(volum::content::AssignMidiSound(registry, 4, "factory:7", user.id));

  const auto midi = volum::content::ResolveMidiSound(registry, 4);
  REQUIRE(midi.has_value());
  const auto applied = volum::ResolveSoundSettings(factory, registry, midi->ampId, midi->presetId);
  REQUIRE(applied.has_value());
  CHECK(volum::AmpSettingsEqual(*applied, user.settings));
}

TEST_CASE("Sound recall settings are nullopt for invalid and unassigned slots")
{
  const auto factory = volum_test::ShippedFactoryPresets();
  volum::content::Registry registry;
  REQUIRE(volum::content::AssignMidiSound(registry, 9, "missing-amp", "missing-preset"));

  CHECK_FALSE(volum::ResolveSoundSettings(factory, registry, "missing-amp", "missing-preset").has_value());
  CHECK_FALSE(volum::ResolveSoundSettings(factory, registry, "factory:7", "no-such-preset").has_value());
  CHECK_FALSE(volum::content::ResolveMidiSound(registry, 1).has_value()); // hole
}

TEST_CASE("PLAY chrome hide flags are a function of UiMode")
{
  // Host restore writes mVolumUiMode then runs _VolumSyncUiFromState. If hide/show
  // lives only in the toggle path, PLAY left shown at full-window bounds swallows
  // every BUILD click. These flags are what every sync path must apply.
  const auto build = volum::PlayChromeForUiMode(volum::UiMode::Build);
  CHECK(build.hidePlaySurface);
  CHECK_FALSE(build.hideHeaderPlate);
  CHECK_FALSE(build.hidePresetBar);

  const auto play = volum::PlayChromeForUiMode(volum::UiMode::Play);
  CHECK_FALSE(play.hidePlaySurface);
  CHECK(play.hideHeaderPlate);
  CHECK(play.hidePresetBar);
  CHECK(play.hideHeaderPlate == (volum::UiMode::Play == volum::UiMode::Play));
}

TEST_CASE("User Sounds in the pickers follow amp order, not owner-key string order")
{
  const auto factory = volum_test::ShippedFactoryPresets();
  volum::content::Registry registry;
  volum::custom::CustomAmp second;
  second.id = "amp_bbbbbbbb";
  second.name = "Second";
  volum::custom::CustomAmp first;
  first.id = "amp_zzzzzzzz";
  first.name = "First";
  registry.amps = {first, second};
  for (const char* owner : {"factory:10", "factory:2", "amp_bbbbbbbb", "amp_zzzzzzzz", "factory:1"})
  {
    volum::content::Preset user;
    user.id = std::string("preset_") + owner;
    user.name = owner;
    registry.presetBanks[owner] = {user};
  }

  std::vector<std::string> owners;
  for (const auto& c : volum::BuildSoundChoices(factory, registry))
    if (!c.factory)
      owners.push_back(c.ampId);
  const std::vector<std::string> expected{"factory:1", "factory:2", "factory:10", "amp_zzzzzzzz", "amp_bbbbbbbb"};
  CHECK(owners == expected);
}

TEST_CASE("The live PLAY row follows its Sound to the empty switch, not onto a duplicate")
{
  volum::content::Registry registry;
  REQUIRE(volum::content::AssignMidiSound(registry, 3, "factory:0", "a"));
  REQUIRE(volum::content::AssignMidiSound(registry, 7, "factory:0", "a"));
  REQUIRE(volum::content::AssignMidiSound(registry, 5, "factory:1", "b"));

  auto before = registry.midiSoundMap;
  REQUIRE(volum::content::SwapMidiSoundSlots(registry, 3, 9));
  CHECK(volum::content::FollowLiveSlotAfterReorder(before, registry.midiSoundMap, 3) == 9);

  before = registry.midiSoundMap;
  REQUIRE(volum::content::SwapMidiSoundSlots(registry, 9, 5));
  CHECK(volum::content::FollowLiveSlotAfterReorder(before, registry.midiSoundMap, 9) == 5);
}

TEST_CASE("PLAY Tick repaint key skips unchanged silent frames and wakes immediately on visible changes")
{
  // First tick from an invalid previous key always repaints.
  volum::PlaySurfaceVisualKey prev;
  volum::PlaySurfaceTickInputs in;
  in.phase = 0.f;
  in.glow = 0.f;
  in.inPeak = 0.f;
  in.artAtRest = true;
  auto first = volum::MakePlaySurfaceVisualKey(in);
  CHECK(first.valid);
  CHECK(first.resting);
  CHECK(volum::PlaySurfaceTickNeedsRepaint(prev, first));

  // Identical silent tick does not repaint.
  CHECK_FALSE(volum::PlaySurfaceTickNeedsRepaint(first, volum::MakePlaySurfaceVisualKey(in)));

  // Over 480 silent 60 Hz ticks (8 s), the breathing corona only steps a few dozen
  // alpha bytes; every alpha step repaints and unchanged intermediate ticks skip.
  prev = {};
  int repaints = 0;
  float phase = 0.f;
  for (int t = 0; t < 480; ++t)
  {
    phase += 0.015f;
    if (phase > 6.283185f)
      phase -= 6.283185f;
    volum::PlaySurfaceTickInputs tickIn = in;
    tickIn.phase = phase;
    const auto next = volum::MakePlaySurfaceVisualKey(tickIn);
    if (volum::PlaySurfaceTickNeedsRepaint(prev, next))
      ++repaints;
    prev = next;
  }
  CHECK(repaints >= 15);
  CHECK(repaints <= 40);

  // Empty-stage breathing halo also skips unchanged frames and repaints on alpha steps.
  volum::PlaySurfaceTickInputs emptyIn = in;
  emptyIn.slotsEmpty = true;
  prev = {};
  int emptyRepaints = 0;
  phase = 0.f;
  for (int t = 0; t < 480; ++t)
  {
    phase += 0.015f;
    if (phase > 6.283185f)
      phase -= 6.283185f;
    emptyIn.phase = phase;
    const auto next = volum::MakePlaySurfaceVisualKey(emptyIn);
    if (volum::PlaySurfaceTickNeedsRepaint(prev, next))
      ++emptyRepaints;
    prev = next;
  }
  CHECK(emptyRepaints >= 15);
  CHECK(emptyRepaints <= 70);

  // Empty stage ignores unfinished progressive preparation so removing the last Sound
  // cannot pin PLAY at 60 Hz forever.
  {
    volum::PlaySurfaceTickInputs emptyPrep = emptyIn;
    emptyPrep.phase = 0.f;
    emptyPrep.artPreparing = true;
    const auto kEmptyClean = volum::MakePlaySurfaceVisualKey(emptyPrep);
    CHECK(kEmptyClean.resting);
    CHECK_FALSE(volum::PlaySurfaceTickNeedsRepaint(kEmptyClean, volum::MakePlaySurfaceVisualKey(emptyPrep)));
  }

  // Shared empty-halo opacities match the key quantization across phase range.
  {
    const auto halo0 = volum::PlayEmptyHaloOpacities(0.f);
    CHECK(halo0[0] == doctest::Approx(0.040f + 0.030f * 0.5f));
    CHECK(halo0[1] == doctest::Approx(0.045f + 0.035f * 0.5f));
    CHECK(halo0[2] == doctest::Approx(0.055f + 0.040f * 0.5f));
  }

  // Exact IN-meter segment boundaries: matches DrawMeter's `(k / 18) <= clamped`.
  CHECK(volum::PlayMeterLitSegments(0.f) == 0);
  CHECK(volum::PlayMeterLitSegments(1.f / 18.f - 1e-4f) == 0);
  CHECK(volum::PlayMeterLitSegments(1.f / 18.f) == 1);
  CHECK(volum::PlayMeterLitSegments(1.f) == 18);

  const auto restBase = volum::MakePlaySurfaceVisualKey(in);
  // Crossing a meter segment threshold flips the key immediately.
  auto segUp = in;
  segUp.inPeak = 1.f / 18.f;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(segUp)));
  // Noise staying within the same segment does not repaint.
  auto segSame = in;
  segSame.inPeak = 0.5f / 18.f;
  CHECK_FALSE(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(segSame)));

  // Noise floor below -55 dBFS keeps PlayLight at rest; -50 dBFS wakes glow and repaints every tick.
  volum::PlayLight quietLight;
  for (int i = 0; i < 60; ++i)
    quietLight = volum::AdvancePlayLight(quietLight, volum::MeterNormFromDb(-60.f));
  CHECK(volum::PlayGlowAmount(quietLight) == 0.f);

  volum::PlayLight loudLight;
  for (int i = 0; i < 10; ++i)
    loudLight = volum::AdvancePlayLight(loudLight, volum::MeterNormFromDb(-50.f));
  REQUIRE(volum::PlayGlowAmount(loudLight) > 0.f);
  auto sounding = in;
  sounding.glow = volum::PlayGlowAmount(loudLight);
  const auto soundingKey = volum::MakePlaySurfaceVisualKey(sounding);
  CHECK_FALSE(soundingKey.resting);
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, soundingKey));
  // Repeated sounding ticks always repaint (live bloom/animation).
  CHECK(volum::PlaySurfaceTickNeedsRepaint(soundingKey, soundingKey));
  // Settling from sounding back to rest repaints once to draw the final rest frame, then stays clean.
  CHECK(volum::PlaySurfaceTickNeedsRepaint(soundingKey, restBase));
  CHECK_FALSE(volum::PlaySurfaceTickNeedsRepaint(restBase, restBase));

  // Non-rest flags (art animating, progressive prepare on populated stage, debug, perf, fake strum, empty switch) all
  // wake.
  auto mut = in;
  mut.artAtRest = false;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(mut)));
  mut = in;
  mut.artPreparing = true;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(mut)));
  mut = in;
  mut.artDebug = true;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(mut)));
  mut = in;
  mut.artPerf = true;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(mut)));
  mut = in;
  mut.fakeStrum = true;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(mut)));
  mut = in;
  mut.slotsEmpty = true;
  CHECK(volum::PlaySurfaceTickNeedsRepaint(restBase, volum::MakePlaySurfaceVisualKey(mut)));
}

TEST_CASE("PLAY stomp and Custom Builder art tile layer keys invalidate on state, rect, and DPI changes")
{
  // Empty stomp key never matches.
  const volum::StompLayerKey emptyStomp;
  const auto stompBase = volum::MakeStompLayerKey(2, false, false, 142.3f, 496.f, 222.7f, 540.f, 1.0f);
  CHECK_FALSE(volum::StompLayerMatches(emptyStomp, stompBase));
  CHECK(volum::StompLayerMatches(stompBase, stompBase));

  // State changes (slot, dimmed/engaged, hover wash).
  CHECK_FALSE(
    volum::StompLayerMatches(stompBase, volum::MakeStompLayerKey(3, false, false, 142.3f, 496.f, 222.7f, 540.f, 1.0f)));
  CHECK_FALSE(
    volum::StompLayerMatches(stompBase, volum::MakeStompLayerKey(2, true, false, 142.3f, 496.f, 222.7f, 540.f, 1.0f)));
  CHECK_FALSE(
    volum::StompLayerMatches(stompBase, volum::MakeStompLayerKey(2, true, true, 142.3f, 496.f, 222.7f, 540.f, 1.0f)));

  // Rect resize / move and DPI scale changes.
  CHECK_FALSE(
    volum::StompLayerMatches(stompBase, volum::MakeStompLayerKey(2, false, false, 142.3f, 496.f, 232.7f, 540.f, 1.0f)));
  CHECK_FALSE(
    volum::StompLayerMatches(stompBase, volum::MakeStompLayerKey(2, false, false, 142.3f, 496.f, 222.7f, 540.f, 1.5f)));
  CHECK_FALSE(
    volum::StompLayerMatches(stompBase, volum::MakeStompLayerKey(2, false, false, 142.3f, 496.f, 222.7f, 540.f, 2.0f)));

  // Empty builder tile key never matches.
  const volum::CustomArtTileKey emptyTile;
  const auto tileBase = volum::MakeCustomArtTileKey(4, 621.33f, 149.f, 88.33f, 57.f, 1.0f);
  CHECK_FALSE(volum::CustomArtTileMatches(emptyTile, tileBase));
  CHECK(volum::CustomArtTileMatches(tileBase, tileBase));
  // Integer-pixel vertical scroll at 1.0x keeps the same subYMilli (no cache rebuild).
  CHECK(volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(4, 621.33f, 70.f, 88.33f, 57.f, 1.0f)));

  // Style change, width/height resize, column/row subpixel shift, and DPI scale change all invalidate.
  CHECK_FALSE(
    volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(5, 621.33f, 149.f, 88.33f, 57.f, 1.0f)));
  CHECK_FALSE(
    volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(4, 621.33f, 149.f, 94.00f, 57.f, 1.0f)));
  CHECK_FALSE(
    volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(4, 621.33f, 149.f, 88.33f, 62.f, 1.0f)));
  CHECK_FALSE(
    volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(4, 717.67f, 149.f, 88.33f, 57.f, 1.0f)));
  CHECK_FALSE(
    volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(4, 621.33f, 149.5f, 88.33f, 57.f, 1.0f)));
  CHECK_FALSE(
    volum::CustomArtTileMatches(tileBase, volum::MakeCustomArtTileKey(4, 621.33f, 149.f, 88.33f, 57.f, 1.5f)));

  // Fractional-scale alignment: for every standard DPI/draw scale, AlignLayerLogicalExtent
  // guarantees StartLayer's rounded FBO pixel size equals UpdateLayer's glViewport truncation.
  for (float scale : {1.0f, 1.25f, 1.5f, 1.75f, 2.0f, 2.25f, 2.5f, 3.0f, 1.875f})
  {
    for (float minLogical : {57.0f, 57.33f, 68.5f, 88.33f})
    {
      const int ext = volum::AlignLayerLogicalExtent(minLogical, scale);
      CHECK(ext >= static_cast<int>(std::ceil(minLogical)));
      const double s = static_cast<double>(scale);
      const float aligned = static_cast<float>(std::ceil(static_cast<double>(ext) * s) * (1.0 / s));
      const int fbo = static_cast<int>(std::ceil(s * std::ceil(static_cast<double>(aligned))));
      const int vp = static_cast<int>(static_cast<double>(aligned) * s);
      CHECK(fbo == vp);
      const auto blit = volum::ComputeLayerBlitRect(10.f, 20.f, aligned, aligned, fbo, fbo, scale);
      CHECK(blit.L == doctest::Approx(10.f));
      CHECK(blit.T == doctest::Approx(20.f));
    }
  }
  // Specific regression pin: 57-unit Builder swatch at 1.5x (both .0 and .5 row phase)
  // expands to even logical height (58 -> 87==87 px) with zero viewport mismatch.
  const auto tile15Even = volum::MakeCustomArtTileKey(0, 522.f, 194.f, 88.f, 57.f, 1.5f);
  CHECK(tile15Even.subYMilli == 0);
  CHECK(tile15Even.logicalH == 58);
  CHECK(tile15Even.logicalW == 88);
  const auto tile15Odd = volum::MakeCustomArtTileKey(0, 522.f, 115.f, 88.f, 57.f, 1.5f);
  CHECK(tile15Odd.subYMilli == 500);
  CHECK(tile15Odd.logicalH == 58);
  CHECK(tile15Odd.logicalW == 88);

  // Non-dyadic scale fallback: when FBO height exceeds GL viewport height by 1 px,
  // ComputeLayerBlitRect shifts dest.T up by 1/scale so no transparent top row appears.
  {
    const auto blit = volum::ComputeLayerBlitRect(12.f, 100.f, 57.5f, 57.5f, 70, 70, 1.2f);
    // vpH = int(57.5 * 1.2) = 69 -> topPad = 1 px -> shift up by 1/1.2.
    CHECK(blit.T == doctest::Approx(100.f - 1.f / 1.2f));
    CHECK(blit.B == doctest::Approx(blit.T + 70.f / 1.2f));
  }

  // Source guards:
  // 1) PLAY Tick uses PlaySurfaceTickNeedsRepaint, DrawMeter/DrawEmpty share VoLumPlayLight
  //    helpers, OnMouseUp dirties on scrollbar release, and DrawStomp caches into mStompLayers
  //    with a direct DrawEffectMotif fallback and context-bound release in Draw() (not OnRescale).
  const std::string play = ReadPlaySource("VoLumPlaySurface.h");
  CHECK(play.find("volum::PlaySurfaceTickNeedsRepaint(mLastTickVisualKey, visualKey)") != std::string::npos);
  CHECK(play.find("volum::StompLayerMatches(cachedKey, want)") != std::string::npos);
  CHECK(play.find("volum::PlayEmptyHaloOpacities(mPhase)") != std::string::npos);
  CHECK(play.find("volum::PlayMeterLitSegments(level, segments)") != std::string::npos);
  CHECK(play.find("const bool wasBarDrag = mRailBar.dragging || mPickerBar.dragging;") != std::string::npos);
  CHECK(play.find("ReleaseCachedLayersInDraw();") != std::string::npos);
  const auto playRescale = play.find("void OnRescale() override");
  const auto playHide = play.find("void Hide(bool hide) override", playRescale);
  REQUIRE(playRescale != std::string::npos);
  REQUIRE(playHide != std::string::npos);
  const std::string playRescaleBody = play.substr(playRescale, playHide - playRescale);
  CHECK(playRescaleBody.find("mReleaseCachedLayers = true;") != std::string::npos);
  CHECK(playRescaleBody.find("mStompLayers") == std::string::npos);
  CHECK(playRescaleBody.find("mFactoryArtLayers") == std::string::npos);
  CHECK(playRescaleBody.find("mCustomArtLayers") == std::string::npos);
  CHECK(playRescaleBody.find("mStageMainLayer") == std::string::npos);
  CHECK(playRescaleBody.find("mStageSupportLayer") == std::string::npos);
  CHECK(playRescaleBody.find("mMainArtSlot = {}") == std::string::npos);
  CHECK(playRescaleBody.find("mSupportArtSlot = {}") == std::string::npos);

  // 2) Custom Builder pre-builds mArtTileLayers before PathClipRegion(artClip), invalidates
  //    without destroying FBOs in OnRescale/Hide/ShowManage, and releases them inside Draw().
  const std::string overlay = ReadPlaySource("VoLumCustomOverlay.h");
  const auto tileBuild = overlay.find("volum::CustomArtTileMatches(cachedKey, want)");
  const auto artClip = overlay.find("g.PathClipRegion(artClip);");
  REQUIRE(tileBuild != std::string::npos);
  REQUIRE(artClip != std::string::npos);
  CHECK(tileBuild < artClip);
  CHECK(overlay.find("ReleaseArtTileLayersInDraw();") != std::string::npos);
  CHECK(overlay.find("void OnRescale() override { InvalidateArtTileLayers(); }") != std::string::npos);
  CHECK(overlay.find("ClearArtTileLayers") == std::string::npos);
  const auto ovHide = overlay.find("void Hide(bool hide) override");
  const auto ovPriv = overlay.find("private:", ovHide);
  REQUIRE(ovHide != std::string::npos);
  REQUIRE(ovPriv != std::string::npos);
  const std::string ovHideBody = overlay.substr(ovHide, ovPriv - ovHide);
  CHECK(ovHideBody.find("InvalidateArtTileLayers();") != std::string::npos);
  CHECK(ovHideBody.find("mArtTileLayers") == std::string::npos);
}