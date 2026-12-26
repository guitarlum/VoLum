#pragma once

// VoLum 1.2.0 content store (production backend for F5-F8).
//
// Replaces the in-memory VoLumCustomContent* session stores with a real,
// VoLum-owned, all-format (standalone + VST3 + AU) content library:
//
//   <base>/volum-content.json   registry: custom-amp manifests, IR library,
//                               pedal library, per-amp preset banks, and the
//                               isolated per-custom-amp scenes - all addressed
//                               by stable opaque ids (never by name/position).
//   <base>/amps/                copied custom-amp .nam captures
//   <base>/ir/                  copied custom IR .wav files
//   <base>/pedals/              copied imported PRE .nam captures
//
// The base dir is injectable so doctests run against a temp directory and the
// real path (Application Support / LOCALAPPDATA) is resolved only in the plugin.
//
// IO policy (mirrors volum-settings.json, see spec 3.6):
//   - reads are lenient: unknown keys ignored, malformed entries skipped,
//     scalars clamped; a recalled ref to missing content falls back per the
//     removal matrix (RemoveCustom* below) rather than wiping the file;
//   - if the whole file is unparseable it is renamed to .bak and we start from
//     defaults (never silently lose data);
//   - writes are atomic (temp file + rename), reusing WriteJsonAtomically.

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "VoLumAmpSettingsJson.h"
#include "VoLumCustomModel.h" // volum::custom::CustomAmp + pure helpers
#include "VoLumMidi.h"
#include "VoLumSettingsFileIO.h" // WriteJsonAtomically (also pulls in <windows.h> on Win32)

#ifndef _WIN32
  #include <fcntl.h>
  #include <sys/file.h>
  #include <sys/stat.h>
  #include <unistd.h>
#endif

namespace volum
{
namespace content
{

// iPlug file pickers expose UTF-8 paths on every platform. On Windows,
// filesystem::path(std::string) interprets bytes in the active ANSI code page,
// so a UTF-8 username/folder resolves to a different, nonexistent path. Keep
// registry paths UTF-8 and convert explicitly at the filesystem boundary.
inline std::filesystem::path PathFromUtf8(const std::string& utf8)
{
#if defined(__cpp_char8_t)
  const auto* first = reinterpret_cast<const char8_t*>(utf8.data());
  return std::filesystem::path(std::u8string(first, first + utf8.size()));
#else
  return std::filesystem::u8path(utf8);
#endif
}

inline std::string PathToUtf8(const std::filesystem::path& path)
{
#if defined(__cpp_char8_t)
  const std::u8string utf8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
#else
  return path.u8string();
#endif
}

// True when relPath is a registry-relative path that stays inside the content
// directory ("ir/ir_x__cab.wav", "amps/amp_y__G65.nam").
//
// Registry paths are only as trustworthy as volum-content.json, which users do
// sync, restore from backups and hand-edit. `mBase / relPath` is not a safe
// composition: an absolute relPath replaces the base outright, a drive-relative
// "C:x" does the same on Windows, and ".." walks out of the library. Resolved
// paths are handed to std::filesystem::remove on delete, so an escaping entry
// meant VoLum could delete a file that was never its to touch.
inline bool IsSafeStoredRelPath(const std::string& relPath)
{
  if (relPath.empty())
    return false;

  const auto path = PathFromUtf8(relPath);
  // has_root_name covers "C:x" and "\\\\server\\share"; has_root_directory covers
  // "/x". Checking both is wider than is_absolute(), which on Windows requires a
  // root name *and* a root directory and so accepts each half on its own.
  if (path.is_absolute() || path.has_root_name() || path.has_root_directory())
    return false;

  // A payload is always a file inside a subdirectory, never a directory itself.
  // "." and "ir" resolve to the library root and to "<base>/ir", and remove()
  // succeeds on an empty directory, so an entry like that could delete the
  // library's own folder rather than a capture.
  if (!path.has_parent_path() || !path.has_filename())
    return false;

  if (relPath.find(':') != std::string::npos)
    return false;

  for (const auto& part : path)
  {
    if (part == ".." || part == ".")
      return false;
  }
  return true;
}

// The leaf a copied file is stored under: the user's own file name, minus the
// one character IsSafeStoredRelPath refuses mid-path. macOS allows ':' in a name
// (Finder shows it as '/'); stored as-is, the copy would never resolve again.
inline std::string StoredLeafName(std::string leaf)
{
  std::replace(leaf.begin(), leaf.end(), ':', '_');
  return leaf;
}

// v3 (VoLum 1.2.1) adds per-IR shaping (trimDb / lowCutHz / highCutHz) to each
// irLibrary entry. The reader is additive/forward-tolerant (unknown keys ignored,
// missing keys defaulted), so v2 files load unchanged and v3 files load in older
// builds; the bump is only a marker of the new capability, not a migration gate.
//
// v4 (VoLum 1.3.0) adds "midiSoundMap" -- the machine-global MIDI Sound
// assignments used by MIDI and PLAY -- and stops using "customScenes" as live
// state. The sounding rig now lives on the VoLum instance (DAW chunk / standalone
// settings) like a factory amp's, so a catalog write can never rewrite a sibling's
// live knobs. A v3 file's customScenes stay in the file, unchanged, as the
// migration source every instance seeds an untouched custom amp from.
inline constexpr int kContentSchemaVersion = 4;

// Imported pedals get stable monotonic PRE-capture indices at/above this base
// so adding/removing a custom pedal never reshuffles an index a saved chunk or
// preset already points at (spec 3.4). The base sits well above the handful of
// factory captures (leaving 1..63 for factory growth) but stays inside the PRE
// capture param range (0..127, see VoLumPrePedalCaptures.h), so a custom index
// is always a valid param value. That caps custom pedals at (127 - 64 + 1) = 64.
inline constexpr int kCustomPedalIndexBase = 64;
inline constexpr int kCustomPedalIndexMax = 127;

// Per-IR shaping (VoLum 1.2.1). Custom IRs are convolved with a fixed -18 dB baked
// into the convolver (dsp::ImpulseResponse::_SetWeights), so they land much quieter
// than the baked stock cabs. These VoLum-side controls fix that and let a custom IR
// be tone-shaped without editing the .wav. Stored per-IR in the library, so the
// setting follows the IR wherever it is used (MAIN + SUPPORT lanes). Not a DAW
// parameter, so no EParams/chunk change.
inline constexpr double kIrTrimDbMin = -24.0;
inline constexpr double kIrTrimDbMax = 24.0;
// Cut Hz of 0 means the filter is OFF. When enabled the values are clamped to a
// musical range (low-cut below the low mids, high-cut across the presence/air band).
inline constexpr double kIrLowCutHzMax = 800.0;
inline constexpr double kIrHighCutHzMin = 1000.0;
inline constexpr double kIrHighCutHzMax = 20000.0;
// The convolver bakes a fixed -18 dB into every custom IR (see _SetWeights). Auto-
// normalize on import undoes that bake and equalizes broadband energy across IRs by
// driving the effective convolution gain toward unity for equal-power input:
// trimDb = 18 - 20*log10(L2(h)), clamped. Deterministic (unit-tested).
inline constexpr double kIrBakedReductionDb = 18.0;

inline double ClampIrTrimDb(double db)
{
  return std::clamp(db, kIrTrimDbMin, kIrTrimDbMax);
}

// Clamp a low-cut frequency; 0 (or non-positive) means OFF.
inline double ClampIrLowCutHz(double hz)
{
  if (!(hz > 0.0))
    return 0.0;
  return std::clamp(hz, 20.0, kIrLowCutHzMax);
}

// Clamp a high-cut frequency; 0 (or non-positive) means OFF.
inline double ClampIrHighCutHz(double hz)
{
  if (!(hz > 0.0))
    return 0.0;
  return std::clamp(hz, kIrHighCutHzMin, kIrHighCutHzMax);
}

inline double AutoNormalizeIrTrimDb(double l2Norm)
{
  if (!(l2Norm > 0.0))
    return 0.0;
  return ClampIrTrimDb(kIrBakedReductionDb - 20.0 * std::log10(l2Norm));
}

// Discrete UI steps for the IR panel, kept pure + shared so the popover and a unit
// test agree on one ladder. dir < 0 lowers, dir > 0 raises. The cut ladders include
// a 0 (= OFF) rung at the "open" end (low-cut off = lowest; high-cut off = highest).
inline double StepIrTrimDb(double db, int dir)
{
  const double stepped = db + (dir >= 0 ? 0.5 : -0.5);
  return ClampIrTrimDb(std::round(stepped * 2.0) / 2.0); // snap to a 0.5 dB grid
}

// Sort key for a ladder entry. OFF is stored as 0 but sits at opposite ends of the
// two ladders: a disabled low cut is the most open setting at the bottom, a disabled
// high cut is the most open setting at the top. Mapping it to +inf for the high-cut
// ladder lets one ordering rule serve both.
inline double IrLadderKey(double hz, bool offIsHighest)
{
  if (hz > 0.0)
    return hz;
  return offIsHighest ? std::numeric_limits<double>::infinity() : 0.0;
}

// Move to the adjacent rung: strictly the next one above for dir >= 0, strictly the
// next one below otherwise. Deliberately not "round to nearest, then move by one" -
// with typed entry a value can sit between rungs, and rounding first would silently
// skip the rung the user is standing next to (137 Hz stepping up to 200 rather than
// 150). At a rail there is no adjacent rung and the value is returned unchanged,
// which is also what the popover reads to gray the button out.
inline double StepIrLadder(const double* ladder, int n, double cur, int dir, bool offIsHighest)
{
  const double k = IrLadderKey(cur, offIsHighest);
  int bestIdx = -1;
  double bestKey = 0.0;
  for (int i = 0; i < n; ++i)
  {
    const double ki = IrLadderKey(ladder[i], offIsHighest);
    const bool candidate = (dir >= 0) ? (ki > k) : (ki < k);
    if (!candidate)
      continue;
    const bool better = (bestIdx < 0) || ((dir >= 0) ? (ki < bestKey) : (ki > bestKey));
    if (better)
    {
      bestIdx = i;
      bestKey = ki;
    }
  }
  return bestIdx < 0 ? cur : ladder[bestIdx];
}

inline double StepIrLowCutHz(double hz, int dir)
{
  // OFF at the bottom, then a musical low-cut sweep up to the low mids.
  static const double kLadder[] = {0.0, 20, 30, 40, 50, 60, 80, 100, 120, 150, 200, 300, 400, 500, 650, 800};
  const int n = static_cast<int>(sizeof(kLadder) / sizeof(kLadder[0]));
  return ClampIrLowCutHz(StepIrLadder(kLadder, n, ClampIrLowCutHz(hz), dir, /*offIsHighest=*/false));
}

inline double StepIrHighCutHz(double hz, int dir)
{
  // Ascending presence/air ladder with OFF (0) as the top "fully open" rung, so
  // stepping DOWN from OFF engages a 20 kHz cut and keeps darkening.
  static const double kLadder[] = {1000, 1500, 2000, 3000, 4000, 5000, 6000, 8000, 10000, 12000, 16000, 20000, 0.0};
  const int n = static_cast<int>(sizeof(kLadder) / sizeof(kLadder[0]));
  const double in = (hz > 0.0) ? ClampIrHighCutHz(hz) : 0.0;
  return ClampIrHighCutHz(StepIrLadder(kLadder, n, in, dir, /*offIsHighest=*/true));
}

// Whether each stepper direction still has somewhere to go, so the popover can gray
// out a button at its rail instead of offering a click that does nothing. Defined in
// terms of the ladders above rather than duplicating the endpoints, so the two can
// never drift apart.
struct IrStepAvail
{
  bool canDown = true;
  bool canUp = true;
};

inline IrStepAvail IrTrimStepAvail(double db)
{
  return {StepIrTrimDb(db, -1) != db, StepIrTrimDb(db, +1) != db};
}

inline IrStepAvail IrLowCutStepAvail(double hz)
{
  const double cur = ClampIrLowCutHz(hz);
  return {StepIrLowCutHz(cur, -1) != cur, StepIrLowCutHz(cur, +1) != cur};
}

inline IrStepAvail IrHighCutStepAvail(double hz)
{
  const double cur = ClampIrHighCutHz(hz);
  return {StepIrHighCutHz(cur, -1) != cur, StepIrHighCutHz(cur, +1) != cur};
}

// Typed entry for the IR shaping popover. The steppers walk a musical ladder, but a
// user who knows the number they want should be able to type it, so typed values are
// continuous and only clamped to the control's range - they do not snap to a rung.
enum class IrTypedKind
{
  Invalid, // not a number: keep whatever the control already shows
  Off, // "off", "-", or an explicit zero: disable the filter
  Number
};

struct IrTypedValue
{
  IrTypedKind kind = IrTypedKind::Invalid;
  double value = 0.0;
};

// Accepts what a user actually types: "2.5k", "2500 Hz", "-3 dB", "+3", "off".
// A trailing k/K multiplies by 1000 so "1.5k" and "1500" mean the same thing.
inline IrTypedValue ParseIrTypedValue(const std::string& text)
{
  std::string s;
  s.reserve(text.size());
  for (char c : text)
    if (!std::isspace(static_cast<unsigned char>(c)))
      s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));

  if (s.empty() || s == "off" || s == "-" || s == "none")
    return {IrTypedKind::Off, 0.0};

  const char* begin = s.c_str();
  char* end = nullptr;
  const double raw = std::strtod(begin, &end);
  if (end == begin || !std::isfinite(raw))
    return {};

  std::string suffix(end);
  double scale = 1.0;
  if (!suffix.empty() && suffix[0] == 'k')
  {
    scale = 1000.0;
    suffix.erase(0, 1);
  }
  // Anything left must be a unit we recognize; a stray "2.5 foo" is a typo, not a value.
  if (!(suffix.empty() || suffix == "hz" || suffix == "db"))
    return {};

  const double v = raw * scale;
  if (v == 0.0)
    return {IrTypedKind::Off, 0.0};
  return {IrTypedKind::Number, v};
}

// A typed level of "off" means 0 dB (unity), since a makeup gain cannot be disabled.
inline double ApplyTypedIrTrimDb(const std::string& text, double current)
{
  const IrTypedValue t = ParseIrTypedValue(text);
  switch (t.kind)
  {
    case IrTypedKind::Off: return 0.0;
    case IrTypedKind::Number: return ClampIrTrimDb(t.value);
    default: return current;
  }
}

inline double ApplyTypedIrLowCutHz(const std::string& text, double current)
{
  const IrTypedValue t = ParseIrTypedValue(text);
  switch (t.kind)
  {
    case IrTypedKind::Off: return 0.0;
    case IrTypedKind::Number: return ClampIrLowCutHz(t.value);
    default: return current;
  }
}

inline double ApplyTypedIrHighCutHz(const std::string& text, double current)
{
  const IrTypedValue t = ParseIrTypedValue(text);
  switch (t.kind)
  {
    case IrTypedKind::Off: return 0.0;
    case IrTypedKind::Number: return ClampIrHighCutHz(t.value);
    default: return current;
  }
}

struct IRItem
{
  std::string id; // ir_<rand>
  std::string name; // user display name (unique within IR library, CI)
  std::string file; // stored path relative to base, e.g. "ir/ir_x__Mesa.wav"
  double trimDb = 0.0; // VoLum-side makeup gain, dB (kIrTrimDbMin..Max)
  double lowCutHz = 0.0; // low-cut (high-pass) freq; 0 = off
  double highCutHz = 0.0; // high-cut (low-pass) freq; 0 = off
  // Runtime-only (NOT serialized): false when the entry predates the trim field
  // (no "trimDb" key on load), so the plugin knows to auto-normalize it once and
  // persist. New imports set this true when they compute the auto-normalized trim.
  bool trimCalibrated = false;
};

struct PedalItem
{
  std::string id; // pedal_<rand>
  std::string name; // display name (unique within pedal library, CI)
  std::string group; // "klon" | "tsboost" | "distortion" | "fuzz" | "other" | ""
  std::string file; // stored path relative to base
  int legacyIndex = 0; // stable PRE-capture index (>= kCustomPedalIndexBase)
};

struct Preset
{
  std::string id; // preset_<rand>
  std::string name;
  VoLumAmpSettings settings;
};

// Owner key for a preset bank or scene: factory amps use "factory:<idx>",
// custom amps use their opaque amp id.
inline std::string FactoryOwnerKey(int ampIdx)
{
  return "factory:" + std::to_string(ampIdx);
}

inline bool IsFactoryOwnerKey(const std::string& key)
{
  return key.rfind("factory:", 0) == 0;
}

// ---------------------------------------------------------------------------
// MIDI sound map (1.3.0)
// ---------------------------------------------------------------------------
//
// One MIDI slot points at a Sound: an amp plus a preset on that amp. `ampId` is
// "factory:<idx>" or a custom-amp library id; `presetId` is a User preset library
// id or a shipped Factory preset id ("factory:<idx>:v<N>"). A Factory preset is not
// a library item, so it can never be found in a preset bank - it still serializes
// here, and resolution has to know the difference (see MidiSlotState).
//
// The map lives with the content library so every format (standalone, VST3, AU)
// writes it under the same lock as the catalog. The MIDI *decoder* and its Settings
// chrome are a separate effort; this is the persistence contract they build on.
struct MidiSoundAssignment
{
  std::string ampId;
  std::string presetId;
};

// A shipped Factory preset id, e.g. "factory:7:v1". Deliberately narrower than
// IsFactoryOwnerKey: "factory:7" is an amp, "factory:7:v1" is a preset.
inline bool IsFactoryPresetId(const std::string& id)
{
  if (id.rfind("factory:", 0) != 0)
    return false;
  return id.find(':', 8) != std::string::npos;
}

inline std::string FactoryPresetId(int ampIdx, int version = 1)
{
  return "factory:" + std::to_string(ampIdx) + ":v" + std::to_string(version);
}

// ---------------------------------------------------------------------------
// Custom-amp capture resolution (F6 DSP wiring)
// ---------------------------------------------------------------------------

// Registry-relative stored file for the capture at (slot, channel) within a
// custom amp's manifest, or "" when no assigned file matches. Validation forbids
// duplicate (slot, channel) cells, so at most one file ever matches.
inline std::string CaptureFileFor(const custom::CustomAmp& amp, int slot, int channel)
{
  for (const auto& f : amp.files)
    if (custom::FileAssigned(f) && f.slot == slot && f.channel == channel)
      return f.storedPath;
  return {};
}

// Pick the default (slot, channel) for a freshly-focused custom amp: the first
// populated slot (DIRECT first, per AmpSlots) and that slot's lowest channel.
// Returns false (leaving outputs untouched) when the amp has no assigned files.
inline bool DefaultCaptureSelection(const custom::CustomAmp& amp, int& slot, int& channel)
{
  const auto slots = custom::AmpSlots(amp);
  if (slots.empty())
    return false;
  const auto chans = custom::AmpSlotChannels(amp, slots.front());
  if (chans.empty())
    return false;
  slot = slots.front();
  channel = chans.front();
  return true;
}

// File-less amps leave DefaultCaptureSelection's outputs untouched. A new
// SUPPORT partner must not keep the previous partner's cab, so start from
// DIRECT / channel 1 and only replace that when the amp has files.
inline void CaptureSelectionOrDefault(const custom::CustomAmp& amp, int& slot, int& channel)
{
  slot = custom::kDirectSlot;
  channel = 1;
  DefaultCaptureSelection(amp, slot, channel);
}

struct Registry
{
  std::vector<custom::CustomAmp> amps; // manifests (inline)
  std::vector<IRItem> irs; // global IR library
  std::vector<PedalItem> pedals; // global pedal library
  std::map<std::string, std::vector<Preset>> presetBanks; // ownerKey -> presets
  std::map<int, MidiSoundAssignment> midiSoundMap; // MIDI slot -> Sound
  // The file named "midiSoundMap", even as []. Every 1.3.0 write does, so false
  // means a fresh or pre-1.3.0 library: the one state PLAY is pre-filled from.
  bool hasMidiSoundMap = false;
  int nextPedalIndex = kCustomPedalIndexBase; // monotonic, never reused

  // A pre-1.3.0 file's "customScenes": a read-only migration source. An instance
  // copies an entry into its own scene map the first time it touches that amp and
  // never writes it here. Saves carry it back to disk as read, because a DAW
  // project only holds the migrated copy once the host saves it, and an amp no
  // instance has touched yet has no other copy at all. Only deleting the amp
  // drops its entry.
  std::map<std::string, VoLumAmpSettings> legacyCustomScenes;
  // Keys this build does not understand, plus a schemaVersion newer than ours.
  // Save writes them back so a newer library is not stripped by an older binary.
  nlohmann::json passthrough = nlohmann::json::object();
  int passthroughSchema = 0;
};

struct ResolvedMidiSound
{
  std::string ampId;
  std::string presetId;
  VoLumAmpSettings settings;
};

inline const MidiSoundAssignment* MidiSoundAtSlot(const Registry& r, int slot)
{
  if (slot < 0 || slot >= kMidiSoundSlotCount)
    return nullptr;
  const auto it = r.midiSoundMap.find(slot);
  return it == r.midiSoundMap.end() ? nullptr : &it->second;
}

// Pure/headless lookup used by OnIdle, PLAY, and tests. Missing amps, missing
// User presets, unassigned slots, and mismatched Factory ids stay no-op. Shipped
// Factory presets (`factory:<idx>:v<N>`) resolve by identity only: they are not
// in presetBanks, and this layer does not know the shipped bank, so an id the
// bank lacks fails later in the bank-aware ResolveSound (VoLumPlayModel.h).
inline std::optional<ResolvedMidiSound> ResolveMidiSound(const Registry& r, int slot)
{
  const MidiSoundAssignment* sound = MidiSoundAtSlot(r, slot);
  if (!sound)
    return std::nullopt;

  const int factoryIdx = FactoryAmpIndexFromId(sound->ampId);
  bool ampKnown = factoryIdx >= 0 && factoryIdx < kAmpCount;
  if (!ampKnown)
  {
    for (const auto& amp : r.amps)
      if (amp.id == sound->ampId)
      {
        ampKnown = true;
        break;
      }
  }
  if (!ampKnown)
    return std::nullopt;

  if (factoryIdx >= 0 && factoryIdx < kAmpCount && IsFactoryPresetId(sound->presetId))
  {
    if (sound->presetId.rfind(sound->ampId + ":v", 0) != 0)
      return std::nullopt;
    return ResolvedMidiSound{sound->ampId, sound->presetId, VoLumAmpSettings{}};
  }

  const auto bank = r.presetBanks.find(sound->ampId);
  if (bank == r.presetBanks.end())
    return std::nullopt;
  for (const auto& preset : bank->second)
    if (preset.id == sound->presetId)
      return ResolvedMidiSound{sound->ampId, preset.id, preset.settings};
  return std::nullopt;
}

// Every program number whose switch holds this exact Sound, ascending.
inline std::vector<int> MidiSlotsHoldingSound(const Registry& r, const std::string& ampId, const std::string& presetId)
{
  std::vector<int> slots;
  if (ampId.empty() || presetId.empty())
    return slots;
  for (const auto& kv : r.midiSoundMap)
    if (kv.second.ampId == ampId && kv.second.presetId == presetId)
      slots.push_back(kv.first);
  return slots;
}

inline int FirstFreeMidiSoundSlot(const Registry& r)
{
  for (int slot = 0; slot < kMidiSoundSlotCount; ++slot)
    if (!MidiSoundAtSlot(r, slot))
      return slot;
  return -1;
}

inline bool AssignMidiSound(Registry& r, int slot, const std::string& ampId, const std::string& presetId)
{
  if (slot < 0 || slot >= kMidiSoundSlotCount || ampId.empty() || presetId.empty())
    return false;
  r.midiSoundMap[slot] = MidiSoundAssignment{ampId, presetId};
  return true;
}

inline bool ClearMidiSound(Registry& r, int slot)
{
  return r.midiSoundMap.erase(slot) > 0;
}

// Swap the Sounds on two program numbers. An empty number is allowed: swapping
// with a hole moves the Sound there. Same number is a no-op. Out-of-range is
// refused so a drag cannot invent slot 128.
inline bool SwapMidiSoundSlots(Registry& r, int a, int b)
{
  if (a < 0 || a >= kMidiSoundSlotCount || b < 0 || b >= kMidiSoundSlotCount)
    return false;
  if (a == b)
    return true;
  const auto ia = r.midiSoundMap.find(a);
  const auto ib = r.midiSoundMap.find(b);
  const bool hasA = ia != r.midiSoundMap.end();
  const bool hasB = ib != r.midiSoundMap.end();
  if (!hasA && !hasB)
    return true;
  if (hasA && !hasB)
  {
    MidiSoundAssignment val = ia->second;
    r.midiSoundMap.erase(ia);
    r.midiSoundMap[b] = std::move(val);
    return true;
  }
  if (!hasA && hasB)
  {
    MidiSoundAssignment val = ib->second;
    r.midiSoundMap.erase(ib);
    r.midiSoundMap[a] = std::move(val);
    return true;
  }
  std::swap(ia->second, ib->second);
  return true;
}

// Rotate assigned Sounds so `fromSlot` lands at the visual index of
// `beforeSlot`. Program numbers stay; holes stay holes. `beforeSlot` == -1
// means "after the last assigned PC".
inline bool InsertMidiSoundAmongAssigned(Registry& r, int fromSlot, int beforeSlot)
{
  if (fromSlot < 0 || fromSlot >= kMidiSoundSlotCount)
    return false;
  if (beforeSlot != -1 && (beforeSlot < 0 || beforeSlot >= kMidiSoundSlotCount))
    return false;
  if (fromSlot == beforeSlot)
    return true;
  if (!MidiSoundAtSlot(r, fromSlot))
    return false;

  std::vector<int> pcs;
  pcs.reserve(r.midiSoundMap.size());
  for (const auto& kv : r.midiSoundMap)
    pcs.push_back(kv.first);
  std::sort(pcs.begin(), pcs.end());

  const auto fromIt = std::find(pcs.begin(), pcs.end(), fromSlot);
  if (fromIt == pcs.end())
    return false;
  const int fromIndex = static_cast<int>(fromIt - pcs.begin());
  int destIndex = static_cast<int>(pcs.size());
  if (beforeSlot >= 0)
  {
    const auto beforeIt = std::find(pcs.begin(), pcs.end(), beforeSlot);
    if (beforeIt == pcs.end())
      return false;
    destIndex = static_cast<int>(beforeIt - pcs.begin());
  }
  if (fromIndex < destIndex)
    destIndex -= 1;
  if (fromIndex == destIndex)
    return true;

  std::vector<MidiSoundAssignment> sounds;
  sounds.reserve(pcs.size());
  for (int pc : pcs)
    sounds.push_back(r.midiSoundMap[pc]);
  const MidiSoundAssignment moving = sounds[static_cast<size_t>(fromIndex)];
  sounds.erase(sounds.begin() + fromIndex);
  sounds.insert(sounds.begin() + destIndex, moving);
  for (size_t i = 0; i < pcs.size(); ++i)
    r.midiSoundMap[pcs[i]] = sounds[i];
  return true;
}

inline int FollowLiveSlotAfterReorder(const std::map<int, MidiSoundAssignment>& before,
                                      const std::map<int, MidiSoundAssignment>& after, int lastSlot)
{
  if (lastSlot < 0)
    return lastSlot;
  const auto it = before.find(lastSlot);
  if (it == before.end())
    return lastSlot;
  const auto now = after.find(lastSlot);
  if (now != after.end() && now->second.ampId == it->second.ampId && now->second.presetId == it->second.presetId)
    return lastSlot;
  // With duplicates on the board, the row the Sound moved to is the one that did
  // not already hold it before the reorder.
  int firstMatch = -1;
  for (const auto& kv : after)
  {
    if (kv.second.ampId != it->second.ampId || kv.second.presetId != it->second.presetId)
      continue;
    const auto was = before.find(kv.first);
    const bool heldBefore =
      was != before.end() && was->second.ampId == kv.second.ampId && was->second.presetId == kv.second.presetId;
    if (!heldBefore)
      return kv.first;
    if (firstMatch < 0)
      firstMatch = kv.first;
  }
  return firstMatch >= 0 ? firstMatch : lastSlot;
}

// ---------------------------------------------------------------------------
// id minting
// ---------------------------------------------------------------------------

inline std::string MintRawId(const char* prefix)
{
  static thread_local std::mt19937_64 rng{std::random_device{}()};
  std::uniform_int_distribution<uint64_t> dist;
  const uint64_t v = dist(rng);
  static const char* kHex = "0123456789abcdef";
  std::string s = prefix;
  s += '_';
  for (int i = 0; i < 8; ++i)
    s += kHex[(v >> (i * 4)) & 0xF];
  return s;
}

inline bool IdInUse(const Registry& r, const std::string& id)
{
  for (const auto& a : r.amps)
    if (a.id == id)
      return true;
  for (const auto& ir : r.irs)
    if (ir.id == id)
      return true;
  for (const auto& p : r.pedals)
    if (p.id == id)
      return true;
  for (const auto& bank : r.presetBanks)
    for (const auto& pr : bank.second)
      if (pr.id == id)
        return true;
  return false;
}

inline std::string MintId(const Registry& r, const char* prefix)
{
  for (int attempt = 0; attempt < 64; ++attempt)
  {
    std::string id = MintRawId(prefix);
    if (!IdInUse(r, id))
      return id;
  }
  return MintRawId(prefix); // astronomically unlikely to reach here
}

// ---------------------------------------------------------------------------
// JSON (de)serialization
// ---------------------------------------------------------------------------

inline nlohmann::json CustomAmpToJson(const custom::CustomAmp& a)
{
  nlohmann::json j;
  j["id"] = a.id;
  j["name"] = a.name;
  j["art"] = a.art;
  j["cabNames"] = {a.cabNames[0], a.cabNames[1], a.cabNames[2]};
  nlohmann::json files = nlohmann::json::array();
  for (const auto& f : a.files)
    files.push_back({{"file", f.file}, {"slot", f.slot}, {"channel", f.channel}, {"storedPath", f.storedPath}});
  j["files"] = files;
  return j;
}

// Returns false (and leaves `out` untouched) when the entry is too malformed to
// use (no id). Otherwise fills `out`, clamping/skipping bad sub-fields.
inline bool CustomAmpFromJson(const nlohmann::json& j, custom::CustomAmp& out)
{
  if (!j.is_object() || !j.contains("id") || !j["id"].is_string())
    return false;
  out = custom::CustomAmp{};
  out.id = j["id"].get<std::string>();
  if (out.id.empty())
    return false;
  if (j.contains("name") && j["name"].is_string())
    out.name = j["name"].get<std::string>();
  if (j.contains("art") && j["art"].is_number_integer())
  {
    const int rawArt = j["art"].get<int>();
    // Preserve non-negative IDs on load for future forward compatibility; render
    // boundaries normalize via positive modulo kNumCustomArts.
    out.art =
      (rawArt >= 0) ? rawArt : (((rawArt % custom::kNumCustomArts) + custom::kNumCustomArts) % custom::kNumCustomArts);
  }
  if (j.contains("cabNames") && j["cabNames"].is_array())
  {
    const auto& cn = j["cabNames"];
    for (int i = 0; i < custom::kNumCabSlots && i < static_cast<int>(cn.size()); ++i)
      if (cn[i].is_string())
        out.cabNames[(size_t)i] = cn[i].get<std::string>();
  }
  // Lenient-read clamp: enforce the 3-char cab-name rule on load so a
  // hand-edited or migrated registry can never overflow the cabinet row.
  custom::NormalizeAmpCabNames(out);
  if (j.contains("files") && j["files"].is_array())
  {
    for (const auto& f : j["files"])
    {
      if (!f.is_object() || !f.contains("file") || !f["file"].is_string())
        continue;
      custom::CustomNamFile cf;
      cf.file = f["file"].get<std::string>();
      if (f.contains("slot") && f["slot"].is_number_integer())
        cf.slot = f["slot"].get<int>();
      if (f.contains("channel") && f["channel"].is_number_integer())
        cf.channel = f["channel"].get<int>();
      if (f.contains("storedPath") && f["storedPath"].is_string())
        cf.storedPath = f["storedPath"].get<std::string>();
      out.files.push_back(cf);
    }
  }
  return true;
}

inline nlohmann::json MidiSoundMapToJson(const std::map<int, MidiSoundAssignment>& map)
{
  nlohmann::json midi = nlohmann::json::array();
  for (const auto& slot : map)
    midi.push_back({{"slot", slot.first}, {"ampId", slot.second.ampId}, {"presetId", slot.second.presetId}});
  return midi;
}

inline nlohmann::json RegistryToJson(const Registry& r)
{
  nlohmann::json j;
  j["schemaVersion"] = r.passthroughSchema > kContentSchemaVersion ? r.passthroughSchema : kContentSchemaVersion;
  j["nextPedalIndex"] = r.nextPedalIndex;

  nlohmann::json amps = nlohmann::json::array();
  for (const auto& a : r.amps)
    amps.push_back(CustomAmpToJson(a));
  j["customAmps"] = amps;

  nlohmann::json irs = nlohmann::json::array();
  for (const auto& ir : r.irs)
  {
    nlohmann::json item = {{"id", ir.id}, {"name", ir.name}, {"path", ir.file}};
    // An absent trimDb is what marks an IR the trim migration still has to measure
    // (see RegistryFromJson), so an uncalibrated entry must not gain one on save.
    if (ir.trimCalibrated)
      item["trimDb"] = ir.trimDb;
    item["lowCutHz"] = ir.lowCutHz;
    item["highCutHz"] = ir.highCutHz;
    irs.push_back(std::move(item));
  }
  j["irLibrary"] = irs;

  nlohmann::json peds = nlohmann::json::array();
  for (const auto& p : r.pedals)
    peds.push_back(
      {{"id", p.id}, {"name", p.name}, {"group", p.group}, {"path", p.file}, {"legacyIndex", p.legacyIndex}});
  j["customPedals"] = peds;

  nlohmann::json banks = nlohmann::json::object();
  for (const auto& bank : r.presetBanks)
  {
    nlohmann::json arr = nlohmann::json::array();
    for (const auto& pr : bank.second)
      arr.push_back({{"id", pr.id}, {"name", pr.name}, {"settings", AmpSettingsToJson(pr.settings)}});
    banks[bank.first] = arr;
  }
  j["presetBanks"] = banks;

  // Only the pre-1.3.0 scenes this file was read with; live scenes never come
  // here (see kContentSchemaVersion v4). A library that never had them never
  // gains the key.
  if (!r.legacyCustomScenes.empty())
    j["customScenes"] = CustomScenesToJson(r.legacyCustomScenes);
  j["midiSoundMap"] = MidiSoundMapToJson(r.midiSoundMap);

  if (r.passthrough.is_object())
  {
    for (auto it = r.passthrough.begin(); it != r.passthrough.end(); ++it)
    {
      if (!j.contains(it.key()))
        j[it.key()] = it.value();
    }
  }

  return j;
}

// Tolerant reader. Returns the parsed registry; `healed` (optional) is set true
// when any entry was skipped/clamped so callers can rewrite the file.
inline Registry RegistryFromJson(const nlohmann::json& j, bool* healed = nullptr)
{
  Registry r;
  bool h = false;

  if (j.contains("schemaVersion") && j["schemaVersion"].is_number_integer())
  {
    const int version = j["schemaVersion"].get<int>();
    if (version > kContentSchemaVersion)
      r.passthroughSchema = version;
  }

  if (j.contains("nextPedalIndex") && j["nextPedalIndex"].is_number_integer())
    r.nextPedalIndex = std::max(kCustomPedalIndexBase, j["nextPedalIndex"].get<int>());

  if (j.contains("customAmps") && j["customAmps"].is_array())
  {
    for (const auto& a : j["customAmps"])
    {
      custom::CustomAmp amp;
      if (CustomAmpFromJson(a, amp))
        r.amps.push_back(std::move(amp));
      else
        h = true;
    }
  }

  if (j.contains("irLibrary") && j["irLibrary"].is_array())
  {
    for (const auto& ir : j["irLibrary"])
    {
      if (!ir.is_object() || !ir.contains("id") || !ir["id"].is_string() || ir["id"].get<std::string>().empty())
      {
        h = true;
        continue;
      }
      IRItem item;
      item.id = ir["id"].get<std::string>();
      if (ir.contains("name") && ir["name"].is_string())
        item.name = ir["name"].get<std::string>();
      if (ir.contains("path") && ir["path"].is_string())
        item.file = ir["path"].get<std::string>();
      // Per-IR shaping (v3). Presence of "trimDb" marks the entry as calibrated;
      // a v2 entry without it is left uncalibrated so the plugin auto-normalizes
      // it once from the .wav (retroactively fixing the "too quiet" complaint).
      if (ir.contains("trimDb") && ir["trimDb"].is_number())
      {
        item.trimDb = ClampIrTrimDb(ir["trimDb"].get<double>());
        item.trimCalibrated = true;
      }
      if (ir.contains("lowCutHz") && ir["lowCutHz"].is_number())
        item.lowCutHz = ClampIrLowCutHz(ir["lowCutHz"].get<double>());
      if (ir.contains("highCutHz") && ir["highCutHz"].is_number())
        item.highCutHz = ClampIrHighCutHz(ir["highCutHz"].get<double>());
      r.irs.push_back(std::move(item));
    }
  }

  if (j.contains("customPedals") && j["customPedals"].is_array())
  {
    for (const auto& p : j["customPedals"])
    {
      if (!p.is_object() || !p.contains("id") || !p["id"].is_string() || p["id"].get<std::string>().empty())
      {
        h = true;
        continue;
      }
      PedalItem item;
      item.id = p["id"].get<std::string>();
      if (p.contains("name") && p["name"].is_string())
        item.name = p["name"].get<std::string>();
      if (p.contains("group") && p["group"].is_string())
        item.group = p["group"].get<std::string>();
      if (p.contains("path") && p["path"].is_string())
        item.file = p["path"].get<std::string>();
      if (p.contains("legacyIndex") && p["legacyIndex"].is_number_integer())
        item.legacyIndex = p["legacyIndex"].get<int>();
      r.pedals.push_back(std::move(item));
      r.nextPedalIndex = std::max(r.nextPedalIndex, item.legacyIndex + 1);
    }
  }

  if (j.contains("presetBanks") && j["presetBanks"].is_object())
  {
    for (const auto& bank : j["presetBanks"].items())
    {
      if (!bank.value().is_array())
        continue;
      std::vector<Preset> presets;
      for (const auto& pr : bank.value())
      {
        if (!pr.is_object() || !pr.contains("id") || !pr["id"].is_string() || pr["id"].get<std::string>().empty())
        {
          h = true;
          continue;
        }
        Preset preset;
        preset.id = pr["id"].get<std::string>();
        if (pr.contains("name") && pr["name"].is_string())
          preset.name = pr["name"].get<std::string>();
        if (pr.contains("settings") && pr["settings"].is_object())
        {
          if (AmpSettingsFromJson(pr["settings"], preset.settings))
            h = true;
        }
        presets.push_back(std::move(preset));
      }
      if (!presets.empty())
        r.presetBanks[bank.key()] = std::move(presets);
    }
  }

  // Pre-1.3.0 shared scenes: the migration source (see Registry). Not a `healed`
  // trigger: the key's presence is expected on an old file and does not mean
  // anything was malformed.
  if (j.contains("customScenes") && j["customScenes"].is_object())
  {
    for (const auto& sc : j["customScenes"].items())
    {
      if (!sc.value().is_object())
        continue;
      VoLumAmpSettings settings;
      if (AmpSettingsFromJson(sc.value(), settings))
        h = true;
      r.legacyCustomScenes[sc.key()] = settings;
    }
  }

  r.hasMidiSoundMap = j.contains("midiSoundMap");
  if (r.hasMidiSoundMap && j["midiSoundMap"].is_array())
  {
    for (const auto& e : j["midiSoundMap"])
    {
      if (!e.is_object() || !e.contains("slot") || !e["slot"].is_number_integer())
      {
        h = true;
        continue;
      }
      MidiSoundAssignment a;
      if (e.contains("ampId") && e["ampId"].is_string())
        a.ampId = e["ampId"].get<std::string>();
      if (e.contains("presetId") && e["presetId"].is_string())
        a.presetId = e["presetId"].get<std::string>();
      // An entry with neither id is an unassigned slot, which is the same thing
      // as no entry at all; keeping it would only make an empty map look busy.
      if (a.ampId.empty() && a.presetId.empty())
        continue;
      const int slot = e["slot"].get<int>();
      if (slot < 0 || slot >= kMidiSoundSlotCount)
      {
        h = true;
        continue;
      }
      r.midiSoundMap[slot] = std::move(a);
    }
  }

  if (j.is_object())
  {
    static const char* kKnown[] = {"schemaVersion", "nextPedalIndex", "customAmps",   "irLibrary",
                                   "customPedals",  "presetBanks",    "customScenes", "midiSoundMap"};
    for (auto it = j.begin(); it != j.end(); ++it)
    {
      bool known = false;
      for (const char* key : kKnown)
      {
        if (it.key() == key)
          known = true;
      }
      if (!known)
        r.passthrough[it.key()] = it.value();
    }
  }

  if (healed)
    *healed = h;
  return r;
}

// ---------------------------------------------------------------------------
// MIDI slot resolution
// ---------------------------------------------------------------------------

// What the allocation list shows for one slot. A slot whose Sound no longer
// exists is Invalid, not empty: the number stays with the player's pedalboard and
// the neighbour must not inherit it, so deleting content can only ever turn a row
// red - never renumber the rows below it.
enum class MidiSlotState
{
  Unassigned, // no entry: Program Change on it is ignored
  Valid,
  Invalid // assigned, but the amp or preset is gone (red in the list)
};

inline bool MidiAmpIdResolves(const Registry& r, const std::string& ampId, int factoryAmpCount)
{
  if (ampId.empty())
    return false;
  if (IsFactoryOwnerKey(ampId))
  {
    const std::string idxPart = ampId.substr(8);
    if (idxPart.empty())
      return false;
    for (char c : idxPart)
      if (!std::isdigit(static_cast<unsigned char>(c)))
        return false;
    const long idx = std::strtol(idxPart.c_str(), nullptr, 10);
    return idx >= 0 && idx < static_cast<long>(factoryAmpCount);
  }
  for (const auto& a : r.amps)
    if (a.id == ampId)
      return true;
  return false;
}

inline bool MidiPresetIdResolves(const Registry& r, const std::string& ampId, const std::string& presetId)
{
  if (presetId.empty())
    return true; // amp-only Sound: nothing to resolve
  // A Factory preset is shipped, not a library item, so it can never be looked up
  // in a bank. It is valid as long as it belongs to the slot's amp.
  if (IsFactoryPresetId(presetId))
    return presetId.rfind(ampId + ":", 0) == 0;
  const auto bank = r.presetBanks.find(ampId);
  if (bank == r.presetBanks.end())
    return false;
  for (const auto& pr : bank->second)
    if (pr.id == presetId)
      return true;
  return false;
}

inline MidiSlotState ResolveMidiSlot(const Registry& r, int slot, int factoryAmpCount)
{
  const auto it = r.midiSoundMap.find(slot);
  if (it == r.midiSoundMap.end())
    return MidiSlotState::Unassigned;
  if (!MidiAmpIdResolves(r, it->second.ampId, factoryAmpCount))
    return MidiSlotState::Invalid;
  return MidiPresetIdResolves(r, it->second.ampId, it->second.presetId) ? MidiSlotState::Valid : MidiSlotState::Invalid;
}

// ---------------------------------------------------------------------------
// Three-way merge by stable id
// ---------------------------------------------------------------------------
//
// Two VoLums - a DAW instance and the standalone, or two DAW tracks - are two
// writers of one `volum-content.json`. Serializing them with a lock is only half
// the answer: whoever writes second still has a whole catalog in memory that was
// read before the first one saved, so a plain write drops the other's work. This
// is where an IR imported in standalone used to vanish when the DAW next saved a
// preset.
//
// So a save is a merge, not a write. Three inputs:
//
//   disk      - what is on disk right now, read under the lock;
//   baseline  - what this writer last read or wrote (its idea of "unchanged");
//   current   - what this writer has in memory.
//
// `current` vs `baseline` says what *this* writer changed, by stable id. Only
// those changes are replayed onto `disk`. An item this writer never touched is
// left exactly as `disk` has it, even if `disk` is newer - so a sibling's edit is
// not reverted by a writer that merely happened to have the item loaded. Where
// both edited the same id, this writer wins (same-id last-writer-wins, as locked
// in the map ticket).
//
// Structural equality over persisted registry state, matching RegistryToJson
// semantics without building nlohmann::json DOM trees. Verified field-by-field
// against RegistryToJson in test_volum_content_store.cpp.

inline int EffectiveSchemaVersion(const Registry& r)
{
  return r.passthroughSchema > kContentSchemaVersion ? r.passthroughSchema : kContentSchemaVersion;
}

inline bool IsReservedRegistryKey(const std::string& key, bool hasCustomScenes)
{
  return key == "schemaVersion" || key == "nextPedalIndex" || key == "customAmps" || key == "irLibrary"
         || key == "customPedals" || key == "presetBanks" || key == "midiSoundMap"
         || (hasCustomScenes && key == "customScenes");
}

inline bool SameContentItem(const custom::CustomAmp& a, const custom::CustomAmp& b)
{
  if (a.id != b.id || a.name != b.name || a.art != b.art || a.cabNames != b.cabNames
      || a.files.size() != b.files.size())
    return false;
  for (std::size_t i = 0; i < a.files.size(); ++i)
  {
    const auto& x = a.files[i];
    const auto& y = b.files[i];
    if (x.file != y.file || x.slot != y.slot || x.channel != y.channel || x.storedPath != y.storedPath)
      return false;
  }
  return true;
}

inline bool SameContentItem(const IRItem& a, const IRItem& b)
{
  if (a.id != b.id || a.name != b.name || a.file != b.file || a.trimCalibrated != b.trimCalibrated
      || a.lowCutHz != b.lowCutHz || a.highCutHz != b.highCutHz)
    return false;
  return !a.trimCalibrated || a.trimDb == b.trimDb;
}

inline bool SameContentItem(const PedalItem& a, const PedalItem& b)
{
  return a.id == b.id && a.name == b.name && a.group == b.group && a.file == b.file && a.legacyIndex == b.legacyIndex;
}

inline bool SameContentItem(const Preset& a, const Preset& b)
{
  return a.id == b.id && a.name == b.name && AmpSettingsPersistedEqual(a.settings, b.settings);
}

inline bool SameContentItem(const MidiSoundAssignment& a, const MidiSoundAssignment& b)
{
  return a.ampId == b.ampId && a.presetId == b.presetId;
}

inline bool RegistryEquals(const Registry& a, const Registry& b)
{
  if (EffectiveSchemaVersion(a) != EffectiveSchemaVersion(b) || a.nextPedalIndex != b.nextPedalIndex
      || a.amps.size() != b.amps.size() || a.irs.size() != b.irs.size() || a.pedals.size() != b.pedals.size()
      || a.presetBanks.size() != b.presetBanks.size() || a.midiSoundMap.size() != b.midiSoundMap.size()
      || a.legacyCustomScenes.empty() != b.legacyCustomScenes.empty())
    return false;

  for (std::size_t i = 0; i < a.amps.size(); ++i)
    if (!SameContentItem(a.amps[i], b.amps[i]))
      return false;

  for (std::size_t i = 0; i < a.irs.size(); ++i)
    if (!SameContentItem(a.irs[i], b.irs[i]))
      return false;

  for (std::size_t i = 0; i < a.pedals.size(); ++i)
    if (!SameContentItem(a.pedals[i], b.pedals[i]))
      return false;

  {
    auto ib = b.presetBanks.begin();
    for (const auto& bank : a.presetBanks)
    {
      if (bank.first != ib->first || bank.second.size() != ib->second.size())
        return false;
      for (std::size_t i = 0; i < bank.second.size(); ++i)
        if (!SameContentItem(bank.second[i], ib->second[i]))
          return false;
      ++ib;
    }
  }

  {
    auto mb = b.midiSoundMap.begin();
    for (const auto& m : a.midiSoundMap)
    {
      if (m.first != mb->first || !SameContentItem(m.second, mb->second))
        return false;
      ++mb;
    }
  }

  if (!a.legacyCustomScenes.empty())
  {
    auto ia = a.legacyCustomScenes.begin();
    auto ib = b.legacyCustomScenes.begin();
    while (ia != a.legacyCustomScenes.end() && ia->first.empty())
      ++ia;
    while (ib != b.legacyCustomScenes.end() && ib->first.empty())
      ++ib;
    while (ia != a.legacyCustomScenes.end() && ib != b.legacyCustomScenes.end())
    {
      if (ia->first != ib->first || !AmpSettingsPersistedEqual(ia->second, ib->second))
        return false;
      ++ia;
      ++ib;
    }
    if (ia != a.legacyCustomScenes.end() || ib != b.legacyCustomScenes.end())
      return false;
  }

  const bool aHasPt = a.passthrough.is_object() && !a.passthrough.empty();
  const bool bHasPt = b.passthrough.is_object() && !b.passthrough.empty();
  if (aHasPt || bHasPt)
  {
    const bool hasCustomScenes = !a.legacyCustomScenes.empty();
    std::size_t aCount = 0;
    if (aHasPt)
    {
      for (auto it = a.passthrough.begin(); it != a.passthrough.end(); ++it)
      {
        if (IsReservedRegistryKey(it.key(), hasCustomScenes))
          continue;
        ++aCount;
        if (!bHasPt || !b.passthrough.contains(it.key()) || !(b.passthrough.at(it.key()) == it.value()))
          return false;
      }
    }
    std::size_t bCount = 0;
    if (bHasPt)
    {
      for (auto it = b.passthrough.begin(); it != b.passthrough.end(); ++it)
      {
        if (!IsReservedRegistryKey(it.key(), hasCustomScenes))
          ++bCount;
      }
    }
    if (aCount != bCount)
      return false;
  }

  return true;
}

// Direct compact JSON serializer matching RegistryToJson(r).dump() without
// allocating an nlohmann::json DOM tree. Returns false on invalid UTF-8 in any
// string field, matching WriteJsonAtomically's rejection contract.
inline bool SerializeRegistryCompact(const Registry& r, std::string& out, bool skipEmptyBanks = false,
                                     int overrideNextPedalIndex = -1, int overridePassthroughSchema = -1)
{
  using volum::detail::AppendJsonDouble;
  using volum::detail::AppendJsonInt;
  using volum::detail::AppendJsonString;

  out.clear();
  std::size_t totalPresets = 0;
  for (const auto& bank : r.presetBanks)
    totalPresets += bank.second.size();
  const std::size_t estimated = 256 + r.amps.size() * 512 + r.irs.size() * 160 + r.pedals.size() * 160
                                + totalPresets * 3700 + r.legacyCustomScenes.size() * 3600 + r.midiSoundMap.size() * 80;
  out.reserve(estimated);

  const int rawSchema = overridePassthroughSchema >= 0 ? overridePassthroughSchema : r.passthroughSchema;
  const int schemaVer = rawSchema > kContentSchemaVersion ? rawSchema : kContentSchemaVersion;
  const int nextPedal = overrideNextPedalIndex >= 0 ? overrideNextPedalIndex : r.nextPedalIndex;

  out.append("{\"schemaVersion\":");
  AppendJsonInt(out, schemaVer);
  out.append(",\"nextPedalIndex\":");
  AppendJsonInt(out, nextPedal);

  // customAmps
  out.append(",\"customAmps\":[");
  for (std::size_t i = 0; i < r.amps.size(); ++i)
  {
    if (i > 0)
      out.push_back(',');
    const auto& a = r.amps[i];
    out.append("{\"id\":");
    if (!AppendJsonString(out, a.id))
      return false;
    out.append(",\"name\":");
    if (!AppendJsonString(out, a.name))
      return false;
    out.append(",\"art\":");
    AppendJsonInt(out, a.art);
    out.append(",\"cabNames\":[");
    for (int c = 0; c < custom::kNumCabSlots; ++c)
    {
      if (c > 0)
        out.push_back(',');
      if (!AppendJsonString(out, a.cabNames[static_cast<std::size_t>(c)]))
        return false;
    }
    out.append("],\"files\":[");
    for (std::size_t fi = 0; fi < a.files.size(); ++fi)
    {
      if (fi > 0)
        out.push_back(',');
      const auto& f = a.files[fi];
      out.append("{\"file\":");
      if (!AppendJsonString(out, f.file))
        return false;
      out.append(",\"slot\":");
      AppendJsonInt(out, f.slot);
      out.append(",\"channel\":");
      AppendJsonInt(out, f.channel);
      out.append(",\"storedPath\":");
      if (!AppendJsonString(out, f.storedPath))
        return false;
      out.push_back('}');
    }
    out.append("]}");
  }
  out.push_back(']');

  // irLibrary
  out.append(",\"irLibrary\":[");
  for (std::size_t i = 0; i < r.irs.size(); ++i)
  {
    if (i > 0)
      out.push_back(',');
    const auto& ir = r.irs[i];
    out.append("{\"id\":");
    if (!AppendJsonString(out, ir.id))
      return false;
    out.append(",\"name\":");
    if (!AppendJsonString(out, ir.name))
      return false;
    out.append(",\"path\":");
    if (!AppendJsonString(out, ir.file))
      return false;
    if (ir.trimCalibrated)
    {
      out.append(",\"trimDb\":");
      AppendJsonDouble(out, ir.trimDb);
    }
    out.append(",\"lowCutHz\":");
    AppendJsonDouble(out, ir.lowCutHz);
    out.append(",\"highCutHz\":");
    AppendJsonDouble(out, ir.highCutHz);
    out.push_back('}');
  }
  out.push_back(']');

  // customPedals
  out.append(",\"customPedals\":[");
  for (std::size_t i = 0; i < r.pedals.size(); ++i)
  {
    if (i > 0)
      out.push_back(',');
    const auto& p = r.pedals[i];
    out.append("{\"id\":");
    if (!AppendJsonString(out, p.id))
      return false;
    out.append(",\"name\":");
    if (!AppendJsonString(out, p.name))
      return false;
    out.append(",\"group\":");
    if (!AppendJsonString(out, p.group))
      return false;
    out.append(",\"path\":");
    if (!AppendJsonString(out, p.file))
      return false;
    out.append(",\"legacyIndex\":");
    AppendJsonInt(out, p.legacyIndex);
    out.push_back('}');
  }
  out.push_back(']');

  // presetBanks
  out.append(",\"presetBanks\":{");
  bool firstBank = true;
  for (const auto& bank : r.presetBanks)
  {
    if (skipEmptyBanks && bank.second.empty())
      continue;
    if (!firstBank)
      out.push_back(',');
    firstBank = false;
    if (!AppendJsonString(out, bank.first))
      return false;
    out.append(":[");
    for (std::size_t pi = 0; pi < bank.second.size(); ++pi)
    {
      if (pi > 0)
        out.push_back(',');
      const auto& pr = bank.second[pi];
      out.append("{\"id\":");
      if (!AppendJsonString(out, pr.id))
        return false;
      out.append(",\"name\":");
      if (!AppendJsonString(out, pr.name))
        return false;
      out.append(",\"settings\":");
      if (!AppendAmpSettingsJson(out, pr.settings))
        return false;
      out.push_back('}');
    }
    out.push_back(']');
  }
  out.push_back('}');

  // legacyCustomScenes ("customScenes")
  const bool hasCustomScenes = !r.legacyCustomScenes.empty();
  if (hasCustomScenes)
  {
    out.append(",\"customScenes\":{");
    bool firstScene = true;
    for (const auto& entry : r.legacyCustomScenes)
    {
      if (entry.first.empty())
        continue;
      if (!firstScene)
        out.push_back(',');
      firstScene = false;
      if (!AppendJsonString(out, entry.first))
        return false;
      out.push_back(':');
      if (!AppendAmpSettingsJson(out, entry.second))
        return false;
    }
    out.push_back('}');
  }

  // midiSoundMap
  out.append(",\"midiSoundMap\":[");
  bool firstMidi = true;
  for (const auto& slot : r.midiSoundMap)
  {
    if (!firstMidi)
      out.push_back(',');
    firstMidi = false;
    out.append("{\"slot\":");
    AppendJsonInt(out, slot.first);
    out.append(",\"ampId\":");
    if (!AppendJsonString(out, slot.second.ampId))
      return false;
    out.append(",\"presetId\":");
    if (!AppendJsonString(out, slot.second.presetId))
      return false;
    out.push_back('}');
  }
  out.push_back(']');

  // Unknown passthrough keys from newer schema versions
  if (r.passthrough.is_object() && !r.passthrough.empty())
  {
    try
    {
      for (auto it = r.passthrough.begin(); it != r.passthrough.end(); ++it)
      {
        if (IsReservedRegistryKey(it.key(), hasCustomScenes))
          continue;
        out.push_back(',');
        if (!AppendJsonString(out, it.key()))
          return false;
        out.push_back(':');
        out.append(it.value().dump());
      }
    }
    catch (const std::exception&)
    {
      return false;
    }
  }

  out.push_back('}');
  return true;
}

// 128-bit streaming raw-bytes digest + exact byte count (SipHash-2-4-128).
// Used to detect any external/sibling modification to volum-content.json even
// when file size and mtime are unchanged, without relying on filesystem
// timestamp granularity or allocating heap memory.
struct FileDigest
{
  uint64_t size = 0;
  uint64_t h0 = 0;
  uint64_t h1 = 0;
  bool valid = false;

  bool operator==(const FileDigest& o) const { return valid && o.valid && size == o.size && h0 == o.h0 && h1 == o.h1; }
  bool operator!=(const FileDigest& o) const { return !(*this == o); }
};

// Standard SipHash-2-4 with 128-bit output (Aumasson & Bernstein, 2012).
class SipHash128
{
public:
  explicit SipHash128(uint64_t k0 = 0x0706050403020100ULL, uint64_t k1 = 0x0F0E0D0C0B0A0908ULL)
  : mV0(0x736F6D6570736575ULL ^ k0)
  , mV1(0x646F72616E646F6DULL ^ k1 ^ 0xEEULL)
  , mV2(0x6C7967656E657261ULL ^ k0)
  , mV3(0x7465646279746573ULL ^ k1)
  {
  }

  void Update(const void* data, std::size_t len)
  {
    if (len == 0)
      return;
    const auto* p = static_cast<const uint8_t*>(data);
    mSize += len;

    if (mTailLen > 0)
    {
      const std::size_t take = std::min(8 - mTailLen, len);
      std::memcpy(mTail + mTailLen, p, take);
      mTailLen += take;
      p += take;
      len -= take;
      if (mTailLen == 8)
      {
        Absorb(LoadLE64(mTail));
        mTailLen = 0;
      }
    }
    while (len >= 8)
    {
      Absorb(LoadLE64(p));
      p += 8;
      len -= 8;
    }
    if (len > 0)
    {
      std::memcpy(mTail, p, len);
      mTailLen = len;
    }
  }

  FileDigest Finish() const
  {
    uint64_t v0 = mV0, v1 = mV1, v2 = mV2, v3 = mV3;
    uint64_t b = mSize << 56;
    for (std::size_t i = 0; i < mTailLen; ++i)
      b |= static_cast<uint64_t>(mTail[i]) << (i * 8);
    v3 ^= b;
    SipRound(v0, v1, v2, v3);
    SipRound(v0, v1, v2, v3);
    v0 ^= b;

    v2 ^= 0xEEULL;
    for (int i = 0; i < 4; ++i)
      SipRound(v0, v1, v2, v3);
    const uint64_t h0 = v0 ^ v1 ^ v2 ^ v3;

    v1 ^= 0xDDULL;
    for (int i = 0; i < 4; ++i)
      SipRound(v0, v1, v2, v3);
    const uint64_t h1 = v0 ^ v1 ^ v2 ^ v3;

    return FileDigest{mSize, h0, h1, true};
  }

private:
  static uint64_t RotL(uint64_t x, unsigned r) { return (x << r) | (x >> (64 - r)); }

  static uint64_t LoadLE64(const uint8_t* p)
  {
    return static_cast<uint64_t>(p[0]) | (static_cast<uint64_t>(p[1]) << 8) | (static_cast<uint64_t>(p[2]) << 16)
           | (static_cast<uint64_t>(p[3]) << 24) | (static_cast<uint64_t>(p[4]) << 32)
           | (static_cast<uint64_t>(p[5]) << 40) | (static_cast<uint64_t>(p[6]) << 48)
           | (static_cast<uint64_t>(p[7]) << 56);
  }

  static void SipRound(uint64_t& v0, uint64_t& v1, uint64_t& v2, uint64_t& v3)
  {
    v0 += v1;
    v1 = RotL(v1, 13);
    v1 ^= v0;
    v0 = RotL(v0, 32);
    v2 += v3;
    v3 = RotL(v3, 16);
    v3 ^= v2;
    v0 += v3;
    v3 = RotL(v3, 21);
    v3 ^= v0;
    v2 += v1;
    v1 = RotL(v1, 17);
    v1 ^= v2;
    v2 = RotL(v2, 32);
  }

  void Absorb(uint64_t m)
  {
    mV3 ^= m;
    SipRound(mV0, mV1, mV2, mV3);
    SipRound(mV0, mV1, mV2, mV3);
    mV0 ^= m;
  }

  uint64_t mV0 = 0;
  uint64_t mV1 = 0;
  uint64_t mV2 = 0;
  uint64_t mV3 = 0;
  uint64_t mSize = 0;
  uint8_t mTail[8] = {};
  std::size_t mTailLen = 0;
};

inline FileDigest HashBytes(const void* data, std::size_t len)
{
  SipHash128 h;
  h.Update(data, len);
  return h.Finish();
}

enum class FileProbeStatus
{
  Ok,
  NotFound,
  NotWritable,
  Unreadable
};

namespace detail
{

struct ScopedNativeFile
{
#ifdef _WIN32
  HANDLE handle = INVALID_HANDLE_VALUE;
  explicit ScopedNativeFile(HANDLE h = INVALID_HANDLE_VALUE)
  : handle(h)
  {
  }
  ~ScopedNativeFile()
  {
    if (handle != INVALID_HANDLE_VALUE)
      CloseHandle(handle);
  }
  bool Valid() const { return handle != INVALID_HANDLE_VALUE; }
#else
  int fd = -1;
  explicit ScopedNativeFile(int f = -1)
  : fd(f)
  {
  }
  ~ScopedNativeFile()
  {
    if (fd >= 0)
      ::close(fd);
  }
  bool Valid() const { return fd >= 0; }
#endif
  ScopedNativeFile(const ScopedNativeFile&) = delete;
  ScopedNativeFile& operator=(const ScopedNativeFile&) = delete;
};

// Verify that `dir` permits creating temp files / atomic rename without writing
// a probe file on every clean save.
inline bool IsDirectoryWritable(const std::filesystem::path& dir)
{
  if (dir.empty())
    return false;
#ifdef _WIN32
  ScopedNativeFile h(CreateFileW(dir.c_str(), FILE_ADD_FILE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                 nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
  if (!h.Valid())
    return false;
  BY_HANDLE_FILE_INFORMATION info{};
  return GetFileInformationByHandle(h.handle, &info) != 0 && (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
  return ::access(dir.c_str(), W_OK | X_OK) == 0;
#endif
}

// Single-pass stack-buffered regular-file reader shared by ProbeAndHashFile and
// ReadWholeRegularFile. Follows symlinks to regular files (matching
// std::filesystem::is_regular_file) while rejecting directories, FIFOs,
// sockets, and devices without blocking (POSIX opens with O_NONBLOCK before
// fstat). Wrapped in ScopedNativeFile so callback allocations cannot leak fds.
template <typename SizeHintFn, typename ChunkFn>
inline FileProbeStatus StreamRegularFile(const std::filesystem::path& path, bool requireWritable,
                                         SizeHintFn&& onSizeHint, ChunkFn&& onChunk)
{
  if (path.empty())
    return FileProbeStatus::NotFound;

  char buf[65536];
#ifdef _WIN32
  const DWORD access = requireWritable ? (GENERIC_READ | GENERIC_WRITE) : GENERIC_READ;
  ScopedNativeFile file(CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
  if (!file.Valid())
  {
    const DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND)
      return FileProbeStatus::NotFound;
    if (requireWritable && err == ERROR_ACCESS_DENIED)
      return FileProbeStatus::NotWritable;
    return FileProbeStatus::Unreadable;
  }
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(file.handle, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0
      || GetFileType(file.handle) != FILE_TYPE_DISK)
    return FileProbeStatus::Unreadable;
  LARGE_INTEGER fileSize{};
  if (GetFileSizeEx(file.handle, &fileSize) && fileSize.QuadPart > 0)
    onSizeHint(static_cast<std::size_t>(fileSize.QuadPart));
  for (;;)
  {
    DWORD got = 0;
    if (!ReadFile(file.handle, buf, static_cast<DWORD>(sizeof(buf)), &got, nullptr))
      return FileProbeStatus::Unreadable;
    if (got == 0)
      break;
    onChunk(buf, static_cast<std::size_t>(got));
  }
  return FileProbeStatus::Ok;
#else
  const int flags = (requireWritable ? O_RDWR : O_RDONLY) | O_NONBLOCK;
  ScopedNativeFile file(::open(path.c_str(), flags));
  if (!file.Valid())
  {
    const int err = errno;
    if (err == ENOENT)
      return FileProbeStatus::NotFound;
    if (requireWritable && (err == EACCES || err == EROFS || err == EPERM))
      return FileProbeStatus::NotWritable;
    return FileProbeStatus::Unreadable;
  }
  struct stat st
  {
  };
  if (::fstat(file.fd, &st) != 0 || !S_ISREG(st.st_mode))
    return FileProbeStatus::Unreadable;
  if (requireWritable && (st.st_mode & S_IWUSR) == 0)
    return FileProbeStatus::NotWritable;
  if (st.st_size > 0)
    onSizeHint(static_cast<std::size_t>(st.st_size));
  for (;;)
  {
    const ssize_t n = ::read(file.fd, buf, sizeof(buf));
    if (n == 0)
      break;
    if (n < 0)
    {
      if (errno == EINTR)
        continue;
      return FileProbeStatus::Unreadable;
    }
    onChunk(buf, static_cast<std::size_t>(n));
  }
  return FileProbeStatus::Ok;
#endif
}

inline std::filesystem::path NormalizeBaseDir(const std::filesystem::path& p)
{
  if (p.empty())
    return {};
  std::filesystem::path n = p.lexically_normal();
  while (!n.empty() && n.filename().empty() && n != n.root_path())
    n = n.parent_path();
  return n;
}

} // namespace detail

inline FileProbeStatus ProbeAndHashFile(const std::filesystem::path& path, bool requireWritable, FileDigest& outDigest)
{
  outDigest = FileDigest{};
  SipHash128 hasher;
  const FileProbeStatus st = detail::StreamRegularFile(
    path, requireWritable, [](std::size_t) {}, [&](const char* p, std::size_t n) { hasher.Update(p, n); });
  if (st == FileProbeStatus::Ok)
    outDigest = hasher.Finish();
  return st;
}

inline bool ReadWholeRegularFile(const std::filesystem::path& path, std::string& out)
{
  out.clear();
  const FileProbeStatus st = detail::StreamRegularFile(
    path, /*requireWritable=*/false, [&](std::size_t hint) { out.reserve(hint); },
    [&](const char* p, std::size_t n) { out.append(p, n); });
  if (st != FileProbeStatus::Ok)
  {
    out.clear();
    return false;
  }
  return true;
}

// Replay this writer's id-level changes to one library collection onto `target`.
// Adds land at the end in `current` order; an item already in `target` keeps its
// position so a merge never reshuffles a list the user is looking at.
template <typename T>
void MergeContentVector(std::vector<T>& target, const std::vector<T>& baseline, const std::vector<T>& current)
{
  const bool useIndex = (baseline.size() + current.size() + target.size()) > 32;
  if (!useIndex)
  {
    auto findById = [](std::vector<T>& v, const std::string& id) -> T* {
      for (auto& e : v)
        if (e.id == id)
          return &e;
      return nullptr;
    };
    auto findConstById = [](const std::vector<T>& v, const std::string& id) -> const T* {
      for (const auto& e : v)
        if (e.id == id)
          return &e;
      return nullptr;
    };

    for (const auto& was : baseline)
    {
      if (findConstById(current, was.id) != nullptr)
        continue; // still ours; not a removal
      target.erase(
        std::remove_if(target.begin(), target.end(), [&was](const T& e) { return e.id == was.id; }), target.end());
    }

    for (const auto& mine : current)
    {
      const T* was = findConstById(baseline, mine.id);
      if (was != nullptr && SameContentItem(*was, mine))
        continue; // we did not touch it: whatever disk says stands
      if (T* existing = findById(target, mine.id))
        *existing = mine;
      else
        target.push_back(mine);
    }
    return;
  }

  std::unordered_set<std::string_view> currentIds;
  currentIds.reserve(current.size() * 2 + 1);
  for (const auto& mine : current)
    currentIds.insert(mine.id);

  std::unordered_set<std::string_view> removedIds;
  for (const auto& was : baseline)
    if (currentIds.find(was.id) == currentIds.end())
      removedIds.insert(was.id);

  if (!removedIds.empty())
  {
    target.erase(std::remove_if(target.begin(), target.end(),
                                [&removedIds](const T& e) { return removedIds.find(e.id) != removedIds.end(); }),
                 target.end());
  }

  std::unordered_map<std::string_view, const T*> baselineById;
  baselineById.reserve(baseline.size() * 2 + 1);
  for (const auto& was : baseline)
    baselineById.emplace(was.id, &was);

  // Store indices rather than pointers so target.push_back reallocation stays safe.
  // Keys for preexisting elements come from stable copies only while we avoid
  // mutating existing target[idx].id; new entries key on `current` (const).
  std::unordered_map<std::string, std::size_t> targetById;
  targetById.reserve((target.size() + current.size()) * 2 + 1);
  for (std::size_t i = 0; i < target.size(); ++i)
    targetById.emplace(target[i].id, i);

  for (const auto& mine : current)
  {
    const auto bit = baselineById.find(mine.id);
    if (bit != baselineById.end() && SameContentItem(*bit->second, mine))
      continue; // we did not touch it: whatever disk says stands
    const auto tit = targetById.find(mine.id);
    if (tit != targetById.end())
    {
      target[tit->second] = mine;
    }
    else
    {
      targetById.emplace(mine.id, target.size());
      target.push_back(mine);
    }
  }
}

inline void MergeContentPresetBanks(std::map<std::string, std::vector<Preset>>& target,
                                    const std::map<std::string, std::vector<Preset>>& baseline,
                                    const std::map<std::string, std::vector<Preset>>& current)
{
  static const std::vector<Preset> kEmpty;
  auto bankOf = [](const std::map<std::string, std::vector<Preset>>& m,
                   const std::string& key) -> const std::vector<Preset>& {
    const auto it = m.find(key);
    return it == m.end() ? kEmpty : it->second;
  };

  // Owner keys only `target` knows are a sibling's banks; leave them alone.
  std::vector<std::string> keys;
  for (const auto& e : baseline)
    keys.push_back(e.first);
  for (const auto& e : current)
    if (baseline.find(e.first) == baseline.end())
      keys.push_back(e.first);

  for (const auto& key : keys)
  {
    auto& bank = target[key];
    MergeContentVector(bank, bankOf(baseline, key), bankOf(current, key));
    // An empty bank is how "this amp has no presets" is spelled everywhere else
    // (see DeletePreset), so do not leave an empty array behind.
    if (bank.empty())
      target.erase(key);
  }
}

inline void MergeContentMidiMap(std::map<int, MidiSoundAssignment>& target,
                                const std::map<int, MidiSoundAssignment>& baseline,
                                const std::map<int, MidiSoundAssignment>& current)
{
  for (const auto& was : baseline)
    if (current.find(was.first) == current.end())
      target.erase(was.first);

  for (const auto& mine : current)
  {
    const auto was = baseline.find(mine.first);
    if (was != baseline.end() && SameContentItem(was->second, mine.second))
      continue;
    target[mine.first] = mine.second;
  }
}

// The whole registry merge. `disk` is consumed as the base so a sibling's items
// survive; the result is what gets written and what this writer keeps in memory.
inline Registry MergeRegistries(const Registry& disk, const Registry& baseline, const Registry& current)
{
  Registry out = disk;
  MergeContentVector(out.amps, baseline.amps, current.amps);
  MergeContentVector(out.irs, baseline.irs, current.irs);
  MergeContentVector(out.pedals, baseline.pedals, current.pedals);
  MergeContentPresetBanks(out.presetBanks, baseline.presetBanks, current.presetBanks);
  MergeContentMidiMap(out.midiSoundMap, baseline.midiSoundMap, current.midiSoundMap);
  // Monotonic and never reused: the high-water mark of everyone who ever wrote,
  // or two writers importing a pedal each would alias one PRE capture index.
  out.nextPedalIndex = std::max({disk.nextPedalIndex, current.nextPedalIndex, kCustomPedalIndexBase});
  for (const auto& p : out.pedals)
    out.nextPedalIndex = std::max(out.nextPedalIndex, p.legacyIndex + 1);
  // The migration source is kept as disk has it, minus the entries this writer
  // deleted along with their amp. An entry disk lost while its amp survived (a
  // file written by an earlier 1.3.0 build that dropped the key) is put back from
  // memory: nothing else holds an untouched amp's pre-upgrade knobs.
  out.legacyCustomScenes = disk.legacyCustomScenes;
  for (const auto& was : baseline.legacyCustomScenes)
    if (current.legacyCustomScenes.count(was.first) == 0)
      out.legacyCustomScenes.erase(was.first);
  for (const auto& mine : current.legacyCustomScenes)
  {
    if (out.legacyCustomScenes.count(mine.first) != 0)
      continue;
    const bool ampSurvives =
      std::any_of(out.amps.begin(), out.amps.end(), [&mine](const custom::CustomAmp& a) { return a.id == mine.first; });
    if (ampSurvives)
      out.legacyCustomScenes[mine.first] = mine.second;
  }
  out.passthroughSchema = std::max(disk.passthroughSchema, current.passthroughSchema);
  // Unknown keys follow the same rule as the collections above: a value this
  // writer has not changed stays as disk has it, so a sibling who edited a
  // future field is not overwritten by the copy this writer loaded.
  if (current.passthrough.is_object())
  {
    const bool baselineObject = baseline.passthrough.is_object();
    for (auto it = current.passthrough.begin(); it != current.passthrough.end(); ++it)
    {
      if (baselineObject && baseline.passthrough.contains(it.key()) && baseline.passthrough[it.key()] == it.value())
        continue;
      out.passthrough[it.key()] = it.value();
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Cross-process advisory lock
// ---------------------------------------------------------------------------
//
// Held on a sibling lock file, never on `volum-content.json` itself: the registry
// is replaced by rename on every write, so a lock on it would be a lock on a file
// that no longer exists.
//
// The lock has to die with the process. A cookie or a pid file does not - a VoLum
// that crashes or is force-quit while holding it leaves the library unwritable for
// everyone until someone deletes a stale file. `LockFileEx` and `flock` are both
// released by the kernel when the handle closes, and every handle closes when the
// process ends, however it ends.
// A stored rig whose Dual Amp SUPPORT partner was the custom amp `id`, which is
// gone. A custom partner is saved with supportAmpIdx = -1, so clearing the id alone
// left Dual Amp on with an empty SUPPORT lane (silent half of the rig, no way to
// tell from the preset). Dual goes off with the partner, the same answer the live
// rig gets from a delete (VoLumRigRepair.h DropSupportLane). A factory partner
// (supportAmpIdx >= 0) stays: Dual is still a real rig without the custom amp.
// Returns true when the rig referenced `id`.
inline bool DropSupportPartner(VoLumAmpSettings& s, const std::string& id)
{
  if (id.empty() || s.supportCustomId != id)
    return false;
  s.supportCustomId.clear();
  s.supportCustomSlot = custom::kUnassignedSlot;
  s.supportCustomChannel = 0;
  if (s.dualAmpActive && s.supportAmpIdx < 0)
    s.dualAmpActive = false;
  return true;
}

class RegistryFileLock
{
public:
  RegistryFileLock() = default;
  ~RegistryFileLock() { Release(); }
  RegistryFileLock(const RegistryFileLock&) = delete;
  RegistryFileLock& operator=(const RegistryFileLock&) = delete;

  // Blocking with a ceiling. A lock is held only across one read-merge-write, so
  // waiting seconds means the holder is wedged, not busy; a caller that gives up
  // reports a write failure rather than hanging the audio app's UI thread.
  bool Acquire(const std::filesystem::path& lockFile, int timeoutMs = 4000)
  {
    if (Held())
      return true;
    if (lockFile.empty())
      return false;
    std::error_code ec;
    const auto parent = lockFile.parent_path();
    if (!parent.empty())
      std::filesystem::create_directories(parent, ec);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;)
    {
      if (TryAcquireOnce(lockFile))
        return true;
      if (std::chrono::steady_clock::now() >= deadline)
        return false;
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
  }

  void Release()
  {
#ifdef _WIN32
    if (mHandle == nullptr)
      return;
    OVERLAPPED ov{};
    UnlockFileEx(static_cast<HANDLE>(mHandle), 0, 1, 0, &ov);
    CloseHandle(static_cast<HANDLE>(mHandle));
    mHandle = nullptr;
#else
    if (mFd < 0)
      return;
    ::flock(mFd, LOCK_UN);
    ::close(mFd);
    mFd = -1;
#endif
  }

  bool Held() const
  {
#ifdef _WIN32
    return mHandle != nullptr;
#else
    return mFd >= 0;
#endif
  }

  // Drop the OS lock the way a crash does: the handle goes away without any
  // orderly unlock or cleanup. Exists so a test can prove a killed holder does
  // not stuck-lock the library; there is no production caller.
  void SimulateProcessDeath()
  {
#ifdef _WIN32
    if (mHandle == nullptr)
      return;
    CloseHandle(static_cast<HANDLE>(mHandle));
    mHandle = nullptr;
#else
    if (mFd < 0)
      return;
    ::close(mFd);
    mFd = -1;
#endif
  }

private:
  bool TryAcquireOnce(const std::filesystem::path& lockFile)
  {
#ifdef _WIN32
    HANDLE h = CreateFileW(lockFile.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
      return false;
    OVERLAPPED ov{};
    if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov))
    {
      CloseHandle(h);
      return false;
    }
    mHandle = h;
    return true;
#else
    const int fd = ::open(lockFile.c_str(), O_RDWR | O_CREAT, 0644);
    if (fd < 0)
      return false;
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0)
    {
      ::close(fd);
      return false;
    }
    mFd = fd;
    return true;
#endif
  }

#ifdef _WIN32
  void* mHandle = nullptr;
#else
  int mFd = -1;
#endif
};

// One mutex for every ContentStore in this process. The cross-process lock is
// per-handle and does not serialize threads inside one process (LockFileEx is
// re-entrant for the same handle, flock's semantics are per-fd), and two plugin
// instances on two host threads do reach the store at the same time.
inline std::recursive_mutex& ContentStoreMutex()
{
  static std::recursive_mutex m;
  return m;
}

// ---------------------------------------------------------------------------
// ContentStore: paths + load/save + file import + removal matrix
// ---------------------------------------------------------------------------

class ContentStore
{
public:
  ContentStore() = default;
  explicit ContentStore(std::filesystem::path baseDir)
  : mBase(std::move(baseDir))
  {
  }

  struct IoStats
  {
    uint64_t cleanFastPathHits = 0;
    uint64_t directWriteHits = 0;
    uint64_t fullMergeWrites = 0;
    uint64_t diskJsonParses = 0;
  };

  IoStats Stats() const
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    return mStats;
  }

  void ResetStats()
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    mStats = IoStats{};
  }

  void SetBaseDir(std::filesystem::path baseDir)
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    const auto newNorm = detail::NormalizeBaseDir(baseDir);
    const auto oldNorm = detail::NormalizeBaseDir(mBase);
    bool sameDir = (newNorm == oldNorm);
    if (!sameDir && !baseDir.empty() && !mBase.empty())
    {
      std::error_code ec;
      sameDir = std::filesystem::equivalent(baseDir, mBase, ec) && !ec;
    }
    mBase = std::move(baseDir);
    if (!sameDir)
      mDiskDigest = FileDigest{};
  }
  const std::filesystem::path& BaseDir() const { return mBase; }

  std::filesystem::path RegistryPath() const { return mBase / "volum-content.json"; }
  std::filesystem::path BackupPath() const { return mBase / "volum-content.json.bak"; }
  // Sibling of the registry, never the registry itself: see RegistryFileLock.
  std::filesystem::path LockPath() const { return mBase / "volum-content.lock"; }
  // Pre-migration snapshot, kept separate from the corrupt-file .bak so a later
  // parse failure cannot overwrite the last known-good pre-upgrade copy.
  std::filesystem::path MigrationBackupPath(const std::string& tag) const
  {
    return mBase / ("volum-content.json.pre-" + tag + ".bak");
  }
  std::filesystem::path AmpsDir() const { return mBase / "amps"; }
  std::filesystem::path IrDir() const { return mBase / "ir"; }
  std::filesystem::path PedalsDir() const { return mBase / "pedals"; }

  Registry& reg() { return mReg; }
  const Registry& reg() const { return mReg; }

  // False only for an unconfigured store (unit tests), where imports have nowhere
  // to copy to and callers legitimately fall back to bare filenames.
  bool HasBaseDir() const { return !mBase.empty(); }

  // Absolute path for a registry-relative stored file ("ir/ir_x.wav"). Empty when
  // relPath would resolve outside the content directory, which makes every caller
  // - loads and deletes alike - treat it as missing rather than as a file to act
  // on. See IsSafeStoredRelPath.
  std::filesystem::path ResolveStored(const std::string& relPath) const
  {
    if (!IsSafeStoredRelPath(relPath))
      return {};
    return mBase / PathFromUtf8(relPath);
  }

  // Load the registry unless this process already has one in memory.
  //
  // Every plugin instance's constructor reaches the process-global store, and the
  // second one calling Load() re-read the file over a live sibling's catalog: an
  // import or a preset saved but not yet flushed simply disappeared, and the next
  // Save() persisted the version without it. A catalog already in memory is at
  // least as new as the file, so the second constructor has nothing to gain by
  // reading it again.
  //
  // Tests and the base-dir switch still call Load() directly when re-reading is
  // the point.
  bool EnsureLoaded()
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    // Unflushed changes are the reason this method exists, so they veto the read
    // on their own - not merely as a side effect of some earlier Load() having
    // set the flag.
    if (mLoaded || HasUnflushedChanges())
      return true;
    return Load();
  }

  bool IsLoaded() const { return mLoaded; }

  // True when this store holds catalog changes that are not on disk yet. Used by
  // the write-failure banner and by tests; a merge makes it false again.
  bool HasUnflushedChanges() const
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    return !RegistryEquals(mReg, mBaseline);
  }

  // Load the registry. Missing file -> empty registry. Unparseable / wrong-shape
  // file -> moved to .bak and we start from defaults. Returns true on a clean
  // (non-healed, non-recovered) load.
  bool Load()
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    mReg = Registry{};
    mBaseline = Registry{};
    mDiskDigest = FileDigest{};
    mLoaded = true;
    mRegistryUnreadable = false;
    // Each pending delete describes a registry we are about to throw away. A
    // delete whose Save() failed is still listed on disk, so carrying the queue
    // across a reload would let the next successful save destroy a payload the
    // freshly read registry still names - the exact state deferring the delete
    // was meant to prevent. Every plugin instance's constructor calls Load() on
    // the process-global store, so this is one new track away in any DAW.
    mPendingFileDeletes.clear();
    const auto path = RegistryPath();
    std::error_code ec;
    if (mBase.empty() || !std::filesystem::exists(path, ec))
      return true;

    // Something exists at the library's path that is not a file: a directory, a
    // device, a broken sync artefact. Checked before opening because it is not
    // portable to detect afterwards - Windows refuses to open a directory, while
    // libc++ opens it and only fails on the first read, which is indistinguishable
    // from an empty file and so went down the "corrupt, back it up and rewrite"
    // path. Whatever it is, it is not ours to replace.
    if (!std::filesystem::is_regular_file(path, ec))
    {
      mRegistryUnreadable = true;
      return false;
    }

    std::string raw;
    if (!ReadWholeRegularFile(path, raw))
    {
      // The library exists but something else is holding it: antivirus, a backup
      // or cloud-sync agent, another VoLum, or a permissions change. Reporting a
      // clean empty registry here was the worst possible answer, because the next
      // save serialized that emptiness over a perfectly good file and took every
      // custom amp, IR, pedal and preset bank with it. Refuse to write until a
      // load succeeds instead; the user loses the session's edits, not the library.
      mRegistryUnreadable = true;
      return false;
    }

    nlohmann::json j;
    if (!ParseRegistryJsonBytes(raw, j))
    {
      BackupCorrupt();
      mReg = Registry{};
      return false;
    }

    bool healed = false;
    mReg = RegistryFromJson(j, &healed);
    mBaseline = mReg;
    mDiskDigest = HashBytes(raw.data(), raw.size());
    return !healed;
  }

  // True when a library file exists on disk that we were unable to read, so what
  // is in memory is not what is on disk and must not be written over it.
  bool RegistryUnreadable() const { return mRegistryUnreadable; }

  // Set whenever a Save() did not reach the disk, cleared by the next one that
  // does. Most mutators are void and cannot report a failure of their own, so
  // callers that want to tell the user consult this after the operation. Taking
  // it clears it, because a banner should be shown once.
  bool TakeWriteFailure()
  {
    const bool failed = mLastWriteFailed;
    mLastWriteFailed = false;
    return failed;
  }

  // Locked read-modify-write. Under one cross-process lock: re-read the file,
  // replay this writer's id-level changes onto it (MergeRegistries), write, and
  // adopt the merged result as both the live catalog and the new baseline.
  //
  // A plain write here was the two-writer bug: an IR imported in standalone was
  // gone the next time the DAW instance saved a preset, because the DAW's copy of
  // the catalog predated the import.
  bool Save()
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    if (mBase.empty())
    {
      // Intentionally in-memory (unit tests / unconfigured store). Nothing can be
      // merged, but the baseline still has to advance or every later Save would
      // replay the whole session as a change set.
      mBaseline = mReg;
      return true;
    }
    if (mRegistryUnreadable)
    {
      // See Load(): never overwrite a library we could not read.
      mLastWriteFailed = true;
      return false;
    }

    // Settings-file idle path calls Save() on every flush. When this writer has
    // nothing to flush (registry matches baseline, no pending deletes), skip the
    // atomic rewrite — and when the on-disk raw bytes still match our cached
    // digest, skip JSON parsing and serialization completely. Still acquire the
    // lock and verify readability/writability (Pack import uses Save() as its
    // commit fence even when the catalog JSON is unchanged), and still
    // materialize a missing file on first save of an empty library. Comparison,
    // not a dirty flag — the registry is mutated in place by callers that never
    // mark anything.
    if (mPendingFileDeletes.empty() && RegistryEquals(mReg, mBaseline))
    {
      std::error_code existsEc;
      if (std::filesystem::exists(RegistryPath(), existsEc))
      {
        RegistryFileLock skipLock;
        if (!skipLock.Acquire(LockPath()))
        {
          mLastWriteFailed = true;
          return false;
        }
        if (!detail::IsDirectoryWritable(mBase))
        {
          mLastWriteFailed = true;
          return false;
        }
        FileDigest diskDigest;
        const FileProbeStatus probe = ProbeAndHashFile(RegistryPath(), /*requireWritable=*/true, diskDigest);
        if (probe == FileProbeStatus::Ok)
        {
          if (mDiskDigest.valid && diskDigest == mDiskDigest)
          {
            ++mStats.cleanFastPathHits;
            return true;
          }
          // On-disk bytes changed (sibling write or corrupt/truncated file) or
          // no cached digest yet: verify the file is still valid JSON, without
          // updating mDiskDigest so a future local edit still triggers a 3-way merge.
          nlohmann::json parsed;
          if (!ReadRegistryJson(parsed))
          {
            mLastWriteFailed = true;
            return false;
          }
          return true;
        }
        if (probe == FileProbeStatus::NotFound)
          return SaveLocked();
        mLastWriteFailed = true;
        return false;
      }
      // Missing registry: fall through and write the empty (or baseline-equal) file.
    }

    std::error_code ec;
    std::filesystem::create_directories(mBase, ec);
    if (ec)
    {
      // No library directory means no lock file either, so fail before taking a
      // lock we cannot hold and reporting a merge we cannot perform.
      mLastWriteFailed = true;
      return false;
    }

    RegistryFileLock lock;
    if (!lock.Acquire(LockPath()))
    {
      // Someone is wedged holding the lock. Refusing is the honest answer: the
      // alternative is writing without serialization, which is the defect.
      mLastWriteFailed = true;
      return false;
    }
    return SaveLocked();
  }

  // Pack import already owns the library's cross-process lock across payload
  // publication, catalog commit and transaction cleanup. Reusing that hold closes
  // the gap that would exist if Save() released and reacquired the same lock.
  bool SaveWithHeldLock(const RegistryFileLock& lock)
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    if (mBase.empty())
    {
      mBaseline = mReg;
      return true;
    }
    if (!lock.Held() || mRegistryUnreadable)
    {
      mLastWriteFailed = true;
      return false;
    }
    return SaveLocked();
  }

  // The one-time PLAY pre-fill: assign `sounds` and save, but only while the
  // library has never stored a midiSoundMap. Decided against the file under the
  // cross-process lock and written in the same hold, because a sibling VoLum that
  // opened at the same moment may already have filled - and its player cleared a
  // switch - since this process loaded. Returns true when this call filled.
  bool PrefillMidiSoundMapOnce(const std::map<int, MidiSoundAssignment>& sounds)
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    if (mReg.hasMidiSoundMap || sounds.empty())
      return false;
    if (mBase.empty())
    {
      mReg.midiSoundMap.insert(sounds.begin(), sounds.end());
      mReg.hasMidiSoundMap = true;
      return Save();
    }
    if (mRegistryUnreadable)
      return false;

    std::error_code ec;
    std::filesystem::create_directories(mBase, ec);
    RegistryFileLock lock;
    if (ec || !lock.Acquire(LockPath()))
      return false;
    const DiskRegistry disk = ReadRegistryFromDisk();
    if (!disk.readable)
      return false;
    if (disk.reg.hasMidiSoundMap)
    {
      // Show the board the sibling wrote unless this writer has edits of its own
      // to replay over it.
      if (SameMidiMap(mReg.midiSoundMap, mBaseline.midiSoundMap))
      {
        mReg.midiSoundMap = disk.reg.midiSoundMap;
        mBaseline.midiSoundMap = disk.reg.midiSoundMap;
      }
      mReg.hasMidiSoundMap = true;
      mBaseline.hasMidiSoundMap = true;
      mDiskDigest = FileDigest{};
      return false;
    }
    std::map<int, MidiSoundAssignment> filled = mReg.midiSoundMap;
    filled.insert(sounds.begin(), sounds.end());

    std::error_code existsEc;
    if (!std::filesystem::exists(RegistryPath(), existsEc))
    {
      const auto before = mReg.midiSoundMap;
      mReg.midiSoundMap = filled;
      mReg.hasMidiSoundMap = true;
      if (MergeAndWrite(disk))
        return true;
      mReg.midiSoundMap = before;
      mReg.hasMidiSoundMap = false;
      return false;
    }

    // An existing library gets only the key. A full write here would run before the
    // constructor's migrations and drop what they still read from the old file: an
    // absent trimDb is the IR trim migration's retry marker, and a v3 file's
    // customScenes are what a 1.2.x project's custom amp restores from.
    nlohmann::json raw;
    if (!ReadRegistryJson(raw))
      return false;
    if (!raw.contains("schemaVersion") || !raw["schemaVersion"].is_number_integer()
        || raw["schemaVersion"].get<int>() < 3)
      BackupBeforeMigration("1.2.1"); // the trim migration's snapshot must be the untouched file
    raw["midiSoundMap"] = MidiSoundMapToJson(filled);
    std::error_code writeEc;
    if (!WriteJsonAtomically(RegistryPath(), raw, writeEc))
    {
      mLastWriteFailed = true;
      return false;
    }
    mReg.midiSoundMap = filled;
    mReg.hasMidiSoundMap = true;
    mBaseline.midiSoundMap = filled;
    mBaseline.hasMidiSoundMap = true;
    mDiskDigest = FileDigest{};
    return true;
  }

  // Snapshot the on-disk registry once, before a migration rewrites it in place.
  // A one-way migration is the one moment the user cannot get their old file back
  // by downgrading, so keep a copy. Does nothing if a snapshot for this tag already
  // exists (so it stays a true pre-upgrade copy) or if there is nothing to copy.
  // Returns true when a snapshot exists afterwards.
  bool BackupBeforeMigration(const std::string& tag)
  {
    if (mBase.empty())
      return false;
    std::error_code ec;
    const auto src = RegistryPath();
    if (!std::filesystem::exists(src, ec))
      return false;
    const auto dst = MigrationBackupPath(tag);
    if (std::filesystem::exists(dst, ec))
      return true; // already snapshotted on an earlier attempt; never overwrite
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    return !ec;
  }

  // Copy `src` into `subDir` (one of amps/ir/pedals) under a unique stored name,
  // returning the registry-relative path ("ir/ir_x__leaf.wav"). Empty on failure.
  std::string ImportFileCopy(const std::filesystem::path& src, const std::string& subDir, const std::string& idPrefix)
  {
    std::error_code ec;
    if (mBase.empty() || src.empty() || !std::filesystem::exists(src, ec))
      return {};
    const auto dstDir = mBase / subDir;
    std::filesystem::create_directories(dstDir, ec);
    if (ec)
      return {};

    const std::string leaf = StoredLeafName(PathToUtf8(src.filename()));
    const std::string stored = idPrefix + "__" + leaf;
    const auto dst = dstDir / PathFromUtf8(stored);
    std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec)
      return {};
    return subDir + "/" + stored;
  }

  // Delete a file a transaction copied in but never committed to the registry.
  // Nothing on disk refers to it, so there is no ordering to respect, and waiting
  // for a Save that a failed import will never perform would only orphan it.
  //
  // Payloads the committed registry *does* reference are a different problem and
  // go through QueueStoredFileDelete instead.
  void RemoveStoredFile(const std::string& relPath)
  {
    const auto resolved = ResolveStored(relPath);
    if (resolved.empty())
      return;
    std::error_code ec;
    std::filesystem::remove(resolved, ec);
  }

  // Queue a payload the committed registry still references. It is deleted by the
  // next successful Save(), never before: see the comment there.
  void QueueStoredFileDelete(const std::string& relPath)
  {
    if (relPath.empty())
      return;
    mPendingFileDeletes.push_back(relPath);
  }

  // A Pack backup keeps the pre-import registry usable. Reset may remove those
  // rows from the live registry, but their payload deletes must wait until a
  // later successful import supersedes that backup.
  void CancelStoredFileDelete(const std::string& relPath)
  {
    mPendingFileDeletes.erase(
      std::remove_if(mPendingFileDeletes.begin(), mPendingFileDeletes.end(),
                     [&](const std::string& pending) { return SameStoredPath(pending, relPath); }),
      mPendingFileDeletes.end());
  }

  // True when the in-memory registry names this content-relative payload. Used by
  // Pack import to queue deletes only for files no catalog row still references.
  bool ReferencesStoredPath(const std::string& relPath) const { return RegistryReferences(relPath); }

  // -- Removal matrix (spec 3.7) ------------------------------------------------

  // Delete a custom pedal: drop the library entry + file, and clear every PRE
  // slot (in scenes/presets) that pointed at its legacy index back to EMPTY (0).
  // `id` is taken by value: callers commonly pass a reference to the string owned
  // by the element we erase below, which would otherwise dangle.
  void RemovePedal(std::string id)
  {
    int legacyIndex = -1;
    for (auto it = mReg.pedals.begin(); it != mReg.pedals.end(); ++it)
    {
      if (it->id == id)
      {
        legacyIndex = it->legacyIndex;
        QueueStoredFileDelete(it->file);
        mReg.pedals.erase(it);
        break;
      }
    }
    if (legacyIndex < 0)
      return;
    // Catalog only. The sounding rig belongs to the instance now, so what happens
    // to a PRE slot that is playing this pedal *right now* is the instance's
    // business (see VoLumContentRemovalPlan.h), not a scene rewrite from here.
    auto clearSlots = [legacyIndex](VoLumAmpSettings& s) {
      if (s.preNam1Capture == legacyIndex)
        s.preNam1Capture = 0;
      if (s.preNam2Capture == legacyIndex)
        s.preNam2Capture = 0;
    };
    for (auto& bank : mReg.presetBanks)
      for (auto& pr : bank.second)
        clearSlots(pr.settings);
  }

  // Delete a custom IR: drop the library entry + file, and clear activeIrId on
  // every scene/preset that referenced it (falls back to the baked cab).
  // `id` is by value: it is used after we erase the owning IRItem below, so a
  // reference (e.g. DeleteIR passing irs[idx].id) would dangle (use-after-free).
  void RemoveIR(std::string id)
  {
    for (auto it = mReg.irs.begin(); it != mReg.irs.end(); ++it)
    {
      if (it->id == id)
      {
        QueueStoredFileDelete(it->file);
        mReg.irs.erase(it);
        break;
      }
    }
    auto clearIr = [&id](VoLumAmpSettings& s) {
      if (s.activeIrId == id)
        s.activeIrId.clear();
      if (s.supportActiveIrId == id)
        s.supportActiveIrId.clear();
    };
    for (auto& bank : mReg.presetBanks)
      for (auto& pr : bank.second)
        clearIr(pr.settings);
  }

  // Delete a custom amp: drop the manifest + copied files, its preset bank, its
  // scene, and reset any support ref pointing at it to "(none)".
  // `id` is by value: it is used (presetBanks/customScenes erase, clearSupport)
  // after we erase the owning amp below, so a reference would dangle.
  void RemoveCustomAmp(std::string id)
  {
    for (auto it = mReg.amps.begin(); it != mReg.amps.end(); ++it)
    {
      if (it->id == id)
      {
        // Delete by `storedPath` (e.g. "amps/amp_x__G65.nam"), the registry-relative
        // path. `file` is only the display leaf, so deleting by it would resolve to
        // the wrong place and orphan the copied file on disk.
        for (const auto& f : it->files)
          QueueStoredFileDelete(f.storedPath);
        mReg.amps.erase(it);
        break;
      }
    }
    mReg.presetBanks.erase(id);
    mReg.legacyCustomScenes.erase(id);
    for (auto& bank : mReg.presetBanks)
      for (auto& pr : bank.second)
        DropSupportPartner(pr.settings, id);
    // A MIDI slot pointing at this amp keeps its number and goes invalid (red) -
    // the locked answer in the delete-while-playing ticket. Silently deleting the
    // row would renumber the player's slots behind their back, so the assignment
    // stays and only stops resolving. See ResolveMidiSlot.
  }

  // -- MIDI sound map ------------------------------------------------------------

  // Point a slot at a Sound. Empty ampId clears the slot (unassigned), which is
  // what "clear" means to the player - as opposed to invalid, which keeps the row.
  void SetMidiSlot(int slot, const std::string& ampId, const std::string& presetId)
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    if (slot < 0 || slot >= kMidiSoundSlotCount)
      return;
    if (ampId.empty() && presetId.empty())
    {
      mReg.midiSoundMap.erase(slot);
      return;
    }
    mReg.midiSoundMap[slot] = MidiSoundAssignment{ampId, presetId};
  }

  void ClearMidiSlot(int slot)
  {
    std::lock_guard<std::recursive_mutex> guard(ContentStoreMutex());
    mReg.midiSoundMap.erase(slot);
  }

  // The sentence shown once after a corrupt library was moved aside. Empty when
  // this session has not recovered a file.
  std::string TakeCorruptRecoveryNotice()
  {
    std::string notice = std::move(mCorruptRecoveryNotice);
    mCorruptRecoveryNotice.clear();
    return notice;
  }

private:
  // The registry exactly as it is on disk right now, for the merge in Save().
  //
  // "Absent" and "unreadable" are not the same answer and must not share one.
  // An absent file is a fresh library: merging onto nothing is correct. A file
  // that exists but cannot be read means disk holds content we cannot see, and
  // merging onto nothing would write this session's edits over all of it.
  // Load() already refuses that, but its verdict only covers a file that was
  // already bad when the store loaded - not one that goes bad afterwards, which
  // is the common case (cloud sync, antivirus, a second VoLum backing it up).
  struct DiskRegistry
  {
    Registry reg;
    bool readable = true;
  };

  DiskRegistry ReadRegistryFromDisk() const
  {
    std::error_code ec;
    if (mBase.empty() || !std::filesystem::exists(RegistryPath(), ec))
      return DiskRegistry{};
    nlohmann::json j;
    if (!ReadRegistryJson(j))
      return DiskRegistry{Registry{}, false};
    return DiskRegistry{RegistryFromJson(j), true};
  }

  // Parse raw registry bytes into a JSON object, rejecting embedded raw NUL
  // bytes (bundled nlohmann::json::parse treats raw '\0' as EOF, so
  // "{}\0garbage" would otherwise silently parse as "{}"). Escaped "\u0000"
  // inside JSON strings contains no raw NUL byte and remains valid.
  static bool ParseRegistryJsonBytes(const std::string& raw, nlohmann::json& out)
  {
    if (raw.find('\0') != std::string::npos)
      return false;
    try
    {
      out = nlohmann::json::parse(raw);
    }
    catch (...)
    {
      return false;
    }
    return out.is_object();
  }

  // The existing registry file as parsed JSON; false when it is missing, not a
  // regular file, unparseable, contains embedded NUL, or is not an object.
  bool ReadRegistryJson(nlohmann::json& out) const
  {
    if (mBase.empty())
      return false;
    std::string raw;
    if (!ReadWholeRegularFile(RegistryPath(), raw))
      return false;
    ++mStats.diskJsonParses;
    return ParseRegistryJsonBytes(raw, out);
  }

  // True iff MergeContentVector(baseline, baseline, current) produces a vector
  // with the exact same item ordering and cardinality as `current`: neither
  // vector contains duplicate IDs, and surviving baseline IDs form a prefix of
  // `current` in baseline order (so additions appear at the end in `current`
  // order, matching MergeContentVector).
  template <typename T>
  static bool VectorMergeMatchesCurrent(const std::vector<T>& baseline, const std::vector<T>& current)
  {
    if (baseline.size() + current.size() <= 32)
    {
      for (std::size_t i = 0; i < baseline.size(); ++i)
        for (std::size_t j = i + 1; j < baseline.size(); ++j)
          if (baseline[i].id == baseline[j].id)
            return false;
      for (std::size_t i = 0; i < current.size(); ++i)
        for (std::size_t j = i + 1; j < current.size(); ++j)
          if (current[i].id == current[j].id)
            return false;
      std::size_t curIdx = 0;
      for (const auto& b : baseline)
      {
        bool inCur = false;
        for (const auto& c : current)
        {
          if (c.id == b.id)
          {
            inCur = true;
            break;
          }
        }
        if (!inCur)
          continue;
        if (curIdx >= current.size() || current[curIdx].id != b.id)
          return false;
        ++curIdx;
      }
      return true;
    }

    std::unordered_set<std::string_view> baseIds;
    baseIds.reserve(baseline.size() * 2 + 1);
    for (const auto& b : baseline)
      if (!baseIds.insert(b.id).second)
        return false;

    std::unordered_set<std::string_view> curIds;
    curIds.reserve(current.size() * 2 + 1);
    for (const auto& c : current)
      if (!curIds.insert(c.id).second)
        return false;

    std::size_t curIdx = 0;
    for (const auto& b : baseline)
    {
      if (curIds.find(b.id) == curIds.end())
        continue;
      if (curIdx >= current.size() || current[curIdx].id != b.id)
        return false;
      ++curIdx;
    }
    return true;
  }

  // True when MergeRegistries(baseline, baseline, current) matches `current`
  // (modulo nextPedalIndex/passthroughSchema high-water marks and empty-bank
  // pruning, which WriteMatchedDiskLocked applies directly).
  static bool CanWriteDirectlyWithoutMerge(const Registry& baseline, const Registry& current)
  {
    if (!VectorMergeMatchesCurrent(baseline.amps, current.amps) || !VectorMergeMatchesCurrent(baseline.irs, current.irs)
        || !VectorMergeMatchesCurrent(baseline.pedals, current.pedals))
      return false;

    static const std::vector<Preset> kEmptyBank;
    for (const auto& bank : current.presetBanks)
    {
      const auto bit = baseline.presetBanks.find(bank.first);
      const auto& baseBank = bit == baseline.presetBanks.end() ? kEmptyBank : bit->second;
      if (!VectorMergeMatchesCurrent(baseBank, bank.second))
        return false;
    }

    if (baseline.passthrough.is_object() && !baseline.passthrough.empty())
    {
      if (!current.passthrough.is_object())
        return false;
      for (auto it = baseline.passthrough.begin(); it != baseline.passthrough.end(); ++it)
        if (!current.passthrough.contains(it.key()))
          return false;
    }
    if (!baseline.legacyCustomScenes.empty() || !current.legacyCustomScenes.empty())
    {
      for (const auto& entry : current.legacyCustomScenes)
      {
        const auto bit = baseline.legacyCustomScenes.find(entry.first);
        if (bit != baseline.legacyCustomScenes.end())
        {
          if (!AmpSettingsPersistedEqual(bit->second, entry.second))
            return false;
        }
        else
        {
          const bool ampSurvives = std::any_of(current.amps.begin(), current.amps.end(),
                                               [&entry](const custom::CustomAmp& a) { return a.id == entry.first; });
          if (!ampSurvives)
            return false;
        }
      }
    }
    return true;
  }

  // Locked save dispatcher: reuses cached disk digest to bypass disk reparse
  // and 3-way merge in the common single-instance mutation case.
  bool SaveLocked()
  {
    FileDigest diskDigest;
    const FileProbeStatus probe = ProbeAndHashFile(RegistryPath(), /*requireWritable=*/true, diskDigest);
    if (probe == FileProbeStatus::NotWritable || probe == FileProbeStatus::Unreadable)
    {
      mLastWriteFailed = true;
      return false;
    }
    if (probe == FileProbeStatus::NotFound)
      return MergeAndWrite(DiskRegistry{Registry{}, true});
    if (mDiskDigest.valid && diskDigest == mDiskDigest)
      return WriteMatchedDiskLocked();
    return MergeAndWrite(ReadRegistryFromDisk());
  }

  // Fast path when disk bytes match mBaseline's last loaded/written digest:
  // disk.reg == mBaseline, so skip disk JSON parse and 3-way merge.
  bool WriteMatchedDiskLocked()
  {
    if (!CanWriteDirectlyWithoutMerge(mBaseline, mReg))
      return MergeAndWrite(DiskRegistry{mBaseline, true});

    int nextPedalIndex = std::max({mBaseline.nextPedalIndex, mReg.nextPedalIndex, kCustomPedalIndexBase});
    for (const auto& p : mReg.pedals)
      nextPedalIndex = std::max(nextPedalIndex, p.legacyIndex + 1);
    const int passthroughSchema = std::max(mBaseline.passthroughSchema, mReg.passthroughSchema);

    std::string serialized;
    if (!SerializeRegistryCompact(mReg, serialized, /*skipEmptyBanks=*/true, nextPedalIndex, passthroughSchema))
    {
      mLastWriteFailed = true;
      return false;
    }

    std::error_code ec;
    if (!WriteBytesAtomically(RegistryPath(), serialized, ec))
    {
      mLastWriteFailed = true;
      return false;
    }

    mReg.nextPedalIndex = nextPedalIndex;
    mReg.passthroughSchema = passthroughSchema;
    for (auto it = mReg.presetBanks.begin(); it != mReg.presetBanks.end();)
    {
      if (it->second.empty())
        it = mReg.presetBanks.erase(it);
      else
        ++it;
    }
    mReg.hasMidiSoundMap = true; // SerializeRegistryCompact always writes the key
    mBaseline = mReg;
    mDiskDigest = HashBytes(serialized.data(), serialized.size());
    mLastWriteFailed = false;
    mLoaded = true;
    ++mStats.directWriteHits;
    FlushPendingFileDeletes();
    return true;
  }

  // Save()'s merged write, with the cross-process lock already held by the caller.
  bool MergeAndWrite(const DiskRegistry& disk)
  {
    if (!disk.readable)
    {
      // Same verdict Load() reaches, for a file that went bad after Load() read
      // it: cloud-sync placeholder, antivirus, a permissions change, or a second
      // VoLum that backed the file up as corrupt. The merge treats an unreadable
      // file as "disk names nothing", and MergeContentVector keeps only the ids
      // this writer touched, so writing here replaces a whole library with this
      // session's edits. Refuse, and let the caller show the banner: the user
      // loses the session's edits, not the library.
      mLastWriteFailed = true;
      return false;
    }

    Registry merged = MergeRegistries(disk.reg, mBaseline, mReg);
    std::string serialized;
    if (!SerializeRegistryCompact(merged, serialized))
    {
      mLastWriteFailed = true;
      return false;
    }
    std::error_code ec;
    if (!WriteBytesAtomically(RegistryPath(), serialized, ec))
    {
      mLastWriteFailed = true;
      return false;
    }
    merged.hasMidiSoundMap = true; // SerializeRegistryCompact always writes the key
    mReg = std::move(merged);
    mBaseline = mReg;
    mDiskDigest = HashBytes(serialized.data(), serialized.size());
    mLastWriteFailed = false;
    // A merged write read the file as part of doing it, so memory now matches
    // disk and a later EnsureLoaded() has nothing to fetch.
    mLoaded = true;
    ++mStats.fullMergeWrites;

    // Payload files are destroyed only once the registry that no longer mentions
    // them is durable. Doing it the other way round meant a failed registry write
    // left the on-disk library pointing at files VoLum had already deleted: the
    // item came back on restart and could never load again. If this write fails
    // the deletions stay pending, and both the entry and its file survive - which
    // is the state the on-disk registry still describes.
    FlushPendingFileDeletes();
    return true;
  }

  static bool SameMidiMap(const std::map<int, MidiSoundAssignment>& a, const std::map<int, MidiSoundAssignment>& b)
  {
    if (a.size() != b.size())
      return false;
    for (const auto& e : a)
    {
      const auto it = b.find(e.first);
      if (it == b.end() || !SameContentItem(e.second, it->second))
        return false;
    }
    return true;
  }

  // True when the registry about to be written still names this payload. Deleting
  // such a file would leave an entry that can never load again, which is the one
  // outcome the whole deferred-delete scheme exists to avoid, so it is checked at
  // the point of no return rather than trusted from the queue.
  // Two entries can name one payload in spellings that differ as text but resolve to
  // the same file: `ir/Foo.wav` against `ir/foo.wav` on Windows and macOS's default
  // volume, or a backslash where VoLum writes a forward slash. That survives a
  // library restored from a backup or merged from two machines. A byte comparison
  // would miss the surviving entry and delete the payload it still names, so compare
  // the way the filesystem does.
  static bool SameStoredPath(const std::string& a, const std::string& b)
  {
    if (a.size() != b.size())
      return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
      const unsigned char ca = static_cast<unsigned char>(a[i]);
      const unsigned char cb = static_cast<unsigned char>(b[i]);
      const bool sepA = ca == '/' || ca == '\\';
      const bool sepB = cb == '/' || cb == '\\';
      if (sepA || sepB)
      {
        if (!(sepA && sepB))
          return false;
        continue;
      }
      if (std::tolower(ca) != std::tolower(cb))
        return false;
    }
    return true;
  }

  bool RegistryReferences(const std::string& relPath) const
  {
    if (relPath.empty())
      return false;
    for (const auto& ir : mReg.irs)
      if (SameStoredPath(ir.file, relPath))
        return true;
    for (const auto& p : mReg.pedals)
      if (SameStoredPath(p.file, relPath))
        return true;
    for (const auto& amp : mReg.amps)
      for (const auto& f : amp.files)
        if (SameStoredPath(f.storedPath, relPath))
          return true;
    return false;
  }

  void FlushPendingFileDeletes()
  {
    for (const auto& relPath : mPendingFileDeletes)
    {
      if (RegistryReferences(relPath))
        continue; // the registry we just wrote still names it
      const auto resolved = ResolveStored(relPath);
      if (resolved.empty())
        continue; // outside the content directory; not ours to delete
      std::error_code ec;
      std::filesystem::remove(resolved, ec);
    }
    mPendingFileDeletes.clear();
  }

  // Move `from` to `to`. A failed copy does not delete `from`: the previous
  // backup is the file we are not allowed to lose.
  static bool MoveFileAside(const std::filesystem::path& from, const std::filesystem::path& to)
  {
    std::error_code ec;
    std::filesystem::rename(from, to, ec);
    if (!ec)
      return true;
    ec.clear();
    std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec)
      return false;
    ec.clear();
    std::filesystem::remove(from, ec);
    // A copy that leaves the source in place is not a move. Reporting success
    // would let the next recovery rotate that leftover over the older backup.
    std::error_code still;
    const bool remains = std::filesystem::exists(from, still);
    if (ec || still || remains)
      return false;
    return true;
  }

  void BackupCorrupt()
  {
    std::error_code ec;
    const auto live = RegistryPath();
    const auto bak = BackupPath();
    const auto older = std::filesystem::path(bak.string() + ".1");
    if (std::filesystem::exists(bak, ec))
    {
      std::filesystem::remove(older, ec); // a leftover .bak.1 should not block the rotate
      if (!MoveFileAside(bak, older))
      {
        mCorruptRecoveryNotice =
          "Could not read the library. The previous volum-content.json.bak could not be "
          "moved, so the unreadable file was left in place.";
        return;
      }
    }
    if (!MoveFileAside(live, bak))
    {
      mCorruptRecoveryNotice =
        "Could not read the library. The unreadable file could not be moved aside and was left in place.";
      return;
    }
    mCorruptRecoveryNotice =
      "Could not read the library. The unreadable file was kept as volum-content.json.bak. "
      "An older backup, if there was one, is volum-content.json.bak.1.";
  }

  std::filesystem::path mBase;
  Registry mReg;
  // What this writer last read or wrote. The merge in Save() diffs mReg against
  // it to learn which ids *this* writer changed; everything else belongs to disk.
  Registry mBaseline;
  // Raw-bytes digest of volum-content.json as last loaded or written by this
  // store, matching mBaseline.
  FileDigest mDiskDigest;
  mutable IoStats mStats;
  bool mLoaded = false;
  bool mRegistryUnreadable = false;
  bool mLastWriteFailed = false;
  std::string mCorruptRecoveryNotice;
  std::vector<std::string> mPendingFileDeletes;
};

// Process-wide content store. The custom-content library (amps / IRs / pedals /
// preset banks) is shared user data, so all plugin instances in one host share
// it - exactly what we want for a global library. Per-instance/project state
// (active amp, live scene) lives in the plugin instance + DAW chunk, not here.
//
// In unit tests the base dir is left empty, so Save() is a no-op and nothing
// touches the real user content directory.
inline ContentStore& GlobalContentStore()
{
  static ContentStore store;
  return store;
}

} // namespace content
} // namespace volum
